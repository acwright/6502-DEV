"""The DEV Rev 1.0 build guide: the DEV Board, the DEV Output Board and the DEV LCD Board at Rev 1.0. Tools/build-notes/
guides.py builds it into Docs/Build Guide/Rev 1.0/DEV Build Guide.pdf. The text follows BOM.md's build notes; the
figures are drawn from the DEV Board's PCB file."""
from guide import *  # noqa: F401,F403
from figs import marked
from _dev_common import boards_page, power_on_page, teensy_pages

GUIDE = {
    'computer': 'DEV',
    'rev': '1.0',
    'boards': [('DEV', 'DEV Board', '1.0'), ('DEV', 'DEV Output Board', '1.0'), ('DEV', 'DEV LCD Board', '1.0')],
    'svgs': {'dev': ('DEV', 'DEV Board', '1.0')},
}
BLUE_ = '#1f5fbf'


def pages(G):
    p1 = f'''
<h1>DEV Rev 1.0: Build Guide</h1>
<p class="sub">How to build a DEV from Rev 1.0 boards. A DEV Rev 1.0 needs nothing beyond its parts lists. Change 1 is a check that the pull-ups are the right value, and change 2, which is optional and hasn't been tried, makes the USB-C port act as Rev 1.1's does.</p>
{changes_table([
    ("Check R1–R4 are 10 kΩ, not 1 kΩ", "DEV Board 1.0", "A board that came with 1 kΩ fitted"),
    ("Optional: pull J6's CC pins up, not down", "DEV Board 1.0", "Only for a USB-C device that waits for a host's pull-up"),
])}
{render('DEV', 'DEV Board', '1.0', width='80%')}
<div class="cap" style="text-align:center"><b>The DEV Board Rev 1.0,</b> rendered from its PCB.</div>
'''
    p3 = f'''
{h2(1, "DEV Board: R1–R4 are 10 kΩ")}
<p>R1–R4 pull up <code>RDY</code>, <code>IRQB</code>, <code>NMIB</code> and <code>BE</code>. Rev 1.0 was first drawn with 1 kΩ there, and its files have said 10 kΩ since 2026-11-04: build from today's parts list and they are right. With a 1 kΩ pull-up, a device that pulls <code>IRQB</code> low sinks 5 mA, more than the 3.2 mA that the W65C22's and W65C21's IRQ outputs are rated for.</p>
{fig(marked('dev', [{'ref': r, 'label': '', 'grow': .3} for r in ('R1', 'R2', 'R3', 'R4')], margin=3, min_w=18, size=1.2), "<b>Figure 1.</b> R1–R4 on the DEV Board Rev 1.0, highlighted, beside U2.", "width:3.4in")}
{boxes("R1–R4 read 10 kΩ (marked 103 on an 0805 part). On a board that came with 1 kΩ (102), replace them.")}
{h2(2, "Optional: the USB-C port's CC pull-ups")}
<p>Rev 1.0 pulls J6's CC pins down to ground through R9 and R10 (56 kΩ); Rev 1.1 pulls them up to <code>5V_HOST</code>, as a USB-C host should. A keyboard or controller through a USB-A adapter, or one that simply runs from VBUS, works on Rev 1.0, as tested. A device on a USB-C to USB-C cable that waits for a host's pull-up may stay off. <b>This change hasn't been tried on a board.</b></p>
{fig(marked('dev', [{'pad': 'R9:1', 'label': 'R9 pad 1', 'at': 'right', 'grow': .25}, {'pad': 'R10:1', 'label': 'R10 pad 1', 'at': 'left', 'grow': .25}, {'pad': 'J7:1', 'label': 'J7 pin 1', 'color': BLUE_, 'at': 'right'}], margin=3, min_w=24, size=1.0), "<b>Figure 2.</b> R9's and R10's ground ends, pad 1, away from J6's CC tracks, and J7 pin 1, <code>5V_HOST</code>.", "width:3.6in")}
{boxes("Lift the ground end of R9, pad 1, off its pad, and the same for R10.", "Wire both lifted ends to <code>5V_HOST</code> at J7 pin 1.", "With the meter, power off: each lifted end beeps to J7 pin 1, and neither beeps to ground.")}
'''
    p4 = f'''
<h2>Check the DEV Board with the meter, with no power on</h2>
{table(["From", "To", "What this checks", "Expect"], [
    ["U1 pin 1 (VCC)", "U1 pin 2 (GND)", "VCC and GND not shorted", "<b>No steady beep.</b> A short chirp is the capacitors charging"],
    ["R2 pin 1 (IRQB)", "R2 pin 2 (VCC)", "The pull-up's value", "About 10 kΩ on the resistance range, with the Teensy out"],
], ["86pt", "92pt", None, "150pt"])}
{power_on_page(G)}
'''
    return [p1, boards_page(G), p3, *teensy_pages(3), p4]
