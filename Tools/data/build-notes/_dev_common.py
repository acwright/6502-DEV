"""What both DEV build guides print: the board, the programmed parts, the rules for the bus, fitting the Teensy 4.1,
the Backplane and its cards, and the first power-on."""
from guide import *  # noqa: F401,F403
from figs import marked

NEEDS = {
    ('DEV Board', '1.0'): 'Nothing as built. Check R1–R4 are 10 kΩ (change 1); change 2 is optional. <i>Fitting the Teensy 4.1</i> says how to join its USB host, Ethernet and battery',
    ('DEV Board', '1.1'): 'Nothing by hand. <i>Fitting the Teensy 4.1</i> says how to join its USB host, Ethernet and battery',
}


def boards_page(G):
    rev = G['rev']
    other = ('A Rev 1.1 board is in the DEV Rev 1.1 guide.' if rev == '1.0' else
             'A Rev 1.0 board is in the DEV Rev 1.0 guide. The DEV Board Rev 1.0 and Rev 1.1 differ only in the USB-C port\'s CC resistors.')
    return f'''
{h2(None, "The boards in this build")}
<p>A DEV is the <b>DEV Board</b>, whose Teensy 4.1 is the computer's CPU, with a standard passive <b>Backplane</b> from AC6502-COB on its bus connector, J5. On the Backplane go a <b>VGA Card</b> and a <b>Sound Card</b> for the picture and the sound, and any other card you add. The Backplane and the cards are built from the COB's parts lists and build guide. The ROM, the RAM and the other cards the BIOS looks for are inside the Teensy.</p>
{boards_table(G, NEEDS)}
<p style="margin-top:4pt">{other} {LABEL_NOTE}</p>
<p>The DEV Board has no jumper to set. J2, the SPI header, is free for your own use.</p>
{h2(None, "The programmed parts")}
{table(["Part", "Program it with", "How"], [
    ["The DEV Board's Teensy 4.1", "The DB Controller firmware in this repository", "<code>Firmware/DB Controller/DB Controller.hex</code>, version 1.0.0, in PJRC's Teensy Loader app: open it and press the Teensy's button. Or with PlatformIO, in that folder: <code>pio run -e devboard -t upload</code>. Either way the board's clock is set to your computer's time. The firmware finds a PSRAM chip for itself, so it is the same build with or without one"],
    ["A microSD card, for the Teensy 4.1", "<code>ROMs/BIOS.bin</code>: BIOS 1.x, from the <code>v1.x</code> branch of AC6502-BIOS, which the DEV is tested with", "Format it FAT32, and make the folders <code>ROMs</code>, <code>Carts</code>, <code>Programs</code> and <code>Snapshots</code>. The firmware loads <code>ROMs/BIOS.bin</code> at start-up, and makes <code>Storage.bin</code>, the Storage Card's 256 MB, the first time: about half a minute, once"],
    ["The VGA Card's and the Sound Card's own chips", "As the COB's build guide says", "Program them before the cards go on the Backplane"],
], ["120pt", "150pt", None])}
{h2(None, "What the DEV Board connects to")}
<p>The DEV Board stands in for a Main Board, so it owns <code>RESB</code>. The Teensy drives <code>RESB</code> onto the bus through U3, a level shifter that only sends, so there is no <code>RESB</code> pull-up and nothing else may pull it low. Connect a DEV only to a passive backplane, never to the COB Backplane Pro, whose reset circuit would pull against U3.</p>
<p><b>Not compatible with the DEV Board</b> (all COB boards, every revision): the <b>RTC Card</b>, whose clock chip can pull <code>RESB</code> low against U3; the <b>Clock Card</b>, which drives <code>PHI2</code> and pulls <code>RESB</code> low; the <b>Clock Helper</b>, which halts a real CPU through <code>RDY</code> (use the DEV Board's Run/Stop and Step buttons); the <b>Blinkenlights Card</b>, because the program's traffic stays inside the Teensy; and the <b>Mega Helper</b>, whose Arduino Mega is wired to drive the bus, which the DEV Board can't let go of. <code>BE</code> is unsupported.</p>
<p>The RAM Card, the Storage Card, the Serial Card and the GPIO Card are inside the Teensy, in their windows. A real one of these on the bus needs the firmware's own switched off first, from the menu's <i>Configure I/O</i>: two cards can't answer in one window.</p>
'''


USB_, ETH_, BAT_ = '#c8102e', '#1f5fbf', '#17803d'


