# Bench

The DEV's bench record: every bench session on the DEV, what it ran on, what it found, and where its logs are.

- **[LOG.md](LOG.md):** the running log, newest first, one entry per session, and a pointer to each session on
  another machine that used a board from this repository.
- **`logs/<date>-<label>/`:** each session's raw logs and summaries, as the tools wrote them.
- **`tools/scope/`:** `rigol.py`, the scope's client, over USB or the network. The DS1000Z's USB needs it: PyVISA's
  and python-usbtmc's USB clients stall on its replies. Run it with `~/.venvs/scope/bin/python`, which has pyusb.
  Over USB, use it for queries, the screen's waveform and the triggers; long raw reads come back damaged, so read
  deep memory over the network.

## What a log entry holds

The date; the machine and its boards, with their revisions; the parts that matter (chip, maker, date code or lot);
the jumpers and switches; the clock; the ROM; the program; the result; the log folder; and a one-line conclusion. A
session is logged in the repository of the machine it ran on, so a DEV board used on another machine has its session
there, and a pointer here.

The bench tools in forge's `bench/` write this log themselves: each run needs a session and its setup, saves its raw
text and summary in the session's `logs/<date>-<label>/`, rewrites the session's entry at the top of `LOG.md`, and
adds the pointers ([forge's `bench/README.md`](https://github.com/AC6502/AC6502-FORGE/blob/main/bench/README.md)). Only plain text goes in git.
