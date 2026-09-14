# Luna Monitor web interface

Status: canonical initial frontend guideline

The delivered generic System shell and separate L260009 tab, including the
explicit timing-color policy, are specified in
[Generic System page](generic-system-page.md). Detailed Runtime tabs and focus
arbitration below remain later design targets, not currently delivered features.

## 1. Purpose and portability

The Luna Monitor frontend is a static HTML/CSS/JavaScript application. It
visualizes the versioned JSON API defined by the bridge contract and sends
explicit user commands through that API.

It has no dependency on Python-specific HTML generation. The same static files
can later be served by the local Python bridge, a Torizon/Linux webserver, a
Luna controller with its own HTTP/JSON implementation, or a development mock
server. Changing the server implementation must not require rewriting page
logic while the `/api/v1` contract remains supported.

## 2. Initial layout

```text
+------------------------------------------------------------------+
| target | connection | CPU average/peak | RAM free/total | uptime |
+------------------------------------------------------------------+
| System | Runtime | L260009 Sensors | manifest-driven tabs        |
+------------------------------------------------------------------+
|                     selected tab content                         |
+------------------------------------------------------------------+
| Events / Zephyr log                         pause  clear  filter  |
+------------------------------------------------------------------+
```

The global header stays visible on every tab. CPU and RAM update approximately
once per second from cached common health state. Stale/disconnected state must
be obvious and must not present old values as live.

The log area remains available below every tab. Collapsing, resizing or pausing
it changes only browser presentation, never target logging or bridge activity
policy.

## 3. Manifest-driven tabs

At startup and after a target session change, JavaScript fetches the manifest.
A local renderer registry maps known application/process combinations to page
modules:

```javascript
const renderers = {
  system: createSystemTab,
  runtime: createRuntimeTab,
  l260009: createL260009SensorTab,
};
```

The initial mapping may deliberately be fixed. The target advertises numeric
identity and capability; it never sends JavaScript, HTML or filesystem paths.

Rules:

- common System and Runtime tabs appear only when supported;
- the L260009 tab requires a supported LunaPLC version and expected application ID;
- unknown processes may appear in a read-only unsupported-information panel;
- absent processes do not leave broken empty tabs;
- unsupported LunaPLC versions produce an explicit compatibility message and no controls.

## 4. JSON consumption

All values are read from `/api/v1`; JavaScript never opens serial devices. The
frontend distinguishes valid/fresh, valid/stale, unavailable, unsupported,
disconnected and failed-command states.

It does not turn `null` into zero. A display dash is presentation only. Unknown
numeric status codes remain visible for diagnosis rather than being silently
mapped to a known state.

JSON numeric syntax always uses `.`. Locale-specific commas, unit labels and
date/time rendering are presentation concerns only.

## 5. Refresh policy

The browser reads bridge snapshots. It reports its active Process/View to the
bridge, but refresh timers do not directly determine UART rate. The bridge
aggregates multiple browser clients and sends one bounded `HOST_HEARTBEAT`
activity state to the target.

Recommended initial refresh:

```text
global health:           1 s
visible sensor page:     1 s
visible runtime summary: 1 s
detailed tasks/IRQs:     1..2 s while visible
manifest:                connection/session change only
logs:                    incremental 250..1000 ms
```

Background tabs refresh more slowly or only on activation. Multiple browser
windows must not multiply MCU traffic. A newer publication shall not be
overwritten by an older sequence.

## 6. Global health header

The delivered shared header has the same layout on System and project pages:
the translated full project title on the first row, compact CPU/RAM percentages
(always one decimal place), timing status and a smaller hardware serial number
on the second, navigation buttons below. Detailed
timing reasons are available as a tooltip and on System. Heartbeat/connection
reason and uptime are in the footer. When the target is not online (including
stale heartbeat or HTTP failure), the title reads only Offline and the metric
row is hidden; navigation remains available. Missing online identity or metrics
are shown as unavailable, never guessed. Reconnection restores the header.

The Python server's local project-title database is
`scripts/luna/monitor_projects/titles.json`, mapping numeric application IDs
to translation keys in the existing German/English catalogs. Diagnostics
exposes the optional `project_title_key`; unknown projects fall back to the
firmware's project name. This presentation mapping never changes identity,
protocol compatibility or adapter selection. Restart the server after editing
the mapping, then reload the browser.

The broader original health-header design below remains a future target;
firmware/build details and cumulative counters currently reside on System.

The header displays at least target/application and firmware/build identity,
connection state, uptime, CPU one-second average and 1-ms peak, free/total RAM,
and scheduler missed-FastRun/dropped-Main-frame/recovery state. It also shows
the cumulative number of scheduler callbacks that completed in the third and
fourth 10-ms frame of their active Main cycle.

Firmware/build identity is a bounded Core-service display identity; the monitor
contract does not require a separate numeric firmware ID.

Percent values are calculated from validated fields. RAM uses the target's
declared complete usable SRAM denominator, not an unexplained heap subregion.
Unknown metrics display `n/a`. Severity uses text/icon information as well as
color.

## 7. Runtime tab

The Runtime tab contains:

- current CPU average/peak and scheduler state;
- tasks keyed by stable `(task_id, callback_id)`;
- queue/phase, calls, average, maximum and overrun count;
- reserve use, missed/dropped FastRun executions, extended cycles, dropped Main
  frames, callback completions in the third/fourth Main frame and
  continuous-recovery state;
- retained short history where supported;
- interrupt vector/name, count, total, average and maximum;
- most recent failed-cycle/FATAL summary when available.

While the Runtime Process/View is active, the target publishes detailed entries
by index or bounded fixed groups and the bridge caches them. Browser-side
sorting/filtering does not issue a new MCU request for every click. Callback
overrun, reserve use, missed FastRun, dropped Main frame, continuous recovery and
high CPU are distinct conditions.