def teensy_pages(n):
    """Fitting the Teensy 4.1, two pages with three figures. n is the first figure's number. U4's pads off its edge rows: 55-59 the USB
    host, 60-65 Ethernet, 50-54 the row with VBAT."""
    def group(named, color, **k):
        return [{'pad': f'U4:{p}', 'label': l, 'color': color, 'grow': .1, 'at': a, **k} for p, l, a in named]
    usb = group([(55, '5V', 'left'), (56, 'D−', 'left'), (57, 'D+', 'left'), (58, 'GND', 'left'), (59, 'GND', 'left')], USB_)
    eth = group([(60, 'RX+', 'below'), (61, 'LED', 'below'), (62, 'TX−', 'below'), (63, 'TX+', 'above'), (64, 'GND', 'above'), (65, 'RX−', 'above')], ETH_)
    bat = group([(50, 'VBAT', 'above'), (51, '3V3', 'above'), (52, 'GND', 'above'), (53, '', 'above'), (54, '', 'above')], BAT_)
    far = [{'ref': 'J7', 'color': USB_, 'at': 'right'}, {'ref': 'J9', 'color': ETH_, 'at': 'right'}, {'ref': 'J1', 'color': BAT_, 'at': 'above'}]
    far += [{**x, 'label': ''} for x in usb + eth + bat]
    a = f"""
{h2(None, "Fitting the Teensy 4.1")}
<p>Buy the Teensy 4.1 <b>with the Ethernet chip</b>, not the NE version, which has none. It plugs into two 1×24 sockets on the DEV Board, on two 1×24 pin headers soldered under it. Its USB connector faces the board's edge, beside J8, the Ethernet jack.</p>
<p>The edge pins don't carry everything. The USB host, Ethernet and the clock battery are on three groups of pads inside them (Figures {n} and {n + 1}), and <b>the USB jack (J6), the Ethernet jack (J8) and the battery holder (BT1) do nothing until those pads are joined to the DEV Board.</b> There are two ways:</p>
{table(["", "Option 1: under the Teensy (tested)", "Option 2: jumper wires"], [
    ["How", "Pins and sockets under the Teensy meet the DEV Board's pads below them", "Headers on top of the Teensy, with wires to J7, J9 and J1 on the DEV Board"],
    ["Choose it for", "<b>Any board with its top on, or in a case.</b> Nothing stands above the Teensy and there are no loose wires", "A Teensy whose headers are already soldered on top, or a board on the bench"],
    ["Height", "The Teensy's board is about 13 mm above the DEV Board, and its USB and microSD sockets stand on that", "Allow about 30 mm above the DEV Board, for the plugs on the Teensy"],
    ["J1, J7 and J9", "Not needed. Leave them off, or use them for a battery or sockets on a case", "Fit all three"],
], ["70pt", None, None])}
<p style="margin-top:4pt">You can mix the two, one group each way. Connect only one device to the USB host and one Ethernet cable: J6 and J7 are the same port, and so are J8 and J9. Fit only one battery: BT1 and J1 are joined.</p>
<div class="two"><div>{fig(marked('dev', usb + eth, margin=2, min_w=22, size=.8, max_h='2.1in'), f"<b>Figure {n}.</b> The USB host (red) and Ethernet (blue) pads, seen from above, the Teensy's USB connector at the bottom.")}{fig(marked('dev', bat, margin=2, min_w=22, size=.9, max_h='1in'), f"<b>Figure {n + 1}.</b> The row with VBAT, at the other end, beside the microSD socket. The other two are PROGRAM and ON/OFF.")}</div>{fig(marked('dev', far, margin=5, size=3, max_h='3.1in'), f"<b>Figure {n + 2}.</b> The same pads, and the header each group goes to in option 2. The silkscreen names the pins of J7 and J9, and J1's + and −.")}</div>
{h2(None, "The PSRAM chip")}
<p>An 8 MB PSRAM chip (AP Memory APS6404L-3SQR-SN, or PJRC's) goes on the Teensy's underside, under the microSD socket: on the <b>smaller</b> of the two sets of pads, pin 1 at the printed dot. It clears the DEV Board and option 1's headers: <b>the tested Rev 1.0 has both.</b> A Teensy sold with memory fitted works as it comes: see <code>BOM.md</code>.</p>
{table(["", "With the chip", "Without it"], [
    ["RAM Card (IO 1 and IO 2)", "512 KB", "32 KB"],
    ["Cartridge images", "Every size, to 1 MB", "32 KB, 128 KB and 256 KB. The firmware won't load 512 KB or 1 MB"],
    ["The firmware", "As it comes", "As it comes: it finds out at start-up"],
], ["135pt", "100pt", None])}
"""
    b = f"""
{h2(None, "Option 1: pins and sockets under the Teensy")}
<p><b>Tested:</b> the tested DEV Board Rev 1.0 is built this way. Rev 1.1 has the same pads in the same places.</p>
{table(["Parts", "On the Teensy's underside", "On the DEV Board (U4)"], [
    ["Edge rows", "Two 1×24 pin headers, 2.54 mm", "Two 1×24 sockets, 2.54 mm, 8.5 mm tall"],
    ["USB host", "One 1×5 pin header, 2.54 mm", "One 1×5 socket, 2.54 mm, 8.5 mm tall"],
    ["The row with VBAT", "One 1×5 pin header, 2.54 mm", "One 1×5 socket, 2.54 mm, 8.5 mm tall"],
    ["Ethernet: PJRC's <i>Pins &amp; Socket for Teensy 4.1 Ethernet</i>, a pair, 2 mm", "The 2×3 <b>socket</b>", "The 2×3 <b>pins</b>, long ends up"],
], ["150pt", None, None])}
<p style="margin-top:4pt"><code>BOM.md</code> lists them all. They put the two boards <b>about 11 mm apart</b>. An ordinary 2×3 header, such as J9's, is too short for that: PJRC's pins are longer. The Ethernet pair goes the other way up from the rest, and its socket fits tightly beside the edge header.</p>
{boxes("Solder the PSRAM chip first, if you're fitting one, while nothing is in the way.",
       "Put every part in place without solder, and plug the Teensy in. It sits flat and level, its USB connector at the board's edge.",
       "With the boards still together, solder the DEV Board's parts from its back and the Teensy's from its top. Hold each part flat against its own board while you solder its first pin.")}
{h2(None, "Option 2: jumper wires")}
<p>This wiring comes from the schematic, and has no test on record. Fit the 1×24 headers and sockets as in option 1. On <b>top</b> of the Teensy, solder a 1×5 pin header (2.54 mm) to the USB host pads, a 2×3 pin header (2 mm, the same part as J9) to the Ethernet pads, and one pin to VBAT. Solder them before the 1×24 headers. Then wire, with the power off:</p>
{table(["Teensy 4.1 pad", "DEV Board", "Wires"], [
    ["USB host: 5V, D−, D+, GND, GND, with 5V nearest the Teensy's USB connector", "J7: pin 1 5V, pin 2 D−, pin 3 D+, pin 4 GND, pin 5 GND", "Five female-to-female, 2.54 mm, in the same order"],
    ["Ethernet: RX+, RX−, LED, GND, TX−, TX+, as Figure %d shows" % n, "J9: pin 1 RX+, pin 2 RX−, pin 3 LED, pin 4 GND, pin 5 TX−, pin 6 TX+", "Six female-to-female, 2 mm, or the 6-way ribbon cable from PJRC's Ethernet kit, turned so that RX+ meets RX+"],
    ["VBAT", "J1 pin 1, +", "One female-to-female, 2.54 mm. Ground is already shared"],
], ["160pt", None, "150pt"])}
<p style="margin-top:4pt">Keep the wires short, and each pair together: D− with D+, RX− with RX+, TX− with TX+. <b>A 5V wire on the wrong pin can destroy the Teensy,</b> so check the USB host wires twice.</p>
{h2(None, "Check the Teensy's connections, with no power on and no battery")}
{boxes("Each of these beeps from the Teensy's pad to the DEV Board: 5V to J7 pin 1, D− to J7 pin 2, D+ to J7 pin 3, VBAT to J1 pin 1, and each Ethernet pad to the J9 pin of the same name.",
       "J7 pin 1 (5V) to J7 pin 4 (GND): no steady beep. D− to D+: no beep. VBAT to GND: no steady beep.")}
"""
    return [a, b]


