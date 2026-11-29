"""What both DEV build guides print: the boards, the jumpers, the programmed parts, the rules for the bus and the
first power-on."""
from guide import *  # noqa: F401,F403

NEEDS = {
    ('DEV Board', '1.0'): 'Nothing as built. Check R1–R4 are 10 kΩ (change 1); change 2 is optional',
    ('DEV Board', '1.1'): 'Nothing by hand',
    ('DEV Output Board', '1.0'): 'Nothing: build it from its parts list',
    ('DEV Output Board', '1.1'): 'Nothing by hand',
    ('DEV LCD Board', '1.0'): 'Nothing: build it from its parts list. Its silkscreen says 6502 LCD BOARD',
    ('DEV LCD Board', '1.1'): 'Nothing by hand',
}


def boards_page(G):
    rev = G['rev']
    other = ('A Rev 1.1 board is in the DEV Rev 1.1 guide.' if rev == '1.0' else
             'A Rev 1.0 board is in the DEV Rev 1.0 guide. The DEV Board Rev 1.0 and Rev 1.1 differ only in the USB-C port\'s CC resistors, so either works with either Output Board.')
    return f'''
{h2(None, "The boards in this build")}
<p>The DEV is two boards: the <b>DEV Board</b>, whose Teensy 4.1 runs the 65C02, its memory and its I/O in firmware, and the <b>DEV Output Board</b>, whose Teensy 4.0 draws the video and plays the sound. The <b>DEV LCD Board</b> is a card for the AC6502 bus, with a 320×240 TFT display, for any machine with a card slot.</p>
{boards_table(G, NEEDS)}
<p style="margin-top:4pt">{other} {LABEL_NOTE}</p>
{h2(None, "Jumpers to set before the first power-on")}
{jumper_table(G['boards'], 'None of these boards has a jumper to set.')}
{h2(None, "The programmed parts")}
{table(["Part", "Program it with", "How"], [
    ["The DEV Board's Teensy 4.1", "The DB Emulator firmware in this repository", "With PlatformIO, in <code>Firmware/DB Emulator/</code>: <code>pio run -e devboard_1 -t upload</code> (<code>devboard_1</code> is for Rev 1.0 and later). An optional PSRAM chip on the Teensy's underside gives the banked RAM and the larger Flash Cart images room"],
    ["The DEV Output Board's Teensy 4.0", "The DOB Display firmware in this repository", "With PlatformIO, in <code>Firmware/DOB Display/</code>: <code>pio run -t upload</code>"],
    ["A microSD card, for the Teensy 4.1", "<code>ROMs/BIOS.bin</code>: BIOS 1.x, from the <code>v1.x</code> branch of 6502-BIOS. The DB Emulator is written for BIOS 1.x and can't run BIOS 2.x yet", "Format it FAT32, and make the folders <code>ROMs</code>, <code>Carts</code>, <code>Programs</code>, <code>Snapshots</code> and <code>WWW</code>. The firmware loads <code>ROMs/BIOS.bin</code> at start-up"],
], ["120pt", "150pt", None])}
{h2(None, "What the DEV Board connects to")}
<p>The DEV Board stands in for a Main Board, so it owns <code>RESB</code>. The Teensy drives <code>RESB</code> onto the bus through U3, a level shifter that only sends, so there is no <code>RESB</code> pull-up and nothing else may pull it low. Connect a DEV only to a passive backplane, never to the COB Backplane Pro, whose reset circuit would pull against U3, and don't fit a card that pulls <code>RESB</code> low, such as the COB RTC Card.</p>
'''


def power_on_page(G):
    return f'''
{h2(None, "Joining the DEV Board to the DEV Output Board")}
<p>Four female-to-female jumper wires, the kind made for 2.54 mm pin headers, join the DEV Board's J2 to the DEV Output Board's J2. The link crosses over: each board's TX goes to the other's RX. The Output Board has no other power, so its 3.3 V comes over the first wire.</p>
{table(["DEV Board J2 (SPI)", "DEV Output Board J2 (SERIAL)", "What it carries"], [
    ["Pin 1, 3V3", "Pin 1, 3V3", "The Output Board's power"],
    ["Pin 5, CS1 (Teensy 4.1 pin 29, TX7)", "Pin 2, RX (Teensy 4.0 pin 0)", "The video and sound packets, at 6 Mbps"],
    ["Pin 3, CS0 (Teensy 4.1 pin 28, RX7)", "Pin 3, TX (Teensy 4.0 pin 1)", "Nothing yet: the DOB Display firmware doesn't send"],
    ["Pin 8, GND", "Pin 4, GND", "Ground"],
], ["150pt", "150pt", None])}
<p style="margin-top:4pt">The DB Emulator uses the DEV Board's CS0 and CS1 pins as this serial link, so an SPI device on J2 can use CS2 only. The Output Board's Teensy can be programmed over USB with the wires connected; its USB then also powers the DEV Board's Teensy, back through the 3V3 wire, but not the DEV Board's 5 V, so the DEV Board needs its own USB to run.</p>
{h2(None, "First power-on")}
{boxes("The microSD card in the Teensy 4.1, with <code>ROMs/BIOS.bin</code> on it.", "The DEV Output Board's J2 joined to the DEV Board's J2 by its four wires, as <i>Joining the DEV Board to the DEV Output Board</i> shows.", "USB from a computer to the Teensy 4.1. It powers the board.")}
{boxes("A serial terminal on the Teensy's USB port, at 115200 baud, shows the emulator's banner and status. <code>R</code> runs or stops the emulator, and <code>S</code> steps one instruction when stopped.", "The DEV Output Board's TFT shows the BIOS's start screen, <code>-- 6502 BIOS v1.8 --</code> and <code>ENTER=BASIC  ESC=MONITOR</code>, as a TMS9918A would draw it, and its audio output plays the start-up beep. After about five seconds, or ENTER on a USB keyboard, BASIC starts.", "The buttons: RUN/STOP, STEP, the clock button that changes the frequency, and RESET.", "With Ethernet connected, the web control page answers at <code>http://6502.local/</code>.")}
<p>The DB Emulator's README, in <code>Firmware/DB Emulator/</code>, has the serial commands, the web interface and the troubleshooting steps.</p>
'''
