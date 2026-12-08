#!/usr/bin/env python3
"""Each rule of the network's server and parser, broken on purpose in a copy of
lib/net: the tests must fail, and say why. Run by run.sh; needs nothing but a C
and a C++ compiler.

Each fault is one edit, and words the failure must show.
"""
import os, shutil, subprocess, sys
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..', '..'))
LIB = os.path.join(ROOT, 'lib')
BUILD = os.path.join(HERE, 'build', 'faults')

FAULTS = [
    # (what, file, old text, new text, what the failure must say)
    ("the head never limited", 'http.c',
     '  if (++r->head_bytes > HTTP_HEADERS_MAX) return fail(r, 431, "The headers are too long.");', '  ++r->head_bytes;',
     "FAIL: bad request"),
    ("a body longer than its buffer taken", 'http.c',
     "  if (r->content_length > HTTP_BODY_MAX) return fail(r, 413,", "  if (false) return fail(r, 413,", "past a buffer"),
    ("a request taken a byte early", 'http.c',
     "    if (r->body_length < r->content_length) return HTTP_MORE;",
     "    if (r->body_length + 1 < r->content_length) return HTTP_MORE;", "ended"),
    ("a carriage return alone taken as a line end", 'http.c',
     "    if (byte != '\\n') return fail(r, 400, \"A carriage return without a line feed.\");",
     "    if (byte != '\\n') return lineEnd(r);", "FAIL: bad request"),
    ("Content-Length taken without its digits checked", 'http.c',
     "      if (*d < '0' || *d > '9') return fail(r, 400, \"Content-Length isn't a number.\");",
     "      if (*d < '0' || *d > '9') break;", "FAIL: bad request"),
    ("a second line in the body taken", 'http.c',
     "    if (c == '\\r' || c == '\\n' || c == 0) {", "    if (c == 0) {", "FAIL: body"),
    ("no time limit on a request", 'NetServer.cpp', "    if (now - since > requestMs) drop();", "    if (now == 0 && since > requestMs) drop();",
     "slow client"),
    ("no time limit on writing an answer", 'NetServer.cpp', "  if (now - since > writeMs) drop();\n", "", "stalled answer"),
    ("a closing connection never closed", 'NetServer.cpp',
     "  if (got < 0 || now - closingSince > lingerMs) {", "  if (got < -1 && now == closingSince) {", "connections left open"),
    ("an answer sent before the command has given it", 'NetServer.cpp', "    if (agent.answering()) return;\n", "",
     "\"stop\" answered"),
    ("a renewal counted but never sent", 'NetServer.cpp',
     "    if (begun && state.address != 0 && hal_net_renew()) state.renewals++;",
     "    if (begun && state.address != 0) state.renewals++;", "the renewal was never answered"),
    ("the server's answer to a renewal never read", 'NetServer.cpp',
     "  state.renewed = begun ? hal_net_renewed() : state.renewed;\n", "", "the renewal was never answered"),
    ("a renewal sent again on every pass", 'NetServer.cpp', "    cmd.renewWanted = false;\n", "", "after the renewal"),
    ("a command run while another port's is going", 'NetServer.cpp',
     "    if (!agent.ready()) return;   // another port's command is still settling\n", "",
     "a network step behind the agent port's"),
    ("still listening with the network off", 'NetServer.cpp',
     "    hal_net_unlisten();\n    state.listening = false;", "    state.listening = false;", "still listening"),
    ("no 100 Continue", 'NetServer.cpp',
     "    if (request.expect_continue && request.body_started && !continued) {", "    if (false) {", "100 Continue"),
    ("a dropped connection not counted", 'NetServer.cpp', "  state.dropped++;\n", "", "wasn't counted"),
    ("a half request kept when the network goes off", 'NetServer.cpp', "    if (conn >= 0) drop();\n", "",
     "a half request survived"),
]

SANITIZE = ['-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-g']
CC = ['cc', '-std=c99', '-O1', '-Wall', '-Wextra', '-Wpedantic', '-Werror'] + SANITIZE
CXX = ['c++', '-std=c++17', '-O1', '-Wall', '-Wextra', '-Wpedantic', '-Werror', '-DDBC_NET'] + SANITIZE + \
      ['-I', os.path.join(LIB, 'machine', 'cards'), '-I', os.path.join(LIB, 'machine', 'cards', 'gpio')]
