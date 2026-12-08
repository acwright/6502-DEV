"""The DS1054Z for the sittings: what sitting.mjs asks of the scope, answered as one line of JSON.

    python scope.py --host ADDR freq CHAN HZ       a single capture of CHAN around HZ: its frequency, high and low times
    python scope.py --host ADDR bus [--save F]     sitting 1's probes on the Backplane's J7 (CH1 PHI2, CH2 A14,
                                                   CH3 RWB, CH4 D0), 12 ms of the bus at 4 ns while dev-scope runs:
                                                   PHI2's periods, and each external cycle's timing (below)
    python scope.py --host ADDR turnround [--save F]   CH2 moved to the Teensy's own D0 (pin 19, U5's Teensy side):
                                                   at each write, which came first, RWB low or the Teensy's pin driven
    python scope.py --host ADDR poweron-arm        CH2 on RESB (J7 pin 3), CH4 on VCC (pin 2): armed for the power-on
    python scope.py --host ADDR poweron-read [--save F]   ...then read: RESB from VCC's rise to its release

Run with ~/.venvs/scope/bin/python (numpy). The scope's client is 6502-DEV's Bench/tools/scope/rigol.py, over
the network: deep reads over USB come back damaged. --save keeps the samples (numpy's .npz) for a second look;
they are bulk, not for git.

Times are from the edges' 2.5 V crossings (1.65 V for the Teensy's own 3.3 V pin), found with hysteresis so the
15 cm ground clips' ringing is not taken for an edge; at 250 MS/s a time is good to a sample, 4 ns.
"""
import json, os, sys, time

import numpy as np

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../../Bench/tools/scope"))
from rigol import Scope  # noqa: E402

STEPS = [1, 2, 5]
CHUNK = 250000        # the most points one :WAV:DATA? gives in BYTE mode
LATCH_NS = 83.3       # busLatchAt(P) = P - 50 clocks: the byte is taken 50 clocks before PHI2 falls (timing.h)


def timebase_for(hz, periods=3):
    """The 1-2-5 timebase at or above the one that shows `periods` periods across the 12 divisions."""
    want = periods / (hz * 12)
    decade = 1e-9
    while True:
        for s in STEPS:
            if s * decade >= want * 0.999:
                return s * decade
        decade *= 10


def number(text):
    v = float(text)
    return None if v > 1e37 else v


def wait_stop(s, seconds):
    limit = time.time() + seconds
    while time.time() < limit:
        if s.q(":TRIG:STAT?").strip() == "STOP":
            return True
        time.sleep(0.2)
    return False


def freq(s, chan, hz):
    s.w(":STOP")
    s.w(f":{chan}:DISP 1")
    s.w(f":{chan}:SCAL 2")
    s.w(f":{chan}:OFFS -4")
    tb = timebase_for(hz)
    s.w(f":TIM:MAIN:SCAL {tb}")
    s.w(":TIM:MAIN:OFFS 0")
    s.w(":TRIG:MODE EDGE")
    s.w(f":TRIG:EDG:SOUR {chan}")
    s.w(":TRIG:EDG:SLOP POS")
    s.w(":TRIG:EDG:LEV 2.5")
    s.w(":TRIG:SWE SING")
    s.w(":SING")
    time.sleep(0.3)
    captured = wait_stop(s, 12 * tb * 3 + 5)
    out = {"chan": chan, "expected": hz, "timebase": tb, "captured": captured}
    if captured:
        out["freq"] = number(s.q(f":MEAS:ITEM? FREQ,{chan}"))
        out["high"] = number(s.q(f":MEAS:ITEM? PWID,{chan}"))
        out["low"] = number(s.q(f":MEAS:ITEM? NWID,{chan}"))
    s.w(":TRIG:SWE AUTO")
    s.w(":RUN")
    return out


# --- Deep captures ---

def setup_channels(s):
    for c in range(1, 5):
        s.w(f":CHAN{c}:DISP 1")
        s.w(f":CHAN{c}:PROB 10")
        s.w(f":CHAN{c}:SCAL 2")
        s.w(f":CHAN{c}:OFFS -4")
        s.w(f":CHAN{c}:BWL OFF")
        s.w(f":CHAN{c}:COUP DC")


