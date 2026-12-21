#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""UART qualification of the N947 multicore bring-up firmware.

Normal mode changes Ethernet state and renews DHCP. --fault deliberately stops
one core and verifies whole-system recovery. Run only on an authorized bench.
Requires pyserial; no debugger connection may hold either core during this test.
"""
import argparse
import re
import time
import serial

ANSI = re.compile(r"\x1b\[[0-9;]*[A-Za-z]")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", required=True)
    parser.add_argument("--fault", choices=["fatal", "mainfatal", "stall", "mainstall"])
    args = parser.parse_args()
    with serial.Serial(args.port, 115200, timeout=0.1) as uart:
        def command(text, duration=0.5):
            uart.reset_input_buffer()
            uart.write(("\r\n" + text + "\r\n").encode())
            end = time.monotonic() + duration
            data = bytearray()
            while time.monotonic() < end:
                data.extend(uart.read(16384))
            result = ANSI.sub("", data.decode(errors="replace"))
            print(result, flush=True)
            return result

        def status():
            result = command("multicore")
            match = re.search(r"ms=(\d+) sealed=1 fatal=0", result)
            boot = re.search(r"boot=(\d+) reset=0x([0-9a-f]+) previous-fault=(\d+)", result)
            if not match or not boot:
                return None, result
            return (int(match[1]), int(boot[1]), int(boot[2], 16), int(boot[3])), result

        before, text = status()
        assert before and "dummy=42" in text, "No healthy multicore runtime"
        assert len(re.findall(r"core \d+ \w+ type=\d ready=1 progress=\d+ fatal=0", text)) == 2
        if args.fault:
            start = time.monotonic()
            command("multicore " + args.fault, 0.15)
            # Reboot includes bounded FATAL handling, MCUboot and PHY setup.
            deadline = start + 25
            while time.monotonic() < deadline:
                after, text = status()
                if after and after[1] > before[1]:
                    assert "dummy=42" in text
                    expected = {"fatal": 9, "mainfatal": 9, "stall": 5}
                    if args.fault in expected:
                        assert after[3] == expected[args.fault], (args.fault, after)
                    else:
                        assert after[2] & 0x10, "Main stall did not report watchdog reset"
                    print(f"PASS {args.fault}: whole-system restart after {time.monotonic()-start:.2f}s")
                    return
            raise AssertionError("Whole-system recovery deadline exceeded")

        replies = int(re.search(r"replies=(\d+)", text)[1])
        assert "send result=0" in command("multicore send")
        _, text = status()
        assert int(re.search(r"replies=(\d+)", text)[1]) == replies + 1
        assert "send result=0" in command("multicore report")
        _, text = status()
        address = re.search(r"report state=7 dhcp=7 address=([0-9a-f]+)", text)
        assert address and f"main-report address={address[1]} state=7" in text
        for value, ack in [(99, 3), (1, 1), (2, 1), (3, 1)]:
            assert "send result=0" in command(f"multicore command {value}")
            _, text = status()
            assert f"command=0 requested={value} ack={ack}" in text
            if value == 1:
                state = int(re.search(r"report state=(\d+)", text)[1])
                assert not state & 1, "Disable did not clear administrative UP"
        deadline = time.monotonic() + 15
        while time.monotonic() < deadline:
            after, text = status()
            if "report state=7 dhcp=7" in text:
                break
        else:
            raise AssertionError("DHCP did not recover")
        assert after[1] == before[1], "Unexpected reset during normal communication"
        assert after[0] > before[0]
        assert "0/100 failed reads" in command("phycheck", 1)
        print("PASS messages, owner report, dummy, ILLEGAL, disable/enable/renew, PHY")


if __name__ == "__main__":
    main()
