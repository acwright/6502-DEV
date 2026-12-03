"""The DEV Rev 1.1 build guide: the DEV Board, the DEV Output Board and the DEV LCD Board at Rev 1.1. Rev 1.1 needs no
hand work, so the guide gives the boards, the programmed parts, how to fit the Teensy, the meter check and the first power-on.
Tools/build-notes/guides.py builds it into Docs/Build Guide/Rev 1.1/DEV Build Guide.pdf."""
from guide import *  # noqa: F401,F403
from _dev_common import boards_page, power_on_page, teensy_pages

GUIDE = {
    'computer': 'DEV',
    'rev': '1.1',
    'boards': [('DEV', 'DEV Board', '1.1'), ('DEV', 'DEV Output Board', '1.1'), ('DEV', 'DEV LCD Board', '1.1')],
    'svgs': {'dev': ('DEV', 'DEV Board', '1.1')},
}
BLUE_ = '#1f5fbf'


NONE_ = none('<b>Hand work: none.</b> Build each board from its Rev 1.1 parts list in <code>BOM.md</code>, program the parts on page 2, and fit the Teensy as pages 3 and 4 say. The DEV Board\'s surface-mount parts come soldered from JLCPCB on a board bought assembled: check the listing.')
NOT_MADE = info("<b>No Rev 1.1 board has been made yet.</b> This guide comes from Rev 1.1's files. The DEV Board Rev 1.1 is Rev 1.0's circuit, which is tested, except that its USB-C port's CC resistors pull up, as a USB-C host's should. Each board's label, on page 2, says how far it is proven.")


def pages(G):
    p1 = f'''
<h1>DEV Rev 1.1: Build Guide</h1>
<p class="sub">How to build a DEV from Rev 1.1 boards. Rev 1.1 makes on its PCB the one change the Rev 1.0 guide makes by hand, its USB-C port's pull-ups, and its pull-ups are 10 kΩ in its files.</p>
{NONE_}
{NOT_MADE}
{render('DEV', 'DEV Board', '1.1', width='80%')}
<div class="cap" style="text-align:center"><b>The DEV Board Rev 1.1,</b> rendered from its PCB.</div>
<h3>The USB-C port</h3>
<p>J6, the USB host port, pulls its CC pins up to <code>5V_HOST</code> through R9 and R10 (56 kΩ), so a device on a USB-C to USB-C cable sees a host and switches on. J7 carries the same port's pins for a socket on a case.</p>
'''
    p3 = f'''
<h2>Check the DEV Board with the meter, with no power on</h2>
{table(["From", "To", "What this checks", "Expect"], [
    ["U1 pin 1 (VCC)", "U1 pin 2 (GND)", "VCC and GND not shorted", "<b>No steady beep.</b> A short chirp is the capacitors charging"],
], ["86pt", "92pt", None, "150pt"])}
{power_on_page(G)}
'''
    return [p1, boards_page(G), *teensy_pages(1), p3]