def arm(s, tb, mdep, source, slope, level, offset=0.0):
    """A single capture, armed: 4 channels, `mdep` points over 12 divisions of `tb`."""
    s.w(":RUN")
    time.sleep(0.3)
    setup_channels(s)
    s.w(f":TIM:MAIN:SCAL {tb}")
    s.w(f":TIM:MAIN:OFFS {offset}")
    s.w(f":ACQ:MDEP {mdep}")
    s.w(":ACQ:TYPE NORM")
    s.w(":TRIG:MODE EDGE")
    s.w(f":TRIG:EDG:SOUR {source}")
    s.w(f":TRIG:EDG:SLOP {slope}")
    s.w(f":TRIG:EDG:LEV {level}")
    s.w(":TRIG:SWE SING")
    time.sleep(0.5)
    s.w(":SING")
    time.sleep(0.5)


def read_raw(s, chan):
    """The whole memory of `chan`, in volts, and the time step."""
    s.w(f":WAV:SOUR {chan}")
    s.w(":WAV:MODE RAW")
    s.w(":WAV:FORM BYTE")
    pre = [float(x) for x in s.q(":WAV:PRE?").split(",")]
    points, xinc, yinc, yorig, yref = int(pre[2]), pre[4], pre[7], pre[8], pre[9]
    parts = []
    for start in range(1, points + 1, CHUNK):
        s.w(f":WAV:STAR {start}")
        s.w(f":WAV:STOP {min(start + CHUNK - 1, points)}")
        parts.append(np.frombuffer(s.block(":WAV:DATA?"), dtype=np.uint8))
    raw = np.concatenate(parts)
    if len(raw) != points:
        raise OSError(f"{chan}: {len(raw)} points read of {points}")
    return ((raw.astype(np.float32) - yorig - yref) * yinc), xinc


def capture(s, chans=("CHAN1", "CHAN2", "CHAN3", "CHAN4")):
    v = {}
    dt = None
    for c in chans:
        v[c], dt = read_raw(s, c)
    s.w(":TRIG:SWE AUTO")
    s.w(":RUN")
    return v, dt


# --- Edges ---

def edges(v, lo, hi, mid, settle=5):
    """Rising and falling edges as sample positions (fractional, at `mid`), from a level that changes only once the
    signal has passed `hi` going up or `lo` going down; a change undone within `settle` samples is ringing."""
    state = np.full(len(v), np.nan, dtype=np.float32)
    state[v > hi] = 1
    state[v < lo] = 0
    # carry each known level forward
    idx = np.where(~np.isnan(state), np.arange(len(v)), 0)
    np.maximum.accumulate(idx, out=idx)
    level = state[idx]
    level[np.isnan(level)] = level[~np.isnan(level)][0] if np.any(~np.isnan(level)) else 0
    change = np.flatnonzero(np.diff(level)) + 1
    # drop a change undone within `settle` samples (both of the pair)
    keep = np.ones(len(change), dtype=bool)
    for i in range(len(change) - 1):
        if keep[i] and change[i + 1] - change[i] < settle:
            keep[i] = keep[i + 1] = False
    change = change[keep]
    rises, falls = [], []
    for c in change:
        up = level[c] == 1
        # back from the hysteresis crossing to the mid crossing
        j = c
        while j > 0 and ((v[j - 1] >= mid) if up else (v[j - 1] <= mid)):
            j -= 1
        if j == 0:
            continue
        a, b = v[j - 1], v[j]
        t = (j - 1) + ((mid - a) / (b - a) if b != a else 0.0)
        (rises if up else falls).append(t)
    return np.array(rises), np.array(falls), level


def stats(xs, unit=1.0):
    xs = np.asarray(xs, dtype=float) * unit
    if len(xs) == 0:
        return None
    return {"n": int(len(xs)), "min": round(float(xs.min()), 1), "median": round(float(np.median(xs)), 1), "max": round(float(xs.max()), 1)}


def before(arr, t):
    """The last of the sorted `arr` before t, or None."""
    i = np.searchsorted(arr, t) - 1
    return float(arr[i]) if i >= 0 else None


def after(arr, t):
    i = np.searchsorted(arr, t)
    return float(arr[i]) if i < len(arr) else None


# --- The bus, with dev-scope running ---

def bus(s, save=None):
    # 3M points at 250 MS/s: 12 ms, 4 ns a sample (at 2 ms a division the scope halves the rate). Triggered on
    # an external cycle's address (A14 falling).
    arm(s, 0.001, 3000000, "CHAN2", "NEG", 2.5)
    if not wait_stop(s, 20):
        s.w(":TRIG:SWE AUTO")
        s.w(":RUN")
        return {"captured": False, "why": "no external cycle (A14 never fell) in 20 s"}
    srate = number(s.q(":ACQ:SRAT?"))
    v, dt = capture(s)
    if save:
        np.savez_compressed(save, dt=dt, **{k: v[k] for k in v})
    return analyse_bus(v, dt, srate)