COMMON = [
    'devsim/board/DevBoard.cpp', 'lib/control/Agent.cpp', 'lib/control/Commands.cpp', 'lib/control/Control.cpp',
    'lib/control/Firmware.cpp', 'lib/control/Menu.cpp', 'lib/control/Settings.cpp', 'lib/control/Xmodem.cpp',
    'lib/bus/BusPins.cpp', 'lib/bus/BusRunner.cpp', 'lib/bus/mac/bus_hw_mac.cpp',
    'lib/machine/machine.cpp', 'lib/machine/cart/Cart.cpp', 'lib/machine/cards/GPIOCard.cpp',
    'lib/machine/cards/RAMCard.cpp', 'lib/machine/cards/RTCCard.cpp', 'lib/machine/cards/SerialCard.cpp',
    'lib/machine/cards/StorageCard.cpp', 'lib/machine/cards/gpio/GPIOJoystickAttachment.cpp',
    'lib/machine/cards/gpio/GPIOKeyboardEncoderAttachment.cpp', 'lib/machine/cards/gpio/GPIOKeyboardMatrixAttachment.cpp',
]


def build_common():
    out = os.path.join(BUILD, 'common')
    os.makedirs(out, exist_ok=True)
    objects, jobs = [], []
    for src in COMMON + ['lib/w65c02/w65c02.c', 'lib/hal/mac/hal_mac.c', 'lib/net/page.c']:
        obj = os.path.join(out, src.replace('/', '_') + '.o')
        objects.append(obj)
        compiler = CC if src.endswith('.c') else CXX
        jobs.append(subprocess.Popen(compiler + ['-c', os.path.join(ROOT, src), '-o', obj]))
    if any(j.wait() for j in jobs):
        sys.exit('faults: the common sources did not build')
    return objects


def run(binary):
    try:
        r = subprocess.run([binary], capture_output=True, text=True, timeout=120)
    except subprocess.TimeoutExpired:
        return None, 'the tests ran for two minutes without ending'
    return r.returncode, r.stdout + r.stderr


def mutant(index, fault, common):
    what, name, old, new, expect = fault
    work = os.path.join(BUILD, str(index))
    net = os.path.join(work, 'lib', 'net')
    shutil.rmtree(work, ignore_errors=True)
    shutil.copytree(os.path.join(LIB, 'net'), net)
    for sibling in ('control', 'hal', 'machine', 'bus', 'w65c02'):
        os.symlink(os.path.join(LIB, sibling), os.path.join(work, 'lib', sibling))
    path = os.path.join(net, name)
    text = open(path).read()
    if text.count(old) != 1:
        return f"the edit doesn't apply to {name} (found {text.count(old)} times)"
    open(path, 'w').write(text.replace(old, new))

    http_o = os.path.join(work, 'http.o')
    steps = [CC + ['-c', os.path.join(net, 'http.c'), '-o', http_o],
             CC + [os.path.join(HERE, 'http_test.c'), http_o, '-o', os.path.join(work, 'http')],
             CXX + [os.path.join(HERE, 'server.cpp'), os.path.join(net, 'NetServer.cpp'), http_o] + common +
             ['-o', os.path.join(work, 'server')]]
    for step in steps:
        build = subprocess.run(step, capture_output=True, text=True)
        if build.returncode:
            return 'it did not build:\n' + build.stderr[-600:]
    output = ''
    failed = False
    for binary in ('http', 'server'):
        code, out = run(os.path.join(work, binary))
        if code is None:
            return out
        output += out
        failed = failed or code != 0
    if not failed:
        return 'the tests passed'
    if expect not in output:
        return f'the tests failed, but not with "{expect}":\n' + output[-800:]
    return None


def main():
    common = build_common()
    print(f'{len(FAULTS)} faults put in on purpose:')
    with ThreadPoolExecutor(max_workers=min(8, os.cpu_count() or 4)) as pool:
        problems = list(pool.map(lambda i: mutant(i, FAULTS[i], common), range(len(FAULTS))))
    missed = 0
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
