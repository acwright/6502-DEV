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

## The GPIO Card in the DEV Board's own slot, J4, the ribbon off J5 (the owner, 17:15)

No ribbon, no Backplane: the card and the DEV Board only.

- **t1count (17:17), on the logging build:** 84 counts in 85 periods quiet, 125 in 126 busy, twice each: the same
  constant -1 (the timer's load) both ways, so **no extra count per access** here. On the Backplane it was +20.
- **timerpair (17:18, 17:21 x3):** 8 periods apart in the record, counted 8; 768 pairs, every one 8.
- **1.5 on the guarded release, ten runs (17:20 to 17:35):** **0 reads wrong in every run.** The timer: 6 runs right,
  4 runs each with **one pair of 256 counted 9** (dev-via now keeps the first 8 counts that aren't 8). On the logging
  build, two runs: 0 wrong, every pair 8 (that build moves far more cycles: 2.2 million in the step).
- So the card on the DEV Board's own slot reads and writes right, and counts PHI2 right whether the bus is busy or
  quiet. The rare single 9 on the release is not the per-access count (that would be hundreds); whether it is the DEV
  putting one read a period late (its design does, when a batch is late) or the card is not shown yet.

## What the schematics show (the owner: explain from the schematic, facts only)

- DEV Board Rev 1.0: PHI2 leaves U3 (SN74LVC4245A, its 5 V side, pin 3; RESB, RWB and SYNC on pins 4-6 of the same
  chip) to J4 pin 17 and J5 pin 17 in parallel, with no series resistor or termination. Ground on J4 and J5 is pins 1
  and 40 only.
- GPIO Card Rev 1.0: PHI2 from the card edge straight to the 65C22's pin 25, no buffer.
- Backplane Rev 1.0: five card slots (J1-J5) and two bus headers (J6, J7) in parallel; ground pours on both layers,
  joined to each connector at pins 1 and 40 only.
- So the card in J4 has the DEV Board's own ground beside U3. Through J5 its PHI2 and its ground travel a 40-wire
  ribbon in which only wires 1 and 40 are ground, shared by the return current of every line that switches; PHI2 is
  wire 17, between A11 (16) and A10 (18).
- The data so far: the extra count comes with that path and not without it, once per access, and it came with IO 8
  writes, which leave A10 and A11 (the wires either side of PHI2) unchanged. It does not yet show the mechanism.

## The morning's captures, checked for PHI2 (the owner: if the scope doesn't show it, it isn't so)

Every saved capture (`scope.py`'s edge finder over the raw samples; all taken this morning, the four probes on J7
with 15 cm ground clips): at each bus switch during PHI2's low half, PHI2 at J7 rings to about -2.3 and +2.4 V
(median peak 2.8 V), over 2.0 V for 4 ns typically and 32 ns at most, all within about 30 ns of the switch; away
from bus switches PHI2's low half stays under 1 V. At the same moments RWB, on reads when it doesn't switch, moves
2.2-2.7 V, and D0 the same: every probed line rings, switching or not, as the ground clips pick up the switching.
These captures can't tell that from a disturbance on the lines themselves, and with that ringing on the screen the
65C22's timer counted right (1 or 2 pairs in 256 off). **So the scope does not confirm an extra PHI2 edge, and the
electrical explanation is withdrawn.** What stands, measured, with no mechanism named: on the Backplane path this
afternoon, without the probes, one extra count per bus access; in J4, none.

## 1.8, then the VCS Output Board on J5 (1.6, 1.7)

- **1.8 (17:45), the Memory Card in J4:** passes. ROM off, the reset vector read $B32C, BIOS 1.8's own (checked
  against its image), so the boot came from the card's EEPROM.
- **The Output Board's ribbon on the DEV Board's J5,** nothing in J4, no Backplane. The owner: the BIOS on the VGA
  monitor and its startup beep at power-on.
- **1.6 (17:50):** fail, but the tool's: 16 KB of VRAM right, and "71.40 frames a second" timed by the 6502's own
  cycle count, which leaves out the periods its accesses were moved by (357,184 in the step, mostly in the status
  polling loop). Its screen question was never asked. Fixed: timed by this Mac's clock, the 6502's count beside it.
- **1.7 (17:51):** fail, the procedure's: 1.6 failed without a question, so 1.7 began at once and the scale played
  before the owner had been asked to listen; the owner heard four notes. Fixed: 1.7 waits for the listener.
- **1.6 (17:55):** passes: 16 KB of VRAM right, 58.14 frames a second by the Mac's clock (70.26 by the 6502's count;
  the clock's figure is good to a percent or two, from polling the agent), the BIOS screen back clean (the owner).
- **1.7 (17:57):** fail, the program's: "note, click, note, click", every other note skipped (the owner). `dev-sid`
  gated voice 1 off and on again 25 us apart between notes. Rule set first: with 0.1 s of silence after each
  gate-off, all eight notes heard means that was the cause; notes still skipped means something else.
- **1.7 (18:01):** passes: all eight notes, C to C, each clean (the owner), OSC3 moving on 256 reads of 256. So the
  skipped notes were the program's re-gating.

## 1.11 (18:10)

The owner: a few minutes, not the hour (at an idle prompt the bus is all but silent, and the guarded release has soaked
clean for 30 minutes twice with real cards fitted). An hour's run started at 18:05 was stopped after two minutes,
before it logged anything. The 5-minute run passes: BASIC answered 5 of 5, the BIOS prompt clean on the monitor (the
owner), then selftest 999,320 cycles a second, nothing moved, CPU 75.2%; no reset or warning.

## The Backplane again, three tests (the owner, 18:00): the suspect narrowed to the Backplane board and its slot

The Output Board used the same ribbon (the owner), so the ribbon is shown good. Rules set before the runs:
test 1, a good card passes on the Backplane: the Backplane carries reads and writes; fails: it is bad. Test 2, today's
release fails again: reproduced; passes twice: it doesn't repeat. Test 3, yesterday's `d8b0baa` build passes twice
where today's fails: the firmware changes since are part of it; both fail: they aren't.

- **Test 1 (18:04), the Memory Card alone on the Backplane, in the slot the GPIO Card used this morning:** 1.8
  passes (RAM off, 0 wrong twice over $2000-$7EFF; the boot from its EEPROM; ROM off alone the prompt). The Backplane
  and that slot carry a good card's reads and writes.
- **Test 2 (18:07), the GPIO Card alone in the same slot, today's guarded release:** 1.5 twice: 0 reads wrong, all
  256 timer readings 9, both runs. Reproduced.
- **Test 3 (18:09), yesterday's build `d8b0baa` (the plain release that read 0 wrong, timer exact, on the Backplane
  on 2026-12-07 at 21:30), built from a separate checkout:** 1.5 twice: 0 wrong, all 256 readings 9, both runs. **The
  firmware changes since yesterday are not the cause.** Today's guarded release put back at 18:11.

