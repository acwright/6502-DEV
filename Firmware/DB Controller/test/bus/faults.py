#!/usr/bin/env python3
"""Each rule the model checks, broken on purpose in a copy of lib/bus: the
tests must fail, and say why. Run by run.sh; needs nothing but a C++ compiler.

Each fault is one edit to the pin code, and the words the failure must show.
"""
import os, shutil, subprocess, sys
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..', '..'))
LIB = os.path.join(ROOT, 'lib')
BUILD = os.path.join(HERE, 'build', 'faults')

FAULTS = [
    # (what, file, old text, new text, what the failure must say)
    ("the data pins out before RWB is low, on a write", 'BusPins.cpp',
     "    put(address, false, false, data, resb);          // RWB low and the byte in the register...\n    if (!dataOut) {",
     "    if (!dataOut) {\n      gdir[BUS_GPIO6] |= DEV_DATA_MASK; busWriteGDIR(BUS_GPIO6, gdir[BUS_GPIO6]); dataOut = true;\n    }\n    put(address, false, false, data, resb);\n    if (!dataOut) {",
     "FIGHT broken"),
    ("RWB high before the data pins are in, on a read", 'BusPins.cpp',
     "    dataPinsIn();                                    // in before RWB may rise\n    put(address, true, (ctrl & W65C02_SYNC) != 0, 0, resb);",
     "    put(address, true, (ctrl & W65C02_SYNC) != 0, 0, resb);\n    dataPinsIn();",
     "FIGHT broken"),
    ("the address out before PHI2 has fallen", 'BusRunner.cpp',
     "      busWaitUntil(s + BUS_ADDR_AT);\n      pins.putAccess(", "      busWaitUntil(s - 150);\n      pins.putAccess(",
     "HIGH broken"),
    ("no hold after PHI2 falls", 'timing.h', "#define BUS_ADDR_AT 40u", "#define BUS_ADDR_AT 2u", "HOLD broken"),
    ("the address out too late for its period", 'timing.h',
     "return period / 2 - BUS_PUT_MAX - BUS_SETUP; }", "return period / 2 - 10u; }", "SETUP broken"),
    ("a read's byte taken before the card drives it", 'timing.h',
     "return period - 50u; }", "return period / 2 + 20u; }", "LATCH broken"),
    ("a read's byte taken after PHI2 falls", 'timing.h',
     "return period - 50u; }", "return period + 20u; }", "LATCH broken"),
    ("the bus never put idle", 'BusPins.cpp',
     "  dataPinsIn();\n  put(0xFFFF, true, false, 0, resbHigh());", "  dataPinsIn();", "IDLE broken"),
    ("a late cycle cut short, not moved", 'BusRunner.cpp',
     "      if (-ahead > (int32_t)addrBy) {", "      if (false) {", "HIGH broken"),
    ("a cycle moved that wasn't late", 'BusRunner.cpp',
     "      if (-ahead > (int32_t)addrBy) {", "      if (-ahead > (int32_t)addrBy - 400) {", "MOVE broken"),
    ("a cycle moved further than it needed", 'BusRunner.cpp',
     "        const uint32_t skip = ((uint32_t)(-until(s) - (int32_t)addrBy) + P - 1) / P;",
     "        const uint32_t skip = ((uint32_t)(-until(s) - (int32_t)addrBy) + P - 1) / P + 1;", "MOVE broken"),
    ("a line driven before RESB", 'BusPins.cpp',
     "  // RESB first: its pin floats until now, and nothing must run before it is low.\n  gdir[BUS_GPIO6] = DEV_RESB_MASK;\n  busWriteGDIR(BUS_GPIO6, gdir[BUS_GPIO6]);\n",
     "  gdir[BUS_GPIO7] = DEV_PHI2_MASK;\n  busWriteGDIR(BUS_GPIO7, gdir[BUS_GPIO7]);\n  gdir[BUS_GPIO6] = DEV_RESB_MASK;\n  busWriteGDIR(BUS_GPIO6, gdir[BUS_GPIO6]);\n",
     "RESB broken"),
    ("RESB high at power-on", 'BusPins.cpp',
     "  dr[BUS_GPIO7] |= DEV_RWB_MASK;\n", "  dr[BUS_GPIO7] |= DEV_RWB_MASK;\n  dr[BUS_GPIO6] |= DEV_RESB_MASK;\n", "RESB broken"),
    ("the core further ahead than the lead", 'BusRunner.cpp',
     "    if (lead > (int32_t)BUS_LEAD) return", "    if (lead > (int32_t)(BUS_LEAD * 3)) return", "PERIOD broken"),
    ("PHI2 stopped a period late", 'BusRunner.cpp',
     "      const uint32_t s = start(B);\n      if (until(s + BUS_ADDR_AT)", "      const uint32_t s = start(B + 1);\n      if (until(s + BUS_ADDR_AT)",
     "PERIOD broken"),
    ("RDY not given to the core", 'BusRunner.cpp', "(rdy ? W65C02_RDY : 0)", "W65C02_RDY", "RDY broken"),
    ("a held access put idle between its periods", 'BusRunner.cpp',
     "      const bool idleFirst = !held && until(idleBy) < (int32_t)endBudget;", "      const bool idleFirst = until(idleBy) < (int32_t)endBudget + 1000;",
     "RDY broken"),
    ("the idle put out before PHI2 falls", 'BusRunner.cpp',
     "      const bool idleFirst = !held && until(idleBy) < (int32_t)endBudget;\n      if (idleFirst) {\n        busWaitUntil(idleAt);",
     "      const bool idleFirst = !held;\n      if (idleFirst) {", "WRITE broken"),
    ("an NMI edge not latched", 'BusPins.cpp', "(busNmiEdge() ? 0 : W65C02_NMIB)", "W65C02_NMIB", "NMIs and"),
    ("IRQB not passed on", 'BusPins.cpp', "((p9 & DEV_IRQB_MASK) ? W65C02_IRQB : 0)", "((p9 | DEV_IRQB_MASK) ? W65C02_IRQB : 0)", "NMIs and"),
    ("a batch that never gives loop() its turn", 'BusRunner.cpp',
     "    if ((uint32_t)(busNow() - entered) > BUS_BATCH_MAX) {", "    if (false && entered) {", "held the CPU"),
    ("a slow clock waited for in the batch", 'timing.h',
     "#define BUS_WAIT_MAX 1200u", "#define BUS_WAIT_MAX 700000000u", "held the CPU"),
    ("two address lines swapped in the pin map", 'devboard.h',
     "  {BUS_GPIO6, 3},  {BUS_GPIO9, 4},", "  {BUS_GPIO9, 4},  {BUS_GPIO6, 3},", "CLAIM broken"),
    ("the data lines one bit off", 'devboard.h', "#define DEV_DATA_SHIFT 16", "#define DEV_DATA_SHIFT 17", "FAIL"),
    ("no catch-up for a core far behind", 'BusRunner.cpp',
     "    if (lead < -(int32_t)BUS_BEHIND_MAX) {", "    if (lead < INT32_MIN + 1) {", "can't have caught up"),
    ("the end of a cycle not learned", 'BusRunner.cpp',
     "endBudget = took + took / 4;", "endBudget = BUS_END_MAX;", "the model found faults"),
]