def analyse_bus(v, dt, srate=None):
    ns = dt * 1e9
    p_r, p_f, _ = edges(v["CHAN1"], 1.2, 3.3, 2.5)
    a_r, a_f, a_lv = edges(v["CHAN2"], 1.2, 3.3, 2.5)
    w_r, w_f, w_lv = edges(v["CHAN3"], 1.2, 3.3, 2.5)
    d_r, d_f, d_lv = edges(v["CHAN4"], 1.2, 3.3, 2.5)
    d_all = np.sort(np.concatenate([d_r, d_f]))
    out = {"captured": True, "sampleNs": round(ns, 3), "srate": srate, "samples": int(len(v["CHAN1"]))}

    # PHI2: each period fall to fall, its high time rise to fall.
    periods = np.diff(p_f) * ns
    highs = [(f - before(p_r, f)) * ns for f in p_f if before(p_r, f) is not None and (f - before(p_r, f)) * ns < 900]
    out["phi2"] = {"periods": stats(periods), "high": stats(highs), "rises": int(len(p_r)), "falls": int(len(p_f)),
                   "top": round(float(np.percentile(v["CHAN1"], 99.9)), 2), "bottom": round(float(np.percentile(v["CHAN1"], 0.1)), 2)}

    # Each period that carries an external cycle: A14 low at the rise.
    rows = []
    for k in range(len(p_f) - 1):
        f0, f1 = p_f[k], p_f[k + 1]
        r = after(p_r, f0)
        if r is None or r > f1:
            continue
        ri = int(round(r))
        if a_lv[ri] != 0:
            continue
        write = w_lv[ri] == 0
        a_fall = before(a_f, r)
        a_rise = after(a_r, f1)
        # the address out in this period (a cycle RDY held, or one after another, has it out from before)
        own = a_fall is not None and a_fall > f0 - 20 / ns
        # the idle back within the next period's low half (else the next cycle is external too)
        back = a_rise is not None and (a_rise - f1) * ns < 500
        row = {"k": k, "write": bool(write),
               "setup": (r - a_fall) * ns if own else None,
               "hold": (a_rise - f1) * ns if back else None,
               "a14Out": (a_fall - f0) * ns if own else None}
        latch = f1 - LATCH_NS / ns
        if write:
            rw_f, rw_r = before(w_f, r), after(w_r, f1)
            row["rwbSetup"] = (r - rw_f) * ns if rw_f is not None and rw_f > f0 - 20 / ns else None
            row["rwbHold"] = (rw_r - f1) * ns if rw_r is not None and (rw_r - f1) * ns < 500 else None
            row["bit"] = int(d_lv[int(round(f1)) - 3])
            last = before(d_all, f1)
            row["dataSetup"] = (f1 - last) * ns if last is not None and last > f0 else None      # None: unchanged all period
            row["dataAfterRwb"] = (last - rw_f) * ns if last is not None and rw_f is not None and last > rw_f - 50 / ns else None
            nxt = after(d_all, f1)
            row["dataHold"] = (nxt - f1) * ns if nxt is not None else None
        else:
            # What the bus held before the address went out, what was taken at the latch, and the edge between.
            held_at = (a_fall if own else f0) - 2
            row["held"] = int(d_lv[int(held_at)])
            row["bit"] = int(d_lv[int(round(latch))])
            row["volts"] = round(float(v["CHAN4"][int(round(latch))]), 2)
            if row["bit"] != row["held"]:
                edge = after(d_r if row["bit"] else d_f, held_at)
                if edge is not None and edge < latch:
                    row["edge"] = (edge - r) * ns           # from PHI2's rise; negative: before it
                    row["latchMargin"] = (latch - edge) * ns
                    row["changesAfter"] = int(np.sum((d_all > edge + 1) & (d_all < f1)))
        rows.append(row)

    # A pass: two writes ($55, then $AA), then nine reads (dev-scope.asm).
    names = ["viaUp", "viaDown", "vdpOver0", "viaUp", "sidOver1", "viaDown", "sidOver0", "viaUp", "vdpOver1"]
    slot = {}
    i = 0
    while i < len(rows):
        run = rows[i:i + 11]
        if len(run) == 11 and [r["write"] for r in run] == [True, True] + [False] * 9 and run[0]["bit"] == 1 and run[1]["bit"] == 0:
            slot.setdefault("w55", []).append(run[0])
            slot.setdefault("wAA", []).append(run[1])
            for name, r in zip(names, run[2:]):
                slot.setdefault(name, []).append(r)
            i += 11
        else:
            slot.setdefault("other", []).append(rows[i])
            i += 1
    out["externals"] = len(rows)
    out["passes"] = len(slot.get("w55", []))
    out["unplaced"] = len(slot.get("other", []))
    every = rows
    out["address"] = {"out": stats([r["a14Out"] for r in every if r["a14Out"] is not None]),
                      "setup": stats([r["setup"] for r in every if r["setup"] is not None]),
                      "hold": stats([r["hold"] for r in every if r["hold"] is not None])}
    writes = [r for r in every if r["write"]]
    out["writes"] = {"n": len(writes),
                     "rwbSetup": stats([r["rwbSetup"] for r in writes if r.get("rwbSetup") is not None]),
                     "rwbHold": stats([r["rwbHold"] for r in writes if r.get("rwbHold") is not None]),
                     "dataSetup": stats([r["dataSetup"] for r in writes if r.get("dataSetup") is not None]),
                     "dataAfterRwbLow": stats([r["dataAfterRwb"] for r in writes if r.get("dataAfterRwb") is not None]),
                     "dataHold": stats([r["dataHold"] for r in writes if r.get("dataHold") is not None]),
                     "bits": {"w55": sorted({r["bit"] for r in slot.get("w55", [])}), "wAA": sorted({r["bit"] for r in slot.get("wAA", [])})}}

    def card(rs):
        driven = [r for r in rs if r["bit"] != r["held"]]
        timed = [r for r in driven if "edge" in r]
        ones = [r["volts"] for r in rs if r["bit"] == 1]
        zeros = [r["volts"] for r in rs if r["bit"] == 0]
        return {"n": len(rs), "ones": len(ones), "differFromHeld": len(driven),
                "edge": stats([r["edge"] for r in timed]), "latchMargin": stats([r["latchMargin"] for r in timed]),
                "changedAfter": sum(1 for r in timed if r["changesAfter"]),
                "voltsHigh": round(float(np.median(ones)), 2) if ones else None,
                "voltsLow": round(float(np.median(zeros)), 2) if zeros else None}

    reads = {name: card(slot.get(name, [])) for name in ["viaUp", "viaDown", "vdpOver0", "vdpOver1", "sidOver0", "sidOver1"]}
    reads["vdp"] = card(slot.get("vdpOver0", []) + slot.get("vdpOver1", []))
    reads["sid"] = card(slot.get("sidOver0", []) + slot.get("sidOver1", []))
    out["reads"] = reads
    return out