## 8. System tab

The System tab contains identity, versions, session/boot information, process
manifest, communication diagnostics, uptime, memory providers and recent
system-level faults. Every metric identifies whether it is cumulative, an
interval delta or a gauge. Frontend calculations never reset target counters.

## 9. L260009 sensor tab

The initial page represents sensor places 2 through 9 using existing project
nomenclature. It shows physical port, sensor/communication state, requested
power, temperature, NOx, O2, value age/validity, dewpoint request/condition/
release and relevant errors.

A valid thermocouple temperature remains visible independently of the combined
NOx/O2 process-value validity. Its age is shown and values older than the
three-second control freshness limit are visibly stale. The page also decodes
the four DATA1 two-bit states as `P/H/N/O` with `V`, `W`, `F` and `-`, and
shows dewpoint request, satisfied local condition and transmitted release as
three separate gates. This distinction makes a dewpoint override observable
without falsely implying that CAN presence, power or the global heat-up token
has already permitted release.

Missing values display `-` or `n/a`, never a fabricated physical zero unless
the application explicitly transmits a valid zero.

Commands are explicit state setters:

```text
Enable power
Disable power
Set dewpoint override
Clear dewpoint override
```

There is no toggle action. A timeout is not displayed as success. The explicit
dewpoint override simulates a satisfied local dewpoint condition and requests
DRWReady transmission even before CAN presence has been observed. It retains
the power gate and existing single-sensor heat-up arbitration.

## 10. Persistent log window

The lower window displays bridge-provided records with bridge sequence, target
uptime/time, receive time, severity, source, message and gap/drop indication.
Initial controls are pause/resume scrolling, severity/source filters, clear
local view and copy/export.

Clearing the browser does not clear target counters or bridge state. The DOM
retains a bounded number of rows. Text uses safe text APIs, never untrusted
`innerHTML`.

## 11. Static implementation and dependencies

The first implementation uses ordinary HTML, CSS and JavaScript ES modules.
This covers tabs, cards, tables and logs without a mandatory Node/npm build
chain. No CDN resources are allowed. Required third-party assets are local,
versioned and license-documented.

A later framework may consume the same JSON API. Framework concepts must never
leak into the MCU or Python contracts.

The initial design prioritizes a usable industrial diagnostic view: responsive
layout, readable IDs/logs, clear GOOD/WARNING/ERROR/STALE distinction, keyboard
operation, visible focus and no animation required to understand a fault.

## 12. Error handling

- HTTP unavailable: show reconnecting and mark retained state stale;
- target disconnected: disable mutations but retain diagnostics visibly stale;
- command timeout: show unknown outcome and refresh authoritative state;
- incompatible process: disable controls and state why;
- invalid JSON/schema: reject that snapshot rather than fabricating fields;
- log gap: show a gap marker and dropped count;
- browser timer throttling: use record age/session, not assumed timer precision.

## 13. Security boundary

Read-only local diagnosis may begin without users when the server binds to
loopback. LAN-accessible mutation needs an explicit security design.

Frontend capability is never authorization. Bridge and target both validate
commands. Future programming requires separate authentication, confirmation,
integrity, activation and rollback workflows.

## 14. Verification

Frontend fixtures cover connection/session changes, valid/invalid/stale/zero
measurements, unknown processes/status/version, command success/rejection/
timeout, sequence gaps/out-of-order state, bounded logs and operation with both
the Python bridge and a standalone mock server.

The delivered frontend contains no runtime network dependency outside the
selected Luna server.

## 15. Delivered thermocouple layout and localization

The thermocouple default view stacks the measurement table above the chart,
with a third explanation column and minimal spacing. The optional Compact
checkbox selects the side-by-side desktop view. Calibration stays below both.
Revision 12 adds a separate, explicitly displayed EEPROM temperature offset
and save form. Raw board temperature/voltage remain unchanged; T_live and the
interpretation curves apply the separately confirmed offset. The legacy master
receives the same correction through XB. See the
[per-sensor retrofit procedure](l260007-thermocouple.md#batch-retrofit-procedure-50-returned-sensors).
Noise is displayed in delta-T's explanation column as "Measurement noise: … K*"
with four decimal places and no ± prefix; drift has its own table row.
Both statistics use the last 30 seconds of live data; the footnote explains that
noise is the residual scatter of live temperature about the linear fit, not
delta-T uncertainty or guaranteed measurement accuracy. EEPROM calibration
still collects ten new MCU measurements and is unaffected by these statistics.

All UI labels and application-generated user messages are maintained in
`scripts/luna/web/locales/de.json` and `en.json`. The shared `i18n.js` selects
the first supported language from `navigator.languages`, matching regional
variants (for example de-AT to de). Unsupported-only preferences use English.
Reload after changing browser language preferences. Thermocouple number
formatting follows the selected locale; chart data remain unrounded and axis
labels retain two decimal places.

HTML uses `data-i18n` and translated title/aria-label attributes; dynamic text
uses stable catalog keys and numbered placeholders. Backend messages use the
same catalogs through `monitor_i18n.py`, preserving existing API wording for
older clients. The browser translates known messages; raw device logs, JSON
diagnostic dumps, identifiers and external technical errors remain verbatim.
Catalog HTML templates contain only trusted local markup; dynamic device data
must remain escaped before interpolation into HTML.

To add a language, copy the complete English catalog with unchanged keys and
placeholders, add the language to `i18n.js` and explicitly allow its static
route in the Python HTTP handler. No external service or dependency is needed.
Restart the Python monitor once after installing this change so the new asset
routes and backend catalogs are loaded, then reload the page.