What differs between the Backplane runs that counted right and those that count 9 is no longer the firmware. The
runs that counted right (2026-12-07 21:30 with `d8b0baa`; this morning with d36844df) had a 10x probe on PHI2 at J7
(the 12-07 session's setup records the PHI2 probe on J7, and it was still there this morning); every run since the
probes came off counts 9, on either build. That is a correlation, not a cause: a test with the PHI2 probe alone,
on and off, would show whether it holds.

## The PHI2 probe, on and off (18:13 to 18:19)

One 10x probe, its tip on PHI2 at J7 pin 17 and its ground clip on pin 1, the scope on, no captures taken; the GPIO
Card alone in the same Backplane slot; today's guarded release. Rule set before: the 9s vanish with the probe on and
come back with it off, the probe changes what the 65C22 counts on this path; otherwise not the probe.

| PHI2 probe | Timer pairs counted 9, of 256 | Reads wrong |
|---|---|---|
| off (test 2, 18:07) | 256, 256 | 0, 0 |
| on (18:14) | 2, 5 | 0, 0 |
| off (18:17) | 256, 256 | 0, 0 |

**The 9s follow the probe:** with it on they fall from 256 to a few (not quite none: a few, as with the card in J4);
off, all 256 again. So on the Backplane path PHI2 at the 65C22 is marginal: without the probe the 65C22 counts one
period more for each bus access, and the probe's load on PHI2 at J7 (about 15 pF and 10 Mohm, and its ground clip
joining the Backplane's ground to the scope's) brings it back. Which of those two does it, and the mechanism, are not
shown. In a machine with no probe, the DEV Board, a Backplane and this GPIO Card run the 65C22's timers one count
fast for every bus access.