# --- The Teensy's side of U5, at each write ---

def turnround(s, save=None):
    # CH2 on the Teensy's pin 19 (3.3 V); triggered on RWB falling: a write.
    arm(s, 0.001, 3000000, "CHAN3", "NEG", 2.5)
    if not wait_stop(s, 20):
        s.w(":TRIG:SWE AUTO")
        s.w(":RUN")
        return {"captured": False, "why": "no write (RWB never fell) in 20 s"}
    v, dt = capture(s)
    if save:
        np.savez_compressed(save, dt=dt, **{k: v[k] for k in v})
    return analyse_turnround(v, dt)


def analyse_turnround(v, dt):
    ns = dt * 1e9
    p_r, p_f, _ = edges(v["CHAN1"], 1.2, 3.3, 2.5)
    t_r, t_f, t_lv = edges(v["CHAN2"], 0.8, 2.3, 1.65)
    w_r, w_f, _ = edges(v["CHAN3"], 1.2, 3.3, 2.5)
    b_r, b_f, b_lv = edges(v["CHAN4"], 1.2, 3.3, 2.5)
    out = {"captured": True, "sampleNs": round(ns, 3), "writes": int(len(w_f)),
           "teensyTop": round(float(np.percentile(v["CHAN2"], 99.9)), 2)}
    # A write starts with RWB falling. The Teensy's pin may change only after it (U5 then takes its A side as
    # input); before it, U5 is driving that side from the bus, and the two would fight.
    starts, fights, ends = [], 0, []
    for f in w_f:
        r_end = after(w_r, f)
        if r_end is None:
            continue
        # the Teensy's D0 rising during the write (a write of 1 over a bus at 0)
        up = after(t_r, f - 400 / ns)
        if up is not None and up < r_end:
            starts.append((up - f) * ns)
            # a fight: the Teensy side part-way (0.8-2.3 V) for 8 ns or more just before RWB fell
            seg = v["CHAN2"][max(0, int(f - 60 / ns)):int(f)]
            if np.sum((seg > 0.8) & (seg < 2.3)) >= int(8 / ns):
                fights += 1
        # at the write's end: RWB rising, then U5 drives the Teensy side from the bus
        ends.append((r_end - f) * ns)
    out["teensyD0AfterRwbLow"] = stats(starts)
    out["midLevelBeforeRwbLow"] = fights
    out["rwbLowFor"] = stats(ends)
    # What the Teensy side does as RWB rises: any part-way level (a fight) in the 60 ns before it
    mids = 0
    for r in w_r:
        seg = v["CHAN2"][max(0, int(r - 60 / ns)):int(r + 20 / ns)]
        if np.sum((seg > 0.8) & (seg < 2.3)) >= int(8 / ns):
            mids += 1
    out["midLevelAroundRwbHigh"] = mids
    out["rwbRises"] = int(len(w_r))
    return out


