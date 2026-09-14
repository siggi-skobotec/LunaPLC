# L260009 Torizon startup

## Superseding recovery release 2026-09-06

The merged-image lifecycle below is superseded by
[offline Compose recovery](l260009-compose-recovery.md). M4 restarts no longer
stop the web stack; normal shutdown preserves networks and containers, and
startup repairs stale network attachments. The new installer also requires the
production M4 0.1.2, supervisor, manifest and UART2 ownership correction described
in [MCU platform and watchdogs](mcu-platform-and-watchdogs.md).
Earlier deployment sections remain historical, not alternative current startup
instructions. In particular, do not mix `docker-compose` and `torizon` projects.

## Installer release 2026-09-05

The new `L260009_V10_Torizon_7.7.0_2026-09-05.tar.zst` installer in
`/home/skoda/TorizonImages/L260009_V10/output/` incorporates the Module 2
validated ELF and both batch-bridge PHP files. Base is the corrected r6 image;
old artifacts remain available. `INSTALLATION-2026-09-05.md` and
`SHA256SUMS.2026-09-05` accompany it.

Production-image paths deliberately replace the board-local development
overrides described below:

- `/usr/lib/firmware/l260009/2026-09-05_L260009_V10-imx8mm_M4.elf`;
- image-owned `/usr/libexec/l260009/l260009-m4-start` selects that dated path;
- `/usr/share/l260009/{rpmsg_http_bridge.php,status_batches.php}` are read-only
  mounted into `/opt/l260009/` of the unchanged bridge container image.

There is no dependency on the development staging directory or the local
systemd override. The old image-owned ELF remains inactive rollback material.
No Module 2 identity/private keys or live state were cloned. PHP/web/container
images are unchanged from r6; Compose differs only by the two bridge mounts.
The image was unpacked again into an independent verification volume; ELF and
bridge hashes match Module 2. Starter, service, network and archive integrity
were checked. Installing this newly packaged image on hardware remains an
explicit next acceptance test; Module 2 itself was not reflashed for packaging.

New OSTree commit:
`1d9dfaf65ac6a029f3750273f077f6bf4e9b55b5f0477b5527cca10f8bc3947e`.
Builder sources are retained under `builder/update-2026-09-05/` and
`builder/bundle-2026-09-05/`. Isolated Docker volumes are
`l260009-image-20260905`, `l260009-deploy-20260905`, and
`l260009-verify-20260905`. During rebuild from a container-enabled input, deploy
recalculates rootfs size but retains the old `filelist`; remove that old list
from the new OS-only manifest before `combine` so container entries and sizes
are added exactly once. Auto-install and auto-reboot remain disabled.

This document records the deployed startup order for the L260009 Verdin M4
status path. It is project-specific and does not define a generic LunaOS boot
mechanism.

## Module 2 batch-bridge update (2026-09-05)

The newer Module 2 image (`verdin-imx8mm-08596545`, SSH alias
`l260009-torizon-board2`) differs from the older deployment table below:
its original firmware is `/usr/lib/firmware/l260009/zephyr.elf`, its M4 starter
is `/usr/libexec/l260009/l260009-m4-start`, and the Compose project is `torizon`.
Its web application and bridge are image-owned, not host-file mounts.
Do not change this installed Compose project to the older `docker-compose`
name: that would select a different database volume.

The batch migration uses a reversible local override:

- Firmware: `/home/torizon/2026-09-05_L260009_V10-imx8mm_M4.elf`.
- Source staging/deployment directory (must be retained):
  `/home/torizon/luna-m4-update-4rZNYe` with the bridge PHP files, starter,
  tested ELF, decoder test, install inputs and `previous-zephyr.elf` backup.
- `/etc/systemd/system/l260009-m4.service.d/90-luna-update.conf` replaces only
  ExecStart with `/bin/sh` plus the deployed starter. This starter configures
  the firmware search path for `/home/torizon` on every boot and requests
  `2026-09-05_L260009_V10-imx8mm_M4.elf`. The active script has one
  `firmware_name` constant for both file validation and remoteproc selection;
  it does not rely on a `zephyr.elf` compatibility symlink. The systemd
  ExecStart path and diagnostic-script symlinks do not embed an ELF filename
  and remain valid. Image-owned older starter/ELF and staging backups are
  inactive rollback material, not alternate autostart paths.
- `/var/sota/storage/docker-compose/docker-compose.override.yml` bind-mounts
  only `rpmsg_http_bridge.php` and `status_batches.php` into the existing bridge
  image. Base Compose, PHP endpoints, web assets and database configuration are
  unchanged. The existing default Compose command loads this override at boot.

The M4 restart also triggers the installed dependent Docker/Compose service
chain. Expect a temporary web/database outage and allow this chain to finish;
do not race it with a second manual Compose invocation. The initial rollout
overlapped these startups; all services subsequently returned healthy.