Also from the record, a correlation not tested: this morning's read misses (260-279 a run) came only with all four
probes on (PHI2, A14, RWB, D0); with none, or the PHI2 probe alone, the reads were right in every run.

## Contacts cleaned, then another slot (18:25 to 18:33), no probes

The owner cleaned the GPIO Card's edge and the Backplane's card connectors with DeoxIT. Rule set before: the 9s gone
(none, or a few as in J4) in the same slot, the cleaning changed it; 256 of 256 again, it didn't. Then the card in
another slot, the Backplane's J4 (slot two), to tell the slot from the Backplane.

- **Same slot, cleaned (18:25):** 256 of 256 off, twice (one reading 10, the rest 9); 0 reads wrong. Not the contacts.
- **Slot two, J4 (18:31):** 256 of 256 off (all 9), twice; 0 reads wrong. Not the slot.

So far, on the path through J5's ribbon and the Backplane: not the firmware (two builds), not the contacts, not the
slot; a probe on PHI2 at J7 brings the count right; the card in the DEV Board's own J4 counts right. The ribbon
carried the Output Board's reads and writes, but nothing on that board counts PHI2 checkably, so for PHI2 the ribbon
and the Backplane are not told apart.

## The card back in the DEV Board's J4 (18:36 to 18:45); the owner hasn't touched the card

- **The Backplane still on J5's ribbon, no card on it (18:37):** 6 and 8 pairs of 256 counted 9, the rest 8; 0 reads
  wrong.
- **No ribbon, no Backplane (18:43):** 9 and 9 of 256 counted 9; 0 reads wrong.

So the Backplane hanging on the bus doesn't add the 9s at J4. In J4 a few pairs counted 9 in every run of these four
(earlier today, at 17:24-17:35 in J4, six runs of ten had none). The few 9s are a separate thing from the Backplane
path's 256: whether the DEV moved those reads a period late (its design, rule 5) or the card counted an extra
edge is not shown.

## The few 9s in J4: the firmware (the owner: tests or firmware first; the card works in the COB)

- **The runner silent during dev-via (`--quiet 8000`, 18:35):** 5 and 5 pairs counted 9 (polling: 9 and 9 just before).
  Rule set first: gone when silent, the polling; still there, not the polling. Not the polling.
- **The move record (`devboard_guard_moves`, a new diagnostic build: each moved cycle, why, how late the core and its
  batch were, the code the batch interrupted), viamove (18:42, dev-via with a marker at the first pair off 8):** that
  run had no pair off 8, but recorded **485 accesses moved** in the one run, every one late for its address (141 clocks
  past its period's start against the 130 allowed), every one in a batch that woke **480-499 clocks late**, its access
  decided 189-208 clocks in.
- **Why every batch was ~490 late:** each batch vector worked out its wait from the moment the batch ended, then
  stopped the PIT, cleared its flag, waited on a barrier and cleared the pending interrupt before loading it (the
  guard's progClocks: 383-423 clocks). So every wake came that much late, plus the vector's entry: nearly all of
  BUS_MARGIN (500). Fixed (6502-DEV `a5ed8fe`): the wait counted just before the timer is loaded.
- **The fix, on the move-log build (18:47, twice):** 2 and 1 moves in a dev-via run (485 before); no pair off 8.
- **A/B/A on the guarded release, J4 (rule set first: the fix gives no 9s in two runs and the unfixed build gives 9s
  again, the wake's count caused them):** unfixed 5, 5, 9, 9 (earlier); **fixed (71f4d567) 0 and 0, 1.5 passes
  twice**; unfixed (d36844df, built from the committed code) 7 and 17. **So the few 9s were the firmware's.** 0 reads
  wrong throughout. selftest on the fixed build as before: 999,509 cycles a second, nothing moved, CPU 75.4%.
- Left on the board: the fixed guarded release (71f4d567).

## The Backplane with the fix (18:58), the card in its slot 1 (J5), as in the early tests

Rule set first: the 256 of 256 drop to none, the Backplane's 9s were the firmware too; they stay, a separate fault.
1.5 twice on the fixed guarded release (71f4d567): **256 of 256 counted 9, both runs**; 0 reads wrong; moved cycles in
the step about 2,200, as in J4 with the fix. A separate fault.

What stands, with the firmware fixed and the same in both places, and the same test: the card in the DEV Board's J4
counts every pair 8; on the Backplane, through J5's ribbon, every pair 9, and the DEV's own record (bus log, 17:11)
puts the two reads 8 periods apart, on time; a probe on PHI2 at the Backplane's J7 brings it to a few. The firmware
cannot tell one slot from the other. No mechanism is named.
- **timerpair on the logging build with the fix (18:53, the Backplane):** the DEV's record puts the two T1CL reads 8
  periods apart, on time (address out 40-160 clocks into the period), the batch 222 clocks late (443-466 before the
  fix); the 65C22 counted 9 on the first pair. The fixed guarded release (71f4d567) put back.
- **viamove on the Backplane with the fix (18:58, twice; the owner: is the timing different on the Backplane?):** rule
  set first: a T1CL read moved just before the record stopped, the DEV's timing makes the 9 there; none, it put the
  pair out on time. dev-via 256 of 256 counted 9 both runs; the record stopped at the first; **2 moves in each run,
  both at the program's start after the reset, none in the register passes and none of a T1CL read.** So on the
  Backplane the DEV moves nothing, as in J4 with the fix, and puts the pairs out on time (as the bus log showed).
  The bus log's flags at the T1CL reads (17:11, 18:53) show RDY high and nothing held, so RDY, IRQB and NMIB, the
  bus's inputs to the DEV, aren't changing what it does there either.
- **How sure is the J4 fix (the owner's question)?** Two passing runs alone don't show it: before the fix some J4
  runs had no 9s either. What the fix is shown to do: moves in a dev-via run 485 before, 1-2 after (twice each), every
  recorded move from the same ~490-clock late wake it removes. Not shown yet: that a J4 9 is one of those moves (no 9
  has been caught in the record), and enough fixed runs to rule out chance.

## Ten fixed runs in J4 (19:03 to 19:15; the owner)

The card back in the DEV Board's J4, no ribbon. Rule set first: all ten with no pair counted 9, the fix holds (the
unfixed build's last eight runs in J4 all had 5-17); any 9, it hasn't removed them all. **All ten pass: 0 reads
wrong, 0 pairs off, every run** (12 of 12 with the two before). The fix holds. The Backplane difference (256 of 256
there with the same build, the DEV's timing and inputs the same by its records) is open, with no cause named.

## Closed

The owner closed phase 8 (19:20) and carried the Backplane item to phase 9. Left on the bench: the GPIO Card in the
DEV Board's J4, no ribbon, the fixed guarded release (71f4d567).
