# The DEV's firmware

This repository contains the [PlatformIO](https://platformio.org/) firmware for the DEV Board's Teensy 4.1.

## DB Controller
[`DB Controller/`](DB%20Controller/)

The DEV's firmware, version 1.0.0, which makes the Teensy 4.1 the CPU of an AC6502. `DB Controller.hex` in the folder is the build to flash: open it in PJRC's Teensy Loader app and press the Teensy's button. It does this:

- A W65C02S core of its own, run one clock cycle at a time, with `PHI2` from one of the Teensy's hardware timers at any speed from 1 Hz to 1 MHz.
- The ROM, the RAM and most of the cards inside the Teensy: the RAM Card (512 KB with a PSRAM chip), the Storage Card (an image on the SD card), the RTC Card (the Teensy's clock chip, kept by the board's battery), the Serial Card (a USB serial port) and the GPIO Card (a USB keyboard, or an Xbox One or Xbox 360 controller as the joystick). Each can be switched off, so that a real card takes its window.
- Every bus cycle to a real card goes out at its proper time. Each costs the Teensy nearly two `PHI2` periods, so a program busy on the video or sound card runs below 1 MHz: WizardsLab runs at about 85%.
- ROMs, carts and programs from the SD card, and files uploaded to it.
- A menu, a console and a port for scripts, on three USB serial ports; the four buttons; and the same commands over Ethernet, with a control page at `http://6502.local/`.

See [Firmware/DB Controller/README.md](DB%20Controller/README.md) for how to build it, flash it and use it.