COMMON = [
    'devsim/board/DevBoard.cpp', 'devsim/cards/SID.cpp', 'lib/machine/machine.cpp', 'lib/machine/cart/Cart.cpp',
    'lib/machine/cards/GPIOCard.cpp', 'lib/machine/cards/RAMCard.cpp', 'lib/machine/cards/RTCCard.cpp',
    'lib/machine/cards/SerialCard.cpp', 'lib/machine/cards/StorageCard.cpp',
    'lib/machine/cards/gpio/GPIOJoystickAttachment.cpp', 'lib/machine/cards/gpio/GPIOKeyboardEncoderAttachment.cpp',
    'lib/machine/cards/gpio/GPIOKeyboardMatrixAttachment.cpp',
]
CXX = ['c++', '-std=c++17', '-O2', '-Wall', '-Wextra', '-Wpedantic', '-Werror',
       '-I', os.path.join(LIB, 'machine', 'cards'), '-I', os.path.join(LIB, 'machine', 'cards', 'gpio')]


def build_common():
    out = os.path.join(BUILD, 'common')
    os.makedirs(out, exist_ok=True)
    objects = []
    jobs = []
    for src in COMMON:
        obj = os.path.join(out, src.replace('/', '_') + '.o')
        objects.append(obj)
        jobs.append(subprocess.Popen(CXX + ['-c', os.path.join(ROOT, src), '-o', obj]))
    for c in ['lib/w65c02/w65c02.c', 'lib/hal/mac/hal_mac.c']:
        obj = os.path.join(out, c.replace('/', '_') + '.o')
        objects.append(obj)
        jobs.append(subprocess.Popen(['cc', '-std=c99', '-O2', '-Wall', '-Wextra', '-Wpedantic', '-Werror', '-c',
                                      os.path.join(ROOT, c), '-o', obj]))
    if any(j.wait() for j in jobs):
        sys.exit('faults: the common sources did not build')
    return objects


