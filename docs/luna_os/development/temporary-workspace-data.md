# Temporary workspace data

Status: project-owner decision, 2026-09-14.

Use **`<workspace>/temp/`**, a sibling of the `luna-plc/` Git repository,
for local task outputs, temporary test captures, analysis intermediates and
generated exports. From the repository root this is `../temp/`; from the
workspace launcher directory it is `temp/`. Do not recreate a temporary directory
inside the repository. Existing native build directories remain in `../build/`.

Derive the path from the repository/workspace root, not an arbitrary current
working directory. Prefer a named task subdirectory and explicit output options.
Tests, test fixtures, reusable scripts and canonical reports remain in Git;
generated results do not become source just because a test created them.
OS-managed ephemeral files and adjacent files needed for atomic replacement are
not relocated by this rule.

The owner authorizes agents to create and clean task data in this directory.
Other external directories remain outside this exception. Filesystem sandbox
permissions are separate and must still be respected.

## Retention and cleanup

- Inspect existing contents and documentation references before deleting.
- Delete disposable intermediates and demonstrably redundant obsolete copies.
  Verify duplicates by content, not only by name, timestamp or file size.
- Preserve raw measurements and matching ELF symbols that support test reports,
  validated release packages, unique hardware/configuration inputs and uncertain
  historical data. A directory called `temp` is not blanket permission to erase
  these records.
- Keep hardware snapshots needed to reproduce documentation internally usable;
  do not replace a differing PCB with another revision merely to save space.
- Do not follow symlinks while cleaning or modify the original hardware source.
- Record significant cleanup with removed paths, reasons and retained evidence.
  New long-lived releases or indispensable evidence need deliberate archival;
  the local temporary directory is not their sole durable backup strategy.

## Migration and first cleanup

The owner moved the former repository `temp/` to workspace `temp/`. References
in the hardware assembly source notes and E31B/A156 test documentation were
adjusted. Existing evidence filenames are retained to preserve those references.
The local `../temp/README.md` and cleanup manifest describe the retained data and
the files removed during the initial cleanup.

## Bring-up cleanup, 2026-09-15

The obsolete `build-a156-013/` generated tree was removed after preserving its
matching ELF symbols, configurations and signed app in
`a156-pre-migration-artifacts/`. Current A156 component-set artifacts remain in
`a156-component-set/`. The superseded `firmware-journal-tests/` build was removed;
current passing tests and results remain in `test-firmware-journal/`.
`../temp/cleanup-2026-09-15.json` records removed sizes/reasons and hashes of the
preserved artifacts. N947 original flash, hardware snapshots, fault-injection
packages and reset/watchdog evidence were retained.
