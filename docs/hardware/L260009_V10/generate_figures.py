"""Generate measured PCB-pad sketches; run with KiCad's system Python.

Usage: /usr/bin/python3 generate_figures.py /path/to/source.kicad_pcb
Does not alter the source PCB. Drawings are component-side, not cable views.
"""
import html
import pathlib
import sys
import pcbnew

board = pcbnew.LoadBoard(sys.argv[1])
out = pathlib.Path(__file__).parent / 'assets'

def svg(name, body, width, height):
    (out / name).write_text(f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {width} {height}"><style>text{{font-family:Arial,sans-serif;fill:#193548}} .pin{{fill:#fff;stroke:#193548;stroke-width:1.5}}</style>{body}</svg>')

def pins(ref, filename):
    f = board.FindFootprintByReference(ref)
    pads = [p for p in f.Pads() if p.GetNumber()]
    x0 = min(pcbnew.ToMM(p.GetPosition().x) for p in pads)
    y0 = min(pcbnew.ToMM(p.GetPosition().y) for p in pads)
    body = f'<text x="15" y="22" font-size="17" font-weight="bold">{ref} · PCB top view</text>'
    for p in pads:
        x = 45 + (pcbnew.ToMM(p.GetPosition().x)-x0)*9
        y = 50 + (pcbnew.ToMM(p.GetPosition().y)-y0)*9
        body += f'<rect x="{x-12}" y="{y-12}" width="24" height="24" rx="{0 if p.GetNumber()=="1" else 12}" class="pin"/><text x="{x}" y="{y+5}" text-anchor="middle" font-size="14">{p.GetNumber()}</text>'
    svg(filename, body, 230, 245)

pins('J1', 'j1-pins.svg')
pins('J50', 'j50-pins.svg')
pins('J45', 'j45-pins.svg')

box = board.GetBoardEdgesBoundingBox()
x0,y0 = pcbnew.ToMM(box.GetX()),pcbnew.ToMM(box.GetY())
w,h = pcbnew.ToMM(box.GetWidth()),pcbnew.ToMM(box.GetHeight())
s=3.6
body=f'<rect x="25" y="35" width="{w*s}" height="{h*s}" rx="5" fill="#edf3ef" stroke="#385d4c"/>'
refs = {'J1':'J1 · 24 V','F1':'F1 · blade','F2':'F2 · cartridge','J20':'J20 · EARTH','J25':'P2 TC','J32':'P2 NOx','J26':'P3 TC','J31':'P3 NOx','J33':'P4 TC','J38':'P4 NOx','J34':'P5 TC','J37':'P5 NOx','J39':'P6 TC','J44':'P6 NOx','J40':'P7 TC','J43':'P7 NOx','J45':'P8 TC','J50':'P8 NOx'}
for ref,label in refs.items():
    f=board.FindFootprintByReference(ref)
    pads=[p for p in f.Pads() if p.GetNumber()]
    xs=[25+(pcbnew.ToMM(p.GetPosition().x)-x0)*s for p in pads]
    ys=[35+(pcbnew.ToMM(p.GetPosition().y)-y0)*s for p in pads]
    body+=f'<rect x="{min(xs)-5}" y="{min(ys)-6}" width="{max(xs)-min(xs)+10}" height="{max(ys)-min(ys)+12}" fill="#9dd2bb" stroke="#315746"/>'
    for p,x,y in zip(pads,xs,ys):
        body+=f'<circle cx="{x}" cy="{y}" r="2" fill="{ "#bf4539" if p.GetNumber()=="1" else "#315746"}"/>'
    if ref in ['F1','J1']: tx,ty=min(xs)-4,min(ys)-12
    elif ref=='F2': tx,ty=min(xs)-38,max(ys)+17
    else: tx,ty=min(xs)-9,max(ys)+19
    body+=f'<text x="{tx}" y="{ty}" font-size="10">{html.escape(label)}</text>'
body+='<text x="30" y="20" font-size="14">Component-side locator · same orientation as pin sketches · red dot = pin 1</text>'
svg('connector-map.svg',body,w*s+50,h*s+80)

def wiring(filename, left, right, destinations, rows):
    """Right-hand pins ascend numerically; shield is never a fictitious pin.

    Each row is (left label, zero-based destination row, drawing colour).
    White under-strokes separate crossing wires: crossings are not junctions.
    """
    assert sorted(row[1] for row in rows) == list(range(len(destinations)))
    body=f'<text x="15" y="25" font-size="16" font-weight="bold">{left}</text><text x="460" y="25" font-size="16" font-weight="bold">{right}</text>'
    for i, label in enumerate(destinations):
        body += f'<text x="460" y="{58+i*34}" font-size="14">{html.escape(label)}</text>'
    for i, (label, target, colour) in enumerate(rows):
        y, end_y = 53+i*34, 53+target*34
        # Stagger diagonal starts so multiple crossings do not coincide.
        start_x = 245+i*13
        path = f'M 220,{y} H {start_x} L {start_x+100},{end_y} H 440'
        body += f'<text x="15" y="{y+5}" font-size="14">{html.escape(label)}</text>'
        body += f'<path d="{path}" fill="none" stroke="white" stroke-width="8" stroke-linejoin="round"/>'
        if colour == '#ffffff':
            body += f'<path d="{path}" fill="none" stroke="#75808a" stroke-width="5" stroke-linejoin="round"/>'
        body += f'<path d="{path}" fill="none" stroke="{colour}" stroke-width="3" stroke-linejoin="round"/>'
        for x, cy in [(220, y), (440, end_y)]:
            body += f'<circle cx="{x}" cy="{cy}" r="3.5" fill="{colour}" stroke="#52616b" stroke-width="1"/>'
    if filename == 'nox-wiring.svg':
        # Show termination beyond the sensor pin labels, not on board wiring.
        body += ('<path d="M 548,121 H 588 V 130 M 588,146 V 155 H 548" '
                 'stroke="#193548" stroke-width="2" fill="none"/>'
                 '<rect x="583" y="130" width="10" height="16" '
                 'fill="#fff4e8" stroke="#193548" stroke-width="2"/>'
                 '<circle cx="548" cy="121" r="3" fill="#193548"/>'
                 '<circle cx="548" cy="155" r="3" fill="#193548"/>'
                 '<text x="605" y="128" font-size="12" font-weight="bold">120 Ω</text>'
                 '<text x="605" y="143" font-size="11">Sensor-end plug</text>'
                 '<text x="605" y="158" font-size="11">NOT at mainboard</text>')
    svg(filename,body,740,70+len(rows)*34)

wiring('nox-wiring.svg', 'Mainboard · J50', 'MOTORTECH · sensor pins',
       ['1 · L+', '2 · L−', '3 · CAN Lo', '4 · CAN Hi',
        '5 · CAN identifier', 'Cable shield (not a signal pin)'],
       [('1 · switched +24 V', 0, '#d62828'),
        ('2 · CODE (open on P8)', 4, '#9253b5'),
        ('3 · CAN H', 3, '#138444'),
        ('4 · CAN L', 2, '#ffffff'),
        ('5 · GND / 0 V', 1, '#161616'),
        ('6 · EARTH', 5, '#858585')])
wiring('thermo-wiring.svg', 'Mainboard · J45', 'Thermocouple module · J3',
       ['1 · GND / 0 V', '2 · +24 V', '3 · RS-485 B', '4 · RS-485 A',
        'Cable shield (not a J3 pin)'],
       [('1 · switched +24 V', 1, '#d62828'),
        ('2 · RS-485 A', 3, '#0077bb'),
        ('3 · RS-485 B', 2, '#df8300'),
        ('4 · GND / 0 V', 0, '#161616'),
        ('5 · EARTH', 4, '#858585')])