def mutant(index, fault, common):
    what, name, old, new, expect = fault
    work = os.path.join(BUILD, str(index))
    bus = os.path.join(work, 'lib', 'bus')
    shutil.rmtree(work, ignore_errors=True)
    shutil.copytree(os.path.join(LIB, 'bus'), bus)
    for sibling in ('machine', 'w65c02', 'hal'):
        os.symlink(os.path.join(LIB, sibling), os.path.join(work, 'lib', sibling))
    path = os.path.join(bus, name)
    text = open(path).read()
    if text.count(old) != 1:
        return f"the edit doesn't apply to {name} (found {text.count(old)} times)"
    open(path, 'w').write(text.replace(old, new))
    binary = os.path.join(work, 'bus-test')
    build = subprocess.run(CXX + ['-include', os.path.join(bus, 'BusRunner.h'), os.path.join(HERE, 'bus.cpp'),
                                  os.path.join(bus, 'BusPins.cpp'), os.path.join(bus, 'BusRunner.cpp'),
                                  os.path.join(bus, 'mac', 'bus_hw_mac.cpp')] + common + ['-o', binary],
                           capture_output=True, text=True)
    if build.returncode:
        return 'it did not build:\n' + build.stderr[-600:]
    try:
        run = subprocess.run([binary], capture_output=True, text=True, timeout=120)
    except subprocess.TimeoutExpired:
        return 'the tests ran for two minutes without ending'
    if run.returncode == 0:
        return 'the tests passed'
    if expect not in run.stdout:
        return f'the tests failed, but not with "{expect}":\n' + run.stdout[-800:]
    return None


def main():
    common = build_common()
    missed = 0
    print(f'{len(FAULTS)} faults put in on purpose:')
    with ThreadPoolExecutor(max_workers=os.cpu_count() or 4) as pool:
        problems = list(pool.map(lambda i: mutant(i, FAULTS[i], common), range(len(FAULTS))))
    for fault, problem in zip(FAULTS, problems):
        if problem:
            missed += 1
            print(f'  NOT CAUGHT: {fault[0]}: {problem}')
        else:
            print(f'  caught: {fault[0]} ({fault[4]})')
    if missed:
        sys.exit(f'{missed} of {len(FAULTS)} faults were not caught')
    print(f'All {len(FAULTS)} caught.')


if __name__ == '__main__':
    main()
