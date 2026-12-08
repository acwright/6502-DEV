# Sitting 1, 2026-12-08: notes on the runs

What each run's own result doesn't say. The runs are in `runs.jsonl`, in order.

## The bench as it was

Only the GPIO Card was on the Backplane all day until the Output Board step. The brief for the day, and the setups of
the sessions after sitting 1 stopped on 2026-12-07, said the VCS Output Board and the Memory Card were fitted too;
they never were (the owner, 2026-12-08). `setup.json` here was corrected at 15:35, and the five earlier sessions'
setups and `LOG.md` entries with it.

## Run by run

- **1.1 (15:05, 15:06):** each fails on selftest's 75% CPU line alone (75.6%). The second's "PHI2 34 clocks off" was
  the poll's own lateness: `phi2phase` (15:06) read it 20 times, 6 to 26, none over 30.
- **1.2 and 1.3 (15:20):** the first `dev-scope` read each card over a bus already at the level the card would drive,
  so no read could show an edge; superseded by 15:25 (note in its record).
- **1.2 and 1.3 (15:25):** the result. 1.3 fails on the video and sound chips not answering: they weren't fitted.
- **heldread (15:27):** its own verdict was wrong (note in its record). With HW_PRESENT $3F it showed the two chips
  absent, which they were.
- **1.5 (15:35, 15:37):** fail, 260 and 279 of 102,400 reads wrong, on the guarded release.
- **viacatch (15:41 to 15:56), nine runs:** each "fail" is a miss caught, as the program is meant to (clean would be no
  miss). The first miss, run by run: DDRA written $02, $58, $08, $38, $11, $11, $38, $65 and $74, all DDRA, eight in
  the first pass and one in the second. The scope's capture missed the failing read in the first eight: a timeout
  trigger and a pulse-width trigger never fired, an arming in a second connection never triggered, and arming took
  longer than the program's first silence (the tool's faults, fixed in `scope.py`'s `start-catch`). The ninth
  (15:56) caught it: the failing read, the last cycle before the marker's two reads, had its address out 249 ns after
  PHI2 fell and 251 ns before it rose, A14 and RWB still while PHI2 was high, the idle back 265 ns after the fall, and
  D0 right (0 for $74): on the four lines probed, the 65C22 was asked properly. The wrong bits were among D1 to D7,
  not probed. All 1,167 cycles before it had their address set up 81 ns or more before PHI2 rose.
- **1.2 (15:52):** a check that the probes and the trigger still worked between viacatch runs. They did.
- **1.10 (15:59:11):** the scope answered "measure error!" at 1 kHz, which crashed the step and left the clock at 1
  kHz (put back to 1 MHz by hand at once). Fixed: a failed reading is no reading, and the step always puts 1 MHz back.
  The second run (15:59:55) is the result: the 6502 kept time at every speed; the scope read PHI2 right at 100 kHz,
  10 kHz and 100 Hz and gave no reading at the other four.
- **1.4 (16:00):** passes. The Teensy-side capture of D0 at each turn-round was dropped (the owner: not worth a probe
  held by hand); RESB was captured on CH3 against PHI2 (note in its record on the plug-in burst and PHI2's alias).
- **1.9 (16:03):** its one scope reading while RDY was held came back 0 Hz. With RDY free, the scope read 1 MHz
  three times out of three, so the rule was set first: three readings while held, two of 1 MHz to count as running.
  The rerun (16:06) read 1.0000 MHz three times: 1.9 passes. The first run's fail was the reading.

## 1.5's firmware A/B (16:43 to 16:45), after the probes came off and the USB was replugged

The plain release (`devboard`), then the guarded one, two runs each, after this morning's two guarded runs (260 and
279 wrong). Two of the four broke before dev-via ran, on its upload over the agent port ("ended short of the size
given", then a `data` line the agent didn't parse): new since the replug, every upload before it worked. The two that
ran, one of each release, read **0 wrong, and every one of the 256 timer readings 9, not 8**: the second read one
PHI2 period late every time, where this morning it was 1 or 2 in 256. So the guard and the changes since `d8b0baa`
are not what changed: both releases behave alike. What changed is the bench, two ways at once (the four probes off
J7, and the USB unplugged and plugged in again), so neither can be named.

- **hwcheck (16:47):** the BIOS finds a GPIO card at IO 6 on the bus. But its probe (DDRB written $AA and read back)
  passes on a bus that still holds the byte just written, so it can't tell (BIOS 1.8's ProbeGPIO, unlike
  ProbeSerial, has no guard against that).
- **viapresent (16:49):** a 65C22 answers at IO 6: DDRB read back right four times of four with another byte written
  to DDRA between.
- **1.1 (16:50):** selftest as this morning: 75.2%, nothing moved, PHI2 6 clocks off.

## Chasing the procedure (the owner: tests or procedure first, before any ghost)

- **1.5 three times (17:00 to 17:05), the guarded release up since 16:44, an upload retried once if it breaks:** 0
  wrong, every timer reading 9, each time. Steady, and steadily unlike the morning's.
- **The build:** d36844df, the morning's; the firmware's sources unchanged since `710d6e2`.
- **timerpair (17:11), on `devboard_guard_buslog`** (the guarded release with the record of external cycles; new env,
  same firmware otherwise): the DEV put the pair's two T1CL reads out **8 periods apart**, on time (address out 40-160
  clocks into the period, byte taken 577-602), and the 65C22 counted **9** ($FA, then $F1). By the rule set first:
  the DEV's schedule and the program are right; the extra count is on the bus side.
- **t1count (17:13), quiet, busy, quiet, busy:** the 65C22 counted 85 in the DEV's 85 periods with the bus quiet,
  and 146 in 126 with 20 writes to $9C00 (IO 8, nothing there) among them: **one extra count for each bus access**,
  to a window the 65C22 isn't even in. Its timer counts only PHI2, so at the GPIO Card PHI2 has an extra edge each
  time the bus switches for an access. Not the DEV's PHI2 timer (the record and selftest see it steady): the signal
  on the way, or at the card.
