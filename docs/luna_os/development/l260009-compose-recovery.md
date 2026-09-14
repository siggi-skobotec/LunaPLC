# L260009 offline Docker recovery (2026-09-06)

Applies to the merged Torizon 7.7.0 installer, Compose project **torizon**.
The older split-file deployment using project `docker-compose` is historical
and must not receive this configuration without migration of its volume names.

## Observed failure and limits of diagnosis

On module serial 08596577, `kwk-db` retained network ID `bbf3f275...` while
`torizon_kwk-network` existed with ID `b813ac10...`. Docker was active, but the
database could not start; web and RPMsg bridge remained Created. The named
volume `torizon_kwk-db-data` remained present. Prior boot journals were absent
and the clock had jumped, so the original network deletion is not proven.

The old M4 Requires dependency could stop Compose on a remoteproc restart.
Its `ExecStop=compose down` removed containers and networks. The disabled
Torizon integrity checker retried `up` every ten seconds without repairing
stale attachments. Enabling that checker is not our solution: its installed
implementation depends on Internet access and escalates to broad prune actions.

## Canonical lifecycle

- Replace the complete `docker-compose.service`; do not rely on clearing
  dependency lists through drop-ins. Replace the existing `l260009.conf` with
  Wants/After ordering only. Verify effective `Requires` has no M4 dependency
  and `OnFailure` has no integrity checker. The image uses `/usr/libexec`;
  live OSTree maintenance uses writable `/usr/local/libexec`.
- M4 remains separately supervised. Its restart must not stop Docker, MariaDB
  or the web server. RPMsg bridge rediscovers recreated endpoints.
- Normal Compose stop uses `stop --timeout 20`, never `down`. Existing
  container IDs, named volumes and network are preserved.
- The preserved web container exposed a second reboot failure: its old
  `/var/run/apache2/apache2.pid` contained 117, which after reboot belonged to
  `s6-ftrigrd`, so Apache incorrectly reported already running. Image-owned
  `compose-runtime.yml`, loaded after the merged base configuration, mounts
  `/var/run/apache2` as 1-MiB tmpfs owned by the image's www-data UID/GID 33.
  The PID directory is therefore fresh on every container start. No database
  files or persistent configuration are placed in that tmpfs.
- One Python standard-library helper serializes its lifecycle commands with
  an exclusive, nonblocking flock. External maintenance/OTA must stop the
  service before issuing its own Compose mutations; the lock cannot control
  arbitrary external Docker commands.
- Before startup, resolve the authoritative merged Compose file to JSON;
  never log that JSON because it contains credentials. Inspect only containers
  labelled with project `torizon`. For each configured network, compare a
  nonempty stored attachment ID with the current network ID by name.
- Missing or changed network IDs cause only affected services to be recreated
  using `up --no-deps --force-recreate`. Then run the normal complete `up`.
  Empty IDs on not-yet-attached containers are normal, not corruption.
- Both paths use `--no-build --pull never`: recovery must work offline from
  installed images. No volume removal, image deletion, network pruning or
  implicit database reset. The persistent database must stay in the named
  volume `torizon_kwk-db-data`; container writable layers are replaceable.
- Commands have timeouts (inspection 60 s, targeted repair 100 s, full startup
  100 s, stop 110 s). systemd bounds a complete startup at 300 s and stop at
  120 s. Compose dependency layers can consume successive 20-second stop
  graces; an initial 40-second overall stop timeout proved too short on hardware
  and was corrected before release. Full startup polls readiness for 60 s,
  requiring running containers and passing runtime healthchecks where present.
  Compose 2.26 `--wait` rejected the bridge's disabled inherited healthcheck;
  direct bounded Docker inspection avoids that compatibility problem.
  Failure retries after 15 s; no parallel helper invocations. A timed-out Docker
  CLI does not cancel daemon work, so a retry reinspects state before acting.
  There is no claim of guaranteed recovery from a hung Docker daemon/storage.
- This is startup/recovery validation, not continuous HTTP health supervision.
  Runtime MCU watchdogs remain independent. PHP API and images are unchanged.

## Source and deployment

`src/apps/L260009_V10/linux/` supplies:

| Source | Installed purpose |
| --- | --- |
| `l260009-compose-supervised.py` | Serialized inspection, targeted recreation and start/stop |
| `compose-runtime.yml` | Additional volatile Apache runtime mount, beside the helper |
| `docker-compose-supervised.service` | Complete `/etc/systemd/system/docker-compose.service` replacement |
| `l260009-compose-ordering.conf` | Replacement `docker-compose.service.d/l260009.conf` |
| `99-luna-compose-recovery.conf` | Explicit matching lifecycle override retained for this deployment |

`scripts/luna/stage_torizon_recovery.py` creates a new Builder changes tree:
production ELF and hash/address manifest; native M4 supervisor and enabled unit;
supervised loader; PID1 watchdog settings; UART2/UART4 ownership overlay; current
PHP bridge sources; Docker recovery files. It rejects qualification firmware.
Every staged regular file is listed in `usr/share/l260009/recovery-release.sha256`.
Use a fresh changes directory. It is not an image builder by itself.

The installer must be based on the previous released image, not cloned live
Docker state or module SSH keys. Keep the previous container bundle and PHP
interface. Unpack the final installer into a separate verification volume;
check staged hashes, enabled unit, active starter selection and boot overlay.
The matching on-module test is necessary but does not replace a fresh physical
Easy Installer acceptance test.

## Verification

Six host tests cover readiness, unchanged/missing/replaced networks, unattached containers
and exclusion of other projects. On module 08596577 the real stale database
attachment was detected and repaired automatically; the same named volume
remained mounted, all four containers ran, and the main page returned HTTP 200.
No sensor or PHP protocol changes are part of this repair.

The final complete Compose restart stopped cleanly in 42.43 s and reached
readiness 33.38 s later. Network ID remained `b813ac10...`; all four containers
ran and HTTP returned 200. Bridge publications advanced 29 to 59 over 30 s,
with zero invalid/resync counts; startup totals of three incomplete fragments
and one HTTP error did not increase in that interval. A separate M4 restart
left database/web container IDs and start timestamps unchanged, with HTTP 200.

After the additional Apache-tmpfs correction, final reboot
`1bfc497d-ad58-48fa-84a5-5da185f65150` reached Compose readiness at 49.86 s
boot time without a failed startup attempt. All services/containers were active,
web healthy and HTTP 200; the web container ID remained `0144dec3...` across
reboot. The final installer is **2026-09-06 r4**, not the rejected r3 archive.
