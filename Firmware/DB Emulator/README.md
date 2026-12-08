# DB Emulator

A 65C02 CPU emulator firmware for the Teensy 4.1 microcontroller. This project provides a complete hardware-accelerated 65C02 emulation platform with support for RAM, ROM, cartridge loading, I/O devices, and network control.

## Overview

DB Emulator transforms a Teensy 4.1 into a powerful 65C02 computer system emulator. It emulates the complete 65C02 CPU instruction set, memory management, and provides hardware interfaces for keyboards, joysticks, and network connectivity. The emulator can be controlled via serial terminal or through the embedded [web interface](html/README.md). Audio (SID) and video (TMS9918A) register writes are streamed simultaneously to two destinations: over USB (`SerialUSB2`) to the browser, and over the hardware UART (`Serial7` at 6 Mbps) to the DOB Display board for rendering on the ILI9341 TFT and PWM audio output.

### Features

- **Complete 65C02 CPU Emulation**: Accurate cycle-by-cycle emulation using [vrEmu6502](https://github.com/visrealm/vrEmu6502)
- **Memory Management**: 
  - Base RAM: up to 32KB (configurable)
  - Banked RAM: 512KB with a PSRAM chip on the Teensy, or 32KB without one (see [Build Flags](#build-flags))
  - ROM support (full 32KB `BIOS.bin` image; 24KB visible at `$A000-$FFFF` once I/O overlays `$8000-$9FFF`)
  - Cartridge loading — 16 KB flat, or 128 KB to 1 MB banked (Flash Cart), the larger sizes in PSRAM
- **I/O Support**:
  - USB Keyboard input
  - USB Joystick support (Xbox 360/One controllers)
  - RAM Card (I/O 1 and I/O 2, banked RAM)
  - RTC Card (I/O 3, DS1511Y real-time clock)
  - Storage Card (I/O 4, emulated 256MB CompactFlash backed by `Storage.bin` on SD). It answers as a real card does: ready reads `$50`, IDENTIFY is laid out as a card sends it (built in memory; an `Identity.bin` left by an older firmware is no longer read), a count of 0 moves 256 sectors, and a command written during a transfer ends it. The tests in [`test/storage/`](test/storage/README.md) check it on a desktop
  - Serial Card (I/O 5, Rockwell R6551 ACIA, bound to `SerialUSB1` — the BIOS serial console). It models the standard Serial Card with its `CTS EN` jumper at ground, as every board is built: CTS, DCD and DSR are all tied low, so CTS never stops the transmitter, DCD never stops the receiver, and DSR and DCD both read 0 (active low). There is no card picker and no jumper setting, and none of the Serial Card Pro's lines. Clearing DTR (command bit 0) still turns the receiver, the transmitter and the interrupts off, as it does inside the real chip even though the card leaves the DTR pin unconnected. One thing the real chip does is deliberately left out: a TIC of `00` (command bits 3-2) raises RTS here but does not also stop the transmitter, because this firmware embeds no ROM and cannot check that the image on the SD card is one that survives it — see the comment on `SerialCard::transmitterEnabled`
  - GPIO Card (I/O 6, 65C22 VIA with keyboard/joystick attachments)
  - Sound Card (I/O 7, SID — MOS 6581 emulation, streamed to web interface and DOB Display)
  - Video Card (I/O 8, TMS9918A emulation, streamed to web interface and DOB Display)
- **Storage**:
  - SD card support for loading ROMs, cartridges, and programs
  - Memory snapshot functionality
- **Network Features**:
  - Ethernet connectivity via [QNEthernet](https://github.com/ssilverman/QNEthernet)
  - mDNS discovery (hostname: `6502.local`)
  - Embedded web server with REST API
  - Embedded web control interface (served from SD card)
- **Audio/Video Streaming**: every AV packet is sent to both destinations at once
  - Over USB (`SerialUSB2`) to the browser — SID register writes for Web Audio API synthesis, TMS9918A register writes for canvas rendering, via the Web Serial API (Chrome or Edge required)
  - Over the hardware UART (`Serial7` at 6 Mbps) to the DOB Display board, which renders the same register writes on an ILI9341 TFT with PWM audio output
- **Browser Keyboard Input**: Forwards keyboard events from the web interface to the emulator via REST API
- **Control Options**:
  - Serial terminal interface (115200 baud)
  - Physical buttons (Run/Stop, Step, Reset, Frequency)
  - Web API control
- **Variable Clock Speed**: Adjustable CPU frequency from very slow to maximum speed
- **Real-Time Clock**: TimeLib integration for timestamped operations

### Flash carts

A cartridge image in `Carts/` is one of five sizes, and **the size decides how it is
mapped** — never the name. 32,768 bytes is the ROM cart this emulator has always taken,
mapped flat. 131,072, 262,144, 524,288 and 1,048,576 bytes are a Flash Cart, mapped by the
bank register. Any other length is refused. A name whose target suffix disagrees with the
byte count — `Game-512K.crt` that is 262,144 bytes long — loads as what it actually is and
says so; the name is a label, the bytes decide.

A banked cart is one or two SST39SF0x0 flash chips behind a bank register:

- `$C000–$DFFF` is an 8 KB **window** onto whichever bank the register selects.
- `$E000–$FFFF` is the **fixed region**, always the primary chip's last 8 KB, whatever the
  register holds. The reset and interrupt vectors live there, so they can never be banked
  out from under the CPU.
- A write anywhere in `$E000–$FFFF` latches the register; it reaches no flash. A reset
  clears it, because the register's `/MR` is on `RESB`.
- A write to `$C000–$DFFF` is a flash write, which does something only as part of a JEDEC
  command sequence — so a cartridge can program and erase itself, exactly as it does on the
  board.

The two windows the CPU can see are held in internal RAM and the image itself is in PSRAM
for the two largest sizes, which is what keeps a cart read at two branches and an array
index. A bank change costs one 8 KB copy and happens far less often than a fetch.

**The `.crt` is opened read-only and no path in this firmware opens one for writing.** What
a cartridge writes to itself is collected as 4 KB sectors and written to `Carts/<name>.sav`
beside it — on unload, on loading a different cart, and from `Sa(V)e Cart Data`. On load a
matching sidecar is laid back over the image. Its header carries the `.crt`'s size and
CRC-32, so a save can never land on a different build of the cartridge: rebuild the cart and
it is reported as belonging to a different build, ignored, and left on the card untouched.

That is what makes a save safe. `6502-flash program` — the tool that burns a real chip —
reads the `.crt` and nothing else, and has no flag to include a save.

**One knowing difference from hardware: program and erase complete instantly here.** The
emulated CPU is free-running, so there is no cycle count to hang a busy window on. Both
standard polling loops still terminate, so ordinary save code works — but a routine that
programs the chip while *running from it* works here and hangs on real hardware, where a
busy chip answers every read with status bits, vectors included. 6502-EMULATOR models the
busy window and is where that bug is meant to be caught.

The naming scheme, the mapper, the command set and the `.sav` container are specified in
6502-VCS `PLAN.md` §§1–4, which three emulators and one programmer all implement. The tests
in [`test/cart/`](test/cart/README.md) check this one against that rollout's shared
fixtures, on a desktop.

### Keyboard and joysticks: the older model

The keyboard here works the way 6502-EMULATOR's did before the machine's keyboard
firmware learned to share its ports with the joysticks. It is not wrong for the BIOS or
BASIC, which both work, but it is kinder than the machine, so a program can work here and
not on the machine:

- **One key, held until it is read.** There is no queue: a key typed before the last was
  read replaces it, and a key stays on the port until the 6502 reads it. On the machine
  sixteen keys wait their turn, one goes out at a time, and each stays on the port for
  20 ms, so a program that polls the VIA too slowly misses keys there.
- **A held stick never holds a key back.** On the machine the sticks share the keyboard's
  lines, and a key whose code a held stick would change waits until the stick is released.
- **A key held on the web page repeats.** The browser's auto-repeat comes through as
  more presses, and each one is typed. The machine's keyboard has no repeat: a held key
  types once. A USB keyboard plugged into the Teensy types once too, as the machine does.
- **The port is let go at once.** `KBDisable` gets the port straight away here; on the
  machine it can take up to 100 µs, which `KBDisable`'s own wait covers.
- **A key survives a joystick read.** Here an unread key is still there after `KBDisable`
  and `KBEnable`; on the machine reading a stick ends the key on the port.
- **The matrix is scanned one way only.** Writing Port B selects columns and Port A reads
  the rows, whatever the direction registers say. The machine's matrix is plain wiring,
  and the way the DOCS scan it, a row driven low on Port A and the columns read on Port B,
  reads nothing here.

6502-EMULATOR models all of these as the machine behaves, and is where a program that
depends on them is meant to be caught.

## Prerequisites

### Hardware Requirements

- **Teensy 4.1** microcontroller
- **Ethernet module** (built-in on Teensy 4.1)
- **MicroSD card** (optional, for loading ROMs/programs)
- **Development board** compatible with one of the supported configurations
- **USB cable** for programming and serial communication
- **Optional**:
  - USB keyboard
  - USB joystick (Xbox 360/One)
  - PSRAM chip, 8 MB, on the Teensy's underside (for the RAM Card's full 512KB, and 512 KB and 1 MB cartridge images). Without one, take out `MEM_EXTMEM`: see [Build Flags](#build-flags). The chip belongs on the smaller of the two sets of pads; the firmware finds it on the larger pads too, which the Teensy's own start-up code does not. A Teensy sold with memory already fitted works as it comes: the firmware finds one or two chips, 8 or 16 MB each (AP Memory's APS6404L and its equivalents, or ISSI's IS66WVS16M8FBLL), on either set of pads, and leaves a flash chip on the larger pads unused. Only a single 8 MB chip has been tried. Info (`F`) shows what it found: `PSRAM: 8 MB`, the total for more than one chip, with where they are when it isn't the smaller pads alone, or `None`

### Software Requirements

- **PlatformIO Core** or **PlatformIO IDE** (VS Code extension)
- **Python 3.x** (usually installed with PlatformIO)
- **Git** (for cloning dependencies)
- **Chromium-based browser** (Chrome or Edge) required for audio/video streaming via Web Serial API
- **Serial terminal software** (optional):
  - CoolTerm (recommended)
  - Arduino Serial Monitor
  - PlatformIO Serial Monitor
  - screen/minicom (Linux/macOS)

### Development Tools (Optional)

- **Visual Studio Code** with PlatformIO extension
- **Teensy Loader Application** (for manual flashing)

## Installation

### 1. Install PlatformIO

#### Option A: PlatformIO IDE (Recommended)

1. **Install Visual Studio Code** from [code.visualstudio.com](https://code.visualstudio.com/)

2. **Install PlatformIO IDE extension**:
   - Open VS Code
   - Go to Extensions (Ctrl+Shift+X / Cmd+Shift+X)
   - Search for "PlatformIO IDE"
   - Click Install

#### Option B: PlatformIO Core (Command Line)

```bash
# macOS/Linux
python3 -c "$(curl -fsSL https://raw.githubusercontent.com/platformio/platformio/master/scripts/get-platformio.py)"

# Or using pip
pip install -U platformio
```

### 2. Clone or Navigate to Project

```bash
cd /path/to/6502/Firmware/DB\ Emulator
```

### 3. Install Dependencies

PlatformIO will automatically install the required libraries on first build:

- **[QNEthernet](https://github.com/ssilverman/QNEthernet)** (v0.27.0+): Ethernet library for Teensy 4.1
- **[ArduinoJson](https://github.com/bblanchon/ArduinoJson)** (v7.0.4+): JSON parsing and generation
- **[AsyncWebServer_Teensy41](https://github.com/khoih-prog/AsyncWebServer_Teensy41)** (v1.7.0+): Asynchronous web server

Additional dependencies included in the project:
- **[vrEmu6502](https://github.com/visrealm/vrEmu6502)**: 6502 CPU emulator core (included in `lib/6502/vrEmu6502/`)
- **TimeLib**: Real-time clock support
- **Bounce2**: Button debouncing library
- **SD**: SD card file system
- **EEPROM**: Non-volatile storage
- **USBHost_t36**: USB host support for Teensy

## Configuration

### Build Flags

You can enable/disable features by uncommenting build flags in `platformio.ini`:

```ini
build_flags = 
    -D USB_TRIPLE_SERIAL    ; Enable triple serial ports (SerialUSB1 + SerialUSB2 for AV streaming)
    ; -D MOUSE_DEBUG        ; Enable mouse debugging output
    ; -D JOYSTICK_DEBUG     ; Enable joystick debugging output
    ; -D KEYBOARD_DEBUG     ; Enable keyboard debugging output
    -D MEM_EXTMEM           ; Use external PSRAM
```

`MEM_EXTMEM` is on as the repository comes, and it puts the RAM Card's 512KB in the PSRAM chip. **On a Teensy with no PSRAM chip, remove it** from your board's section of `platformio.ini` before you build: the RAM Card is then 32KB in the Teensy's own RAM. Cartridge images don't depend on the flag: 32 KB, 128 KB and 256 KB images load without the chip, and the firmware refuses 512 KB and 1 MB images unless it finds one.

### SD Card Setup (Optional)

1. **Format SD card** as FAT32
2. **Create directories** on the SD card:
   ```
   /ROMs/       - BIOS and operating system ROMs
   /Carts/      - Cartridge images (.crt), and the .sav files they write beside them
   /Programs/   - User programs
   /Snapshots/  - Memory snapshots
   /WWW/        - Embedded web application (See README in /html folder)
   ```
3. **Place ROM or PRG files** (.bin or .prg format) in appropriate directories

**Auto-boot Configuration**:
- Place `BIOS.bin` in the `ROMs` directory for automatic loading

## Building and Uploading

### Using PlatformIO IDE (VS Code)

1. **Open the project** in VS Code (File → Open Folder)

2. **Build the project**:
   - Click the ✓ (Build) button in the status bar
   - Or: Terminal → Run Build Task
   - Or: Press `Ctrl+Alt+B` / `Cmd+Alt+B`

3. **Upload to Teensy**:
   - Connect Teensy 4.1 via USB
   - Click the → (Upload) button in the status bar
   - Or: Use the upload task from the command palette
   - The Teensy will automatically enter bootloader mode

### Using PlatformIO Core (Command Line)

```bash
# Build for DevBoard 1 (Rev 1.0 and newer)
platformio run -e devboard_1

# Build for DevBoard 0 (Rev 0.0 legacy board)
platformio run -e devboard_0

# Upload to Teensy
platformio run -e devboard_1 --target upload

# Build and upload
platformio run -e devboard_1 -t upload

# Open serial monitor
platformio device monitor -b 115200

# Build, upload, and monitor
platformio run -e devboard_1 -t upload && platformio device monitor -b 115200
```

### Manual Upload with Teensy Loader

1. Build the firmware using PlatformIO
2. Locate the compiled `.hex` file in `.pio/build/devboard_X/firmware.hex`
3. Open Teensy Loader application
4. Load the `.hex` file
5. Press the button on the Teensy to enter bootloader mode
6. Click "Program" in Teensy Loader

## Usage

### Serial Terminal Control

Connect to the Teensy via serial terminal at **115200 baud**:

```bash
# Using PlatformIO
platformio device monitor -b 115200

# Using screen (macOS/Linux)
screen /dev/ttyACM0 115200

# Using CoolTerm
# Set port to Teensy, baud rate to 115200
```

### Serial Commands

Once connected, you'll see the emulator banner and status. Available commands:

#### Execution Control
- **`R`** - Run/Stop: Toggle emulator execution
- **`S`** - Step: Execute one CPU instruction (when stopped)
- **`K`** - Tick: Execute one clock cycle (when stopped)
- **`T`** - Reset: Hardware reset of the emulator

#### Cartridge
- **`U`** - Unload Cart: Empty the slot, writing the cartridge's save data out first
- **`V`** - Save Cart Data: Write `Carts/<name>.sav` without ejecting

#### File Management
- **`M`** - List ROMs: Show available ROM files from SD card
- **`C`** - List Carts: Show available cartridge files
- **`A`** - List Programs: Show available user programs
- **`0-7`** - Load File: Load the selected file (after listing)
- **`[`** - Previous Page: Navigate file lists
- **`]`** - Next Page: Navigate file lists

#### Configuration
- **`+`** - Increase Frequency: Speed up CPU clock
- **`-`** - Decrease Frequency: Slow down CPU clock

#### Information & Debugging
- **`F`** - Info: Display system information and status
- **`G`** - Log: Show current CPU state
- **`P`** - Snapshot: Save current RAM state to SD card

### Web Control Interface

1. **Ensure Teensy is connected** to your network via Ethernet

2. **Note the IP address** from the serial output on boot

3. **Access via mDNS** (if supported):
   ```
   http://6502.local/
   ```

4. **Or access via direct IP**:
   ```
   http://192.168.1.XXX/
   ```

5. **Use the web interface** to control the emulator (see [Web Interface documentation](html/README.md))

#### Audio/Video Streaming

Every SID and TMS9918A register write is emitted as a 4-byte AV packet, and `avSend()` in `lib/6502/IO/AVStream.h` writes each packet to **both** outputs on every call. The two paths are simultaneous, not alternatives — neither has to be connected for the other to work.

**Browser rendering (USB, `SerialUSB2`)**

- The Teensy must be USB-connected to the same machine running the browser
- Click **Connect AV** in the VIDEO panel to open the USB serial link
- Requires **Chrome or Edge** (Web Serial API); requires HTTPS or localhost
- Audio and video are rendered entirely in the browser; the Teensy streams register writes only
- Click **Mute** to toggle audio output

**Hardware rendering (`HWSERIAL` / `Serial7` at 6 Mbps)**

The same packets go out the hardware UART to the DEV Output Board, whose [DOB Display](../DOB%20Display/README.md) firmware opens `Serial1` at the same 6000000 baud and parses the identical 4-byte format. It renders the TMS9918A output on the 2.4" ILI9341 TFT and the SID output as PWM audio. Any other device speaking the same protocol can be attached instead.

### Physical Controls

If your development board has physical buttons:

- **INT/CLK Button**: Change clock frequency
- **STEP Button**: Execute one instruction
- **RUN/STOP Button**: Toggle execution
- **RESET Button**: Hardware reset (DevBoard 1 only)

## API Endpoints

The embedded web server provides RESTful API endpoints:

### GET /info
Returns system information and CPU state in JSON format:
```json
{
  "address": 65535,
  "cartEnabled": true,
  "cartFile": "Game-512K.crt",
  "cartSize": 524288,
  "cartTarget": "512K",
  "cartBanked": true,
  "cartBank": 14,
  "cartDirty": true,
  "cpuAccumulator": 0,
  "cpuOpcodeCycle": 0,
  "cpuPC": 65520,
  "cpuStackPointer": 255,
  "cpuStatus": 32,
  "cpuX": 0,
  "cpuY": 0,
  "data": 234,
  "freqLabel": "1 MHz",
  "freqPeriod": 1,
  "ipAddress": "192.168.1.100",
  "isRunning": false,
  "lastSnapshot": 1234567890,
  "programFile": "",
  "romFile": "BIOS.bin",
  "rtc": 1737590400,
  "rw": 1,
  "soundEnabled": true,
  "version": "1.0",
  "videoEnabled": true,
  "avStreamConnected": false
}
```

### GET /memory?target={ram|rom}&page={n}
Returns a memory dump, one 256-byte page per request:
- `target`: `ram` or `rom` (required; returns 400 if missing or any other value)
- `page`: Page number, `0`-`127` for both targets (required; returns 400 if missing or out of range)
  - RAM page `n` covers `$0000 + (n * $100)`, so page 0 is `$0000` and page 127 is `$7F00`
  - ROM page `n` is an offset from `ROM_START`, covering `$8000 + (n * $100)` — the visible ROM window at `$A000` begins at page 32
- Optional: `formatted=true` returns `text/plain` as space-separated hex bytes; omitted, the response is raw `application/octet-stream`

### GET /storage?target={rom|cart|program}&page={n}
Lists files in storage:
- `target`: `rom`, `cart`, or `program`
- `page`: Page number for pagination
- Returns JSON array of filenames

### GET /load?target={rom|cart|program}&filename={name}
Loads a file from SD card:
- `target`: Memory region to load into
- `filename`: Name of file to load

### GET /control?command={cmd}
Executes control command:
- `command`: Single letter command (same as serial commands)
- Examples: `r` (run/stop), `s` (step), `t` (reset), `+` (inc freq)

### GET /keyboard?action={down|up}&keycode={XX}
Forwards browser keyboard events to the emulator:
- `action`: `down` or `up` (required; returns 400 if missing or invalid)
- `keycode`: 1–2 character hex string representing a USB HID keycode (e.g. `04` for 'a') (required; returns 400 if missing)
- Returns 200 on success

**Note:** Audio/video data does not flow over REST. It streams over USB (`SerialUSB2`, Web Serial API) and over the hardware UART (`Serial7`) to the DOB Display, simultaneously. See the Audio/Video Streaming section above.

## Troubleshooting

### Build Errors

**Problem**: Library dependencies not found

**Solutions**:
- Run `platformio lib install` to fetch dependencies
- Delete `.pio` folder and rebuild
- Check internet connection for library downloads

**Problem**: The RAM Card loses what is written to it, or 512 KB and 1 MB cartridge images are refused

**Solutions**:
- Press `F` for Info and read the `PSRAM` line. `None` means no chip was found: check its soldering and that pin 1 is at the printed dot
- With no PSRAM chip, remove `MEM_EXTMEM` from your board's section of `platformio.ini` and rebuild, so the RAM Card uses the Teensy's own RAM

### Upload Issues

**Problem**: Teensy not detected

**Solutions**:
- Install Teensy Udev rules (Linux) or drivers (Windows)
- Press the physical button on Teensy to enter bootloader mode
- Try a different USB cable or port
- Check `platformio device list` to see connected devices

**Problem**: Upload fails or times out

**Solutions**:
- Manually press Teensy button during upload
- Use Teensy Loader application instead
- Update Teensy udev rules/drivers

### Runtime Issues

**Problem**: Emulator doesn't start or crashes

**Solutions**:
- Check serial output for error messages
- Verify SD card is properly formatted (FAT32)
- Ensure ROM files are valid 65C02 binaries
- Reset via serial command `T` or power cycle

**Problem**: Network features not working

**Solutions**:
- Verify Ethernet cable is connected
- Check DHCP is available on your network
- Look for IP address in serial output
- Try accessing via direct IP instead of mDNS
- Ensure firewall allows port 80

**Problem**: USB devices not recognized

**Solutions**:
- Check device compatibility (Xbox controllers work best)
- Try different USB ports on the hub
- Verify USB host power supply is adequate
- Enable debug flags to see USB enumeration

**Problem**: SD card files not loading

**Solutions**:
- Verify SD card is formatted as FAT32
- Check file permissions and naming
- Ensure directories exist: `/ROMs/`, `/Carts/`, `/Programs/`
- Files should have `.bin` extension
- Try reinserting SD card

### AV Streaming Issues

**Problem**: Connect AV button not visible

**Solutions**:
- Must use Chrome or Edge (Web Serial API is not supported in Firefox or Safari)
- The Web Serial API requires a **secure context**. When accessing via `http://6502.local` (plain HTTP), Chrome hides the API even though your browser supports it. Choose one of the following workarounds:

  **Option 1 — Chrome flag (easiest, for local development)**
  1. In Chrome, navigate to `chrome://flags/#unsafely-treat-insecure-origin-as-secure`
  2. Add `http://6602.local` to the list and set it to **Enabled**
  3. Relaunch Chrome

  **Option 2 — Serve over HTTPS**
  Configure the Teensy's web server with a self-signed TLS certificate. The browser will show a certificate warning; accept it once and the API will become available.

  **Option 3 — Local proxy via localhost**
  Run a local reverse proxy (e.g. `nginx` or `caddy`) that forwards `http://localhost` to `http://6602.local`. Because `localhost` is always treated as a secure context, the Web Serial API will be available.

**Problem**: No video or audio after connecting

**Solutions**:
- Verify USB cable supports data (not charge-only)
- Check `SerialUSB2` is initialized (`USB_TRIPLE_SERIAL` build flag must be set)
- Try disconnecting and reconnecting

**Problem**: Audio glitches or dropouts

**Solutions**:
- Lower the CPU frequency
- Ensure the browser tab is not throttled or backgrounded
- Close other audio-intensive applications

## Development

### Project Structure

```
DB Emulator/
├── lib/
│   └── 6502/                 # Custom 6502 emulation library
│       ├── 6502.h            # Main library header
│       ├── constants.h       # System constants
│       ├── macros.h          # Utility macros
│       ├── pins.h            # Pin definitions
│       ├── CPU/              # CPU emulator wrapper
│       │   └── [vrEmu6502](https://github.com/visrealm/vrEmu6502)/        # Core 6502 emulator
│       ├── RAM/              # RAM emulation
│       ├── ROM/              # ROM emulation
│       ├── Cart/             # Cartridge support
│       └── IO/               # I/O device emulation
│           ├── AVStream.h    # AV streaming protocol (SerialUSB2 + HWSERIAL)
│           ├── SoundCard.*   # SID (MOS 6581) emulation
│           └── VideoCard.*   # TMS9918A emulation
├── src/
│   └── main.cpp              # Main firmware code
├── include/                  # Additional headers
├── test/                     # Host tests: cart/ (the mapper), storage/ (the CompactFlash card)
├── html/                     # Web interface source
└── platformio.ini            # PlatformIO configuration
```

### Adding Features

1. **New I/O Device**: Extend the `IO` class in `lib/6502/IO/`
2. **Memory Extensions**: Modify memory maps in `constants.h`
3. **New Commands**: Add cases to `onCommand()` in `main.cpp`
4. **Web API**: Add routes in `initServer()` function

### Memory Map

```
$0000 - $00FF : Zero Page
$0100 - $01FF : Stack
$0200 - $02FF : Input Buffer
$0300 - $03FF : Kernal Variables
$0400 - $07FF : User Variables
$0800 - $7FFF : Program RAM (30KB)
$8000 - $83FF : I/O Slot 1 (1KB) - RAM Card
$8400 - $87FF : I/O Slot 2 (1KB) - RAM Card
$8800 - $8BFF : I/O Slot 3 (1KB) - RTC Card
$8C00 - $8FFF : I/O Slot 4 (1KB) - Storage Card
$9000 - $93FF : I/O Slot 5 (1KB) - Serial Card
$9400 - $97FF : I/O Slot 6 (1KB) - GPIO Card
$9800 - $9BFF : I/O Slot 7 (1KB) - Sound Card (SID)
$9C00 - $9FFF : I/O Slot 8 (1KB) - Video Card (TMS9918A)
$A000 - $BFFF : ROM (8KB)
$C000 - $FFFF : ROM/Cartridge (16KB)
```

**Note**: The cartridge space ($C000-$FFFF) can be used for either ROM or cartridge data depending on configuration.

### Debug Output

Enable debug flags in `platformio.ini` for verbose logging:

```ini
-D KEYBOARD_DEBUG    ; Log all keyboard events
-D JOYSTICK_DEBUG    ; Log joystick button presses
```

## Performance

- **Maximum Emulation Speed**: 1 MHz (Teensy 4.1 @ 600 MHz)
- **Accurate Timing**: Down to microsecond precision
- **Memory**: 32KB base RAM + 512KB banked RAM with a PSRAM chip (544KB total), or 32KB base + 32KB banked without one
- **Storage**: Limited only by SD card size

## Related Documentation

- [Web Interface (html/)](html/README.md)
- [PlatformIO Documentation](https://docs.platformio.org/)
- [Teensy 4.1 Documentation](https://www.pjrc.com/store/teensy41.html)
- [6502 CPU Reference](http://www.6502.org/)

## License

See LICENSE file in project root.

## Credits

- © 2024 A.C. Wright Design
- Based on [vrEmu6502](https://github.com/visrealm/vrEmu6502) by Troy Schrapel
- Uses [QNEthernet](https://github.com/ssilverman/QNEthernet) library by Shawn Silverman
- Uses [AsyncWebServer_Teensy41](https://github.com/khoih-prog/AsyncWebServer_Teensy41) library by Khoi Hoang
- Uses [ArduinoJson](https://github.com/bblanchon/ArduinoJson) library by Benoit Blanchon

## Version History

- **v1.0.0**: Initial release with full 65C02 emulation, network support, and web API