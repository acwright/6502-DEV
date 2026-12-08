# DB Controller sitting 2: notes

The runs, in order (2026-12-08, the guarded release on the DEV's own Teensy, the Backplane on J5 with no cards,
Ethernet to the router at 192.168.0.125):

1. **The whole sitting at full length (build 46bb9763), stopped in 2.3** (`sitting2-first-run-stopped.txt`; its
   record never written, as the run was stopped). Nobody was at the bench for its pulls: 2.1 failed on "the board
   never lost its link" after its five minutes, so the speeds were never run; **2.2 ran 171,974 commands, every one
   right, none lost, the heap +56 bytes, guard nothing** (its pull never came, so it ran on past 100,000 while
   waiting). The owner then asked for something quicker than pulls halfway through runs of minutes, and why there
   were five pulls (four tested the same recovery): ruled one pull with the commands flowing and the page open,
   plus 2.1's cable-out baseline.
2. **Short run, 2.1 with the cable** (`sitting2-short-run-2_1.txt`; stopped just after 2.1, before 2.2's pull, so its
   record wasn't written): **PASS, 3 cases at 19 speeds, every one on time; PHI2 0 to 26 clocks; the CPU at 1 MHz
   out 93.8%, in 93.7%, flooded 93.8%; 8,698 commands answered while flooded.**
3. **2.6 with the one pull** (record `sitting2-2026-12-08T20-31-04-2_6`): PASS, 3,000 commands right, the cable out
   14 s, 4 sent again, heap +0, the page loaded 15 times in two browsers and fine at the end, guard nothing.
4. **2.3 to 2.7 unattended, `--yes`** (record `sitting2-2026-12-08T20-31-51-2_3_2_7`): five of five pass. The
   network switched off and on in place of a pull. 2.3 and 2.7: the renewal sent and answered, the address kept,
   heap +0. 2.4: `6502.local` at 192.168.0.125 with `_http._tcp` on port 80. 2.5: 19 speeds on time with and
   without the page, CPU 93.7% both. 2.6: 100,000 commands right with the page loaded 475 times, heap +0.

**Found: `network on` after `network off` went unanswered for 121 s.** Every switch off and on in run 4 took 121 s to
answer again (the real pull in run 3: 14 s, since a lost link doesn't stop the listening). lwIP refuses to bind port
80 while the last connections are in TIME_WAIT (2 x TCP_MSL = 120 s); the Mac's sockets set SO_REUSEADDR, so devsim
never showed it. Fixed with `EthernetServer::beginWithReuse(port)` (QNEthernet's lwIP has SO_REUSE on).
`relisten.mjs`: 200 commands, `network off`, `network on`, the time until `info` answers over the network, three
rounds: **build 46bb9763 121.7 s, 121.7 s; the fix (build f4a19c8c) 0.0 s, 0.0 s, 0.0 s.**

**Seen, not chased:** each step that loads and resets the timed program (`dev-scope`) has the guard noting 6 late
batches up to 1.7 ms and ~144,100 moved cycles, the same count to within 40 each time (144,118, 144,139, 144,149),
also when the speeds were never run (run 1's 2.1), and none in the measured seconds. So it comes with the upload,
the `SYS`, or the reset and the BIOS's start, deterministically. Sitting 1's steps show the same kind of note. The
steps without the timed program (2.2, 2.3, 2.4, 2.6, 2.7): guard nothing.

PHI2's phase: 0 to 30 clocks over all the runs, the highest at 1 kHz with and without the page (28, 30); not
measured below 1 kHz (selftest's own rule).