# --- RESB from power-on ---

def poweron_arm(s):
    # 500 ms a division, the trigger (VCC rising past 2.5 V) half a division from the left: 5.75 s after it.
    arm(s, 0.5, 3000000, "CHAN4", "POS", 2.5, offset=0.5 * 5.5)
    return {"armed": s.q(":TRIG:STAT?").strip()}


def poweron_read(s, save=None, wait=120):
    if not wait_stop(s, wait):
        s.w(":TRIG:SWE AUTO")
        s.w(":RUN")
        return {"captured": False, "why": f"VCC never rose in {wait} s"}
    v, dt = capture(s)
    if save:
        np.savez_compressed(save, dt=dt, **{k: v[k] for k in v})
    return analyse_poweron(v, dt)


def analyse_poweron(v, dt):
    vcc, resb, phi2 = v["CHAN4"], v["CHAN2"], v["CHAN1"]
    up = np.flatnonzero(vcc > 2.5)
    if len(up) == 0:
        return {"captured": True, "why": "VCC never above 2.5 V"}
    t0 = up[0]
    on = np.flatnonzero(vcc > 4.5)
    t45 = on[0] if len(on) else None
    ms = lambda i: round(float((i - t0) * dt * 1e3), 3)  # noqa: E731
    after_on = resb[t0:]
    high = np.flatnonzero(after_on > 2.0)
    # the release: RESB high and staying high for 10 ms
    hold = max(1, int(0.01 / dt))
    release = None
    for i in high:
        if np.all(after_on[i:i + hold] > 2.0):
            release = int(i)
            break
    early = high[high < release] if release is not None else high
    phi2_moves = np.flatnonzero(np.abs(np.diff((phi2[t0:] > 2.5).astype(np.int8))))
    return {"captured": True, "sampleUs": round(dt * 1e6, 3),
            "vccTo4v5Ms": ms(t45) if t45 is not None else None,
            "vccTop": round(float(np.percentile(vcc[t0:], 99)), 2),
            "resbMaxBeforeRelease": round(float(after_on[:release].max()), 2) if release else round(float(after_on.max()), 2),
            "resbHighSamplesBeforeRelease": int(len(early)),
            "resbFirstHighMs": ms(t0 + early[0]) if len(early) else None,
            "releaseMs": ms(t0 + release) if release is not None else None,
            "phi2FirstEdgeMs": ms(t0 + phi2_moves[0]) if len(phi2_moves) else None,
            "windowAfterMs": round(float((len(vcc) - t0) * dt * 1e3), 1)}


def main(argv):
    host = None
    save = None
    if "--host" in argv:
        i = argv.index("--host")
        host = argv[i + 1]
        argv = argv[:i] + argv[i + 2:]
    if "--save" in argv:
        i = argv.index("--save")
        save = argv[i + 1]
        argv = argv[:i] + argv[i + 2:]
    verb = argv[:1]
    s = None if verb == ["analyse"] else (Scope(host=host, timeout=20) if host else Scope(timeout=20))
    if verb == ["freq"] and len(argv) == 3:
        out = freq(s, argv[1], float(argv[2]))
    elif verb == ["bus"]:
        out = bus(s, save)
    elif verb == ["turnround"]:
        out = turnround(s, save)
    elif verb == ["poweron-arm"]:
        out = poweron_arm(s)
    elif verb == ["poweron-read"]:
        out = poweron_read(s, save)
    elif verb == ["analyse"] and len(argv) == 3:   # analyse bus|turnround|poweron FILE.npz: a saved capture again
        z = np.load(argv[2])
        v = {k: z[k] for k in z.files if k.startswith("CHAN")}
        out = {"bus": analyse_bus, "turnround": analyse_turnround, "poweron": analyse_poweron}[argv[1]](v, float(z["dt"]))
    else:
        out = {"error": "scope.py --host ADDR freq CHAN HZ | bus | turnround | poweron-arm | poweron-read [--save F.npz] | analyse KIND F.npz"}
    print(json.dumps(out))
    return 2 if "error" in out else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
