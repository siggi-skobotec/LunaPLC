# L260009_V10 assembly aid

English delivery document: [PDF](assembly-guide.pdf), with editable,
offline-viewable [HTML source](assembly-guide.html). Keep the `assets` directory
beside the HTML file. The PDF has five A4 pages and embedded graphics.

## Source and verification

- User-selected mainboard: repository-relative
  `temp/2026-03-06_KWK_CanBUS_Plattform/2026-03-06_KWK_CanBUS_Plattform.kicad_pcb`.
- Hierarchical schematic with the same basename, exported with KiCad 10.0.6
  `sch export netlist --format kicadxml`.
- All 16 documented mainboard connector references were compared pad-by-pad
  against that netlist: no net-name differences.
- Thermocouple J3 mapping checked against the workspace's
  `dokumente/2026-04-07_V4R0 - ModBUS-Modul - Thermoelement/` schematic:
  1=GND, 2=24V, 3=transceiver B, 4=transceiver A.
- NOx counterpart taken from the public MOTORTECH 01.40.004-DE manual,
  Rev. 03/2021, pages 14, 24 and 25. Restricted service documentation is not included.
- Fuse numbering confirmed by the user against the PCB: F1 blade fuse,
  maximum 15 A; F2 cartridge fuse, fitted T 1.5 A. Old CAD values are not the
  installation ratings. Do not infer protected branches from those old values.
- PORT2–PORT8/HMI 1–7 mapping and installation power/earth requirements are
  delivery requirements provided by the user, not inferred firmware guarantees.
- Mandatory 120 Ω termination in each NOx sensor cable-side mating plug
  (sensor pins 3=CAN Lo, 4=CAN Hi) is a user-specified assembly requirement.
  It is drawn as a shunt resistor, with explicit junction dots, and repeated
  in the pre-power checklist. This change does not modify PCB termination.
- Original logo downloaded from `https://skobotec.de/img/logo_clean-white.png`.

## Rendering and editing

`generate_figures.py` uses KiCad's `pcbnew` module and exact PCB pad coordinates
to generate SVG connection locators and pin sketches. Wiring figures are
electrical mappings, not mating-face drawings. Run with system Python:

```sh
/usr/bin/python3 docs/hardware/L260009_V10/generate_figures.py path/to/board.kicad_pcb
kicad-cli pcb render --width 2000 --height 1300 --rotate '325,0,25' --quality high -o docs/hardware/L260009_V10/assets/board-3d.png path/to/board.kicad_pcb
```

Print the HTML at A4, 100% scale, with browser headers/footers disabled and
background graphics enabled. The document supplies its own page numbers.
Recheck every page after edits: fixed-size pages deliberately preserve the
short delivery layout but excessive content can overflow.

## Outstanding illustration limitation

The selected source copy still had filesystem modification time 2026-06-03
when reloaded on 2026-09-09. Its J1 Mini-Fit and F1 blade-fuse-holder model
paths were not available locally, so these bodies are missing in the 3D cover
image. The connector/pin sketches remain available independently. Replace
the cover rendering after the newly saved project copy/model paths are supplied.
No CAD sources, firmware or hardware were changed for this document.