Rollback restores the paired old M4/bridge: stop the dependent Compose service,
remove only the two override files above, run `systemctl daemon-reload`, restart
`l260009-m4.service`, then start `docker-compose.service`. The original
image-owned ELF and bridge are untouched. Retain the staging backup until the
rollback/update has been verified. The current M7 batch producer is intentionally
not compatible with that old bridge; rollback restores the prior no-data state.

For a future final Torizon image, include both updated PHP bridge files in its
bridge image and the matching M4 ELF in its firmware payload. The local overrides
are an installed development update, not a rebuilt distributable OS image.

M4 ELF SHA-256:
`da120fa02fb750024440e100832e41e3a708880afb4d1621c8ff962e37329226`.
Build used 88,224 B FLASH and 27,108 B RAM; two pre-existing unused E31B PIT
variable warnings occur on this M4 target. No M7 source or firmware changed.
Batch framing, mapping and validation are defined in
[sensor status path](l260009-sensor-hmi-link.md).

Deployment verification: firmware and both installed PHP files matched local
SHA-256 values. Isolated PHP decoder regression tests and PHP syntax check
passed in the existing container image. After 300 s, bridge counters showed
1200 frames, 299 complete trains, zero invalid/CRC or resynchronization events,
and exactly one reserve mapping to `2,3,4,5,6,7,9`. The initial partial train
produced two incomplete-part observations; one HTTP failure and two unavailable
publications occurred during startup. None of these counters increased after
the first 30-second report. Maximum observed HTTP duration was 48 ms.

A subsequent 120-second HTTP check returned 120 successful samples in one
bridge session, sequence 175 through 294. All seven NOx slots reported
`wait-for-drw`; six temperature readings were available, while reserve port 9
had no valid temperature (represented as zero under the unchanged interface,
with the slot not `operating`). This verifies telemetry transport, not valid
NOx/O2 measurement or physical heater/DRWReady operation. No sensor controls
were sent. A subsequent full Module 2 reboot verified the dated filename and
autostart: boot ID changed from `a4d154e4-4996-491c-aafb-dcbecbdb3210` to
`fa218991-9495-4ee7-84b8-44db7e620f48`; remoteproc reported `running` with
`2026-09-05_L260009_V10-imx8mm_M4.elf`, its hash matched, RPMsg reappeared,
and M4/Compose plus all four containers started automatically. The active
`/home/torizon/zephyr.elf` was renamed, not retained as a compatibility link.
The previous starter is saved as `l260009-m4-start.before-rename` in the
deployment directory. This board-local change does not update the separately
distributed Torizon installer archive.
After reboot, 21 HTTP samples over 100 seconds advanced from sequence 72 to
172 in one session; reserve mapping returned after its 120-second grace.
At 180 seconds the bridge reported 720 frames, zero invalid/CRC/resync events,
179 complete trains and mapping `2,3,4,5,6,7,9`. Startup totals included three
incomplete-part observations, two HTTP errors and two unavailable publications.
Port 9 subsequently delivered gas data but no valid temperature, so its slot
was correctly `invalid` under the existing all-fields-valid averaging contract.

## Additional supervised recovery (2026-09-06)

The new source requires the native M4 supervisor, matching ELF address/hash
manifest and PID1 hardware-watchdog configuration described in
[MCU platform and watchdogs](mcu-platform-and-watchdogs.md). These additions
are not automatically present in the previously released 2026-09-05 image.
The oneshot M4 service alone is not a firmware liveness monitor.

## Startup order

```text
multi-user.target
  -> l260009-m4.service
       -> wait for remoteproc0
       -> load /home/torizon/zephyr.elf
       -> start remoteproc
       -> wait for a character device /dev/ttyRPMSG*
  -> docker.service
  -> docker-compose.service
       -> db
       -> web
       -> status-bridge
       -> ntp-server
```

`docker-compose.service` has a project drop-in which requires and follows
`l260009-m4.service`. The status bridge also tolerates a later RPMsg device
recreation: it discovers the current `ttyRPMSG*` suffix and performs the
one-byte endpoint handshake whenever it opens the device.

## Deployed files

