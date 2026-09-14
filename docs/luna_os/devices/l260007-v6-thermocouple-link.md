# L260007 V6 Legacy Thermocouple Link

Status: project-specific legacy device contract

## Purpose and scope

Existing L260007_V40 sensor boards transmit one immutable raw ASCII telegram
per second. Their differential transceiver is used only as an RS-485 physical
layer; the link does not use Modbus. L260009_V10 receives one point-to-point
stream on each physical port 2 through 9.

This compatibility driver is intentionally separate from DeSAB and from the
generic asynchronous `cUART`. Future sensor hardware may use DeSAB, but that
does not change or extend this deployed V6 wire format.

## Immutable V6 wire format

One packet contains exactly 72 ASCII bytes and no terminator or checksum:

```text
L260007_V40-6-
XT + 16 hex characters: little-endian uint64 sensor uptime in ms
XA +  8 hex characters: little-endian IEEE-754 float, supply ADC in mV
XB +  8 hex characters: little-endian IEEE-754 float, cold-junction estimate in degC
XC +  8 hex characters: little-endian IEEE-754 float, thermocouple voltage in uV
XD +  8 hex characters: little-endian IEEE-754 float, temperature delta in degC
```

The published measuring-point temperature is `XB + XD`.

Sensor firmware revision 12 keeps format V6 but adds a per-device EEPROM
temperature offset to XB before transmission. The default is 0 K. XC and XD
remain unchanged, so no receiver change is required. Raw TMP117 temperature
and separate offset are available through the Python Monitor, not this link.
See [retrofit and calibration](../monitor/l260007-thermocouple.md#separate-temperature-offset-revision-12).

`XC` and `XD` provide a strong semantic consistency check because the sender
calculates:

```text
v_mV = XC / 1000
XD = v_mV * (19.542 - 0.1652 * v_mV)
```

The receiver publishes a packet only when its prefix, tags, hexadecimal data,
finite values and this relationship are valid. A new `L` while collecting a
payload immediately restarts prefix matching because `L` cannot occur in any
valid payload byte.

## Diagnostic-only plausibility

The parser was originally designed for logging, with the diagnostic-only
checks below. The current L260009 application additionally uses the resulting
temperature for the NOx dewpoint condition, gated by a 3-second receive-age
limit. This does not make the unchecksummed legacy link a safety-rated channel.
Parser behavior remains:

- an XT discontinuity is counted and marked but does not suppress an otherwise
  internally consistent current sample;
- a rapid XB change is counted and marked but remains available to the logger;
- a consistent multi-second XT/local-time interval counts missing one-second
  packets without requesting retransmission;
- malformed, non-finite or XC/XD-inconsistent packets are dropped;
- no packet is retried and a later sample supersedes an unavailable one.

The downstream logger forms longer averages and owns its statistical outlier
policy. The MCU driver must not grow an independent filtering framework.

## Ownership and timing

The Device Registry owns each booked `cUART`. The concrete application owns one
fixed receiver instance per port and each receiver borrows its UART for the
system lifetime. Parsing uses only fixed member storage and a bounded byte
budget per call. One receiver invocation stops after one complete accepted or
rejected telegram attempt; any later bytes remain in the cUART ring. The
L260009 application services one port round-robin per 10 ms main cycle, so no
more than one complete legacy telegram is processed globally in that cycle.
The target-local operator report reserves its infrequent Main cycle; in that
case the due receiver remains due and is serviced 10 ms later.
At eight nominal one-hertz sources this provides ample capacity while bounding
the burst cost. Since a given port is observed every 80 ms, L260009 allows
120 ms when comparing the sender's XT interval with local processing time. This
covers queue-delay quantization without hiding a large discontinuity. Runtime
parsing allocates no memory and never waits for UART input.

RS-485 `DE` and active-low `/RE` are tied on L260009_V10. The application holds
the corresponding GPIO low, selecting receive mode permanently. UART overflow
and malformed external traffic are logging diagnostics; they are not DeSAB
FATAL events.