def power_on_page(G):
    return f'''
{h2(None, "The Backplane and its cards")}
<p>A 40-way ribbon cable joins the DEV Board's J5 to the Backplane's bus connector, pin 1 to pin 1. Fit the VGA Card in the window for IO 8 (<code>$9C00</code>) and the Sound Card in the window for IO 7 (<code>$9800</code>), as the COB's build guide sets them, and fit every card with the power off. A card can also go in the DEV Board's own card slot, J4.</p>
<p><b>Or the VCS Output Board:</b> its video and sound chips on one board, on J5's ribbon in the Backplane's place, set to IO 8 and IO 7 as on a VCS. A DEV has been tested that way.</p>
{h2(None, "First power-on")}
{boxes("The microSD card in the Teensy 4.1, with <code>ROMs/BIOS.bin</code> on it.", "The Backplane on J5's ribbon, with the VGA Card and the Sound Card on it, a VGA monitor on the VGA Card and an amplified speaker on the Sound Card's audio output.", "USB from a computer to the Teensy 4.1. It powers the board.")}
{boxes("The VGA Card shows the BIOS's start screen, <code>-- 6502 BIOS v1.8 --</code> and <code>ENTER=BASIC  ESC=MONITOR</code>, and the Sound Card plays the start-up beep. After about five seconds, or ENTER on a USB keyboard, BASIC starts.", "The Teensy shows the computer three USB serial ports. A terminal on the first shows the firmware's menu: <code>R</code> runs or stops the computer, and the menu's Info says the PSRAM chip's size, or None.", "The buttons: RUN/STOP, STEP, CLOCK, which makes the clock one speed slower (round from 1 Hz to 1 MHz), and RESET.", "With Ethernet connected, the control page answers at <code>http://6502.local/</code>.")}
<p>The DB Controller's README, in <code>Firmware/DB Controller/</code>, has the menu, the commands, the control page and what each USB port is for.</p>
'''