| Repository source | Torizon destination |
| --- | --- |
| `src/apps/L260009_V10/linux/l260009-m4-start` | `/usr/local/sbin/l260009-m4-start` |
| `src/apps/L260009_V10/linux/l260009-m4.service` | `/etc/systemd/system/l260009-m4.service` |
| `src/apps/L260009_V10/linux/docker-compose.service.d/l260009.conf` | `/etc/systemd/system/docker-compose.service.d/l260009.conf` |
| `src/apps/L260009_V10/linux/docker-compose.rpmsg.yml` | `/var/sota/storage/docker-compose/docker-compose.rpmsg.yml` |
| `src/apps/L260009_V10/linux/Dockerfile.php-apcu` | `/var/sota/storage/docker-compose/Dockerfile.php-apcu` |
| `src/apps/L260009_V10/linux/l260009-transient-data.conf` | `/var/sota/storage/docker-compose/l260009-transient-data.conf` |
| `src/apps/L260009_V10/linux/Dockerfile.chrony` | `/var/sota/storage/docker-compose/Dockerfile.chrony` |
| `src/apps/L260009_V10/linux/l260009-chrony.conf` | `/var/sota/storage/docker-compose/l260009-chrony.conf` |
| `src/apps/L260009_V10/linux/42-ethernet0.network` | `/etc/systemd/network/42-ethernet0.network` |
| `src/apps/L260009_V10/linux/l260009-rtc-sync` | `/usr/local/sbin/l260009-rtc-sync` |
| `src/apps/L260009_V10/linux/l260009-rtc-sync.service` | `/etc/systemd/system/l260009-rtc-sync.service` |
| `src/apps/L260009_V10/linux/l260009-rtc-sync.timer` | `/etc/systemd/system/l260009-rtc-sync.timer` |
| `src/apps/L260009_V10/linux/rpmsg_http_bridge.php` | `/var/sota/storage/lamp/rpmsg_http_bridge.php` |
| `src/apps/L260009_V10/linux/l260009-m4-status` | `/usr/libexec/l260009/l260009-m4-status` |
| `src/apps/L260009_V10/linux/l260009-system-status` | `/usr/libexec/l260009/l260009-system-status` |
| `src/apps/L260009_V10/linux/l260009-status-tmpfiles.conf` | `/usr/lib/tmpfiles.d/l260009-status.conf` |

The network unit matches the effective Torizon 7 interface name
`ethernet0`. `end0` is only an alternative name on the deployed 7.7.0 image
and must not be used as the sole match criterion.  The address is configured
without carrier so the fixed server identity remains visible during cable and
carrier diagnosis; DHCP traffic naturally still requires a physical link.

At boot, systemd-tmpfiles creates `/home/torizon/m4-status.sh` and
`/home/torizon/l260009-status.sh` as convenient links to the image-owned,
read-only diagnostic scripts.  Existing user files at those paths are not
overwritten.

The Compose project name is deliberately `docker-compose`. The deployed
MariaDB data volume is named `docker-compose_kwk-db-data`; changing the project
name would select a different volume and make the existing database appear
empty.

## Failure behaviour

- Missing remoteproc or RPMsg readiness makes the M4 unit fail visibly and
  retry after five seconds.
- The Linux status bridge waits for RPMsg and reconnects after device
  recreation.
- Status values are not persisted. Values lost while E31B, M4, RPMsg, Linux or
  HTTP is unavailable are dropped as intended.
- The one-hertz `sps_data.php` writes and high-frequency `hmi_data.php` reads
  are transient APCu traffic and are excluded from Apache access logging. PHP
  errors and other web requests remain logged.
- The kernel initializes Linux time from the battery-backed external RTC before
  userspace starts.  The `ntp-server` container runs chronyd with `-x`, serves
  that host time only on `192.168.86.1:123/udp`, and advertises it to the SPS
  network through DHCP option 42.  It cannot adjust the host clock.  The DHCP
  server keeps `EmitRouter=no`, so it never advertises the Torizon module as the
  normal SPS-network gateway.
- The host and PHP-side local-time representation is `Europe/Berlin`; the RTC
  remains in UTC and NTP continues to transport absolute time.
- While a maintenance Internet connection is present, systemd-timesyncd may
  improve the host time from an external source.  The hourly RTC timer copies
  system time to the external RTC only when systemd reports a confirmed network
  synchronization.  The timer is silent and makes no RTC change on offline,
  unsynchronized boots.
- `systemctl status l260009-m4.service docker-compose.service` and the bridge's
  30-second diagnostic line are the primary startup diagnostics.

## SPS-network address conflicts

The Torizon DHCP pool is `192.168.86.20` through `192.168.86.39`.  A client
which retains a lease while the Verdin module is moved to another layer-2
network can collide with a statically configured or independently leased host
on that network.  Such a collision can look like a failed Torizon network even
when `ethernet0` is configured: requests arrive at `192.168.86.1`, but replies
are sent to the MAC address currently associated with the duplicate client IP.

For rescue setups, give the development host a unique address outside the DHCP
pool (for example `192.168.86.2/24`, without a gateway) or renew its lease only
after confirming that the requested address is unused.  Verify both ends with
`ip neigh`; a reboot of the Verdin module cannot resolve a duplicate address on
the surrounding network.
