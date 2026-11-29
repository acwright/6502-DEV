# Bench log

Every bench session on the DEV, newest first, one entry per session. Each entry gives the machine and its boards,
the parts that matter, the jumpers and switches, the clock, the ROM, the program, the result, the session's log
folder, and a one-line conclusion. A session on another machine that used a board from this repository has a
one-line pointer under *Sessions on other machines*. How the folders are laid out is in [README.md](README.md).

---

## 2026-11-23 · The DB Emulator's BIOS to 1.8

- **Machine:** no machine: the DEV Board's SD card, in the Mac.
- **Program:** `ROMs/BIOS.bin` on the card replaced, then the card unmounted, remounted and the file hashed.
- **Result:** BIOS 1.6 → 1.8, SHA-256 `0343d53e…` after the remount.
- **Log:** none.
- **Conclusion:** the DB Emulator boots BIOS 1.8 from here on.
