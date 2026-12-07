"""A small SCPI client for the Rigol DS1000Z, over USB (USB-TMC) or raw TCP (port 5555).

    from rigol import Scope
    s = Scope()                       # USB if the scope is on USB, else TCP to RIGOL_HOST
    s = Scope(usb=True)               # USB only
    s = Scope(host="192.168.0.163")   # TCP only
    s.q("*IDN?")                      # a query's reply, as text
    volts, dt = s.wave("CHAN1")       # the screen's waveform, in volts, and the time step
    data = s.block(":WAV:DATA?")      # any binary block's bytes, e.g. the raw memory

USB needs pyusb and libusb: `~/.venvs/scope/bin/python` has them. The DS1000Z sends a
long reply in pieces of 500 bytes, each with its own USB-TMC header, and ends a piece
that fills its last 64-byte packet with a zero-length packet. PyVISA's and
python-usbtmc's USB clients don't expect that packet and stall the endpoint; this one
skips it. A raw read is limited to the memory depth in use (:ACQ:MDEP?) and to
250,000 bytes a request (:WAV:STAR and :WAV:STOP).

**Over USB, trust queries, the screen's waveform and the triggers, not a long raw
read.** On 2026-12-07 a 1.2M-point raw read of PHI2 over USB came back with short
runs of samples repeated or shifted (edges 24 ns out, a ring repeated), which the
scope's own pulse-width trigger showed were not on the signal; the same capture
read over TCP was clean. Read deep memory over the network.
"""
import os, socket, struct, time

VENDOR, PRODUCT = 0x1AB1, 0x04CE


class _Usb:
    def __init__(self, timeout):
        import usb.core, usb.util
        d = usb.core.find(idVendor=VENDOR, idProduct=PRODUCT)
        if d is None:
            raise OSError("no Rigol DS1000Z on USB")
        d.reset()                      # clears an endpoint a killed reader left stalled
        time.sleep(0.5)
        d.set_configuration()
        intf = d.get_active_configuration()[(0, 0)]
        bulk = [e for e in intf if usb.util.endpoint_type(e.bmAttributes) == usb.util.ENDPOINT_TYPE_BULK]
        self.out = next(e for e in bulk if usb.util.endpoint_direction(e.bEndpointAddress) == usb.util.ENDPOINT_OUT)
        self.inp = next(e for e in bulk if usb.util.endpoint_direction(e.bEndpointAddress) == usb.util.ENDPOINT_IN)
        self.ms = int(timeout * 1000)
        self.tag = 0

    def _next(self):
        self.tag = self.tag % 255 + 1
        return self.tag

    def send(self, data):
        t = self._next()
        head = struct.pack("<BBBxIBxxx", 1, t, ~t & 0xFF, len(data), 1)
        self.out.write(head + data + b"\0" * (-len(data) % 4), timeout=self.ms)

    def reply(self):
        out = b""
        while True:
            t = self._next()
            self.out.write(struct.pack("<BBBxIBxxx", 2, t, ~t & 0xFF, 1 << 20, 0), timeout=self.ms)
            buf = b""
            while not buf:
                buf = bytes(self.inp.read(65536, timeout=self.ms))
            msg, tag, _, size, attr = struct.unpack_from("<BBBxIBxxx", buf)
            if msg != 2 or tag != t:
                raise OSError(f"USB-TMC reply out of step: message {msg}, tag {tag}, wanted {t}")
            data = buf[12:]
            while len(data) < size:
                data += bytes(self.inp.read(65536, timeout=self.ms))
            out += data[:size]
            if attr & 1:
                return out


class _Tcp:
    def __init__(self, host, port, timeout):
        self.s = socket.create_connection((host, port), timeout=timeout)

    def send(self, data):
        self.s.sendall(data)
        time.sleep(0.05)

    def _exact(self, n):
        b = b""
        while len(b) < n:
            b += self.s.recv(min(65536, n - len(b)))
        return b

    def reply(self):
        first = self._exact(1)
        if first == b"#":
            nd = int(self._exact(1))
            n = int(self._exact(nd))
            return b"#" + str(nd).encode() + str(n).zfill(nd).encode() + self._exact(n + 1)
        data = first
        while not data.endswith(b"\n"):
            data += self.s.recv(4096)
        return data


class Scope:
    def __init__(self, host=None, port=5555, timeout=5, usb=None):
        if usb or (usb is None and host is None and _on_usb()):
            self.link = _Usb(timeout)
        else:
            self.link = _Tcp(host or os.environ.get("RIGOL_HOST", "192.168.0.163"), port, timeout)

    def w(self, cmd):
        self.link.send((cmd + "\n").encode())

    def q(self, cmd):
        self.w(cmd)
        return self.link.reply().decode(errors="replace").strip()

    def qf(self, cmd):
        v = float(self.q(cmd))
        return None if abs(v) > 9e37 else v

    def block(self, cmd):
        """A query whose reply is an IEEE 488.2 block (#9000001200...): its bytes."""
        self.w(cmd)
        r = self.link.reply()
        if r[:1] != b"#":
            raise OSError(f"{cmd} gave no block: {r[:40]!r}")
        nd = int(r[1:2])
        n = int(r[2:2 + nd])
        return r[2 + nd:2 + nd + n]

    def wave(self, src):
        """The screen's waveform of src, in volts, and the time step."""
        self.w(f":WAV:SOUR {src}"); self.w(":WAV:MODE NORM"); self.w(":WAV:FORM BYTE")
        pre = [float(x) for x in self.q(":WAV:PRE?").split(",")]
        xinc, yinc, yorig, yref = pre[4], pre[7], pre[8], pre[9]
        return [(b - yorig - yref) * yinc for b in self.block(":WAV:DATA?")], xinc


def _on_usb():
    try:
        import usb.core
        return usb.core.find(idVendor=VENDOR, idProduct=PRODUCT) is not None
    except Exception:
        return False


if __name__ == "__main__":
    s = Scope()
    print(type(s.link).__name__.strip("_"), s.q("*IDN?"))
    v, dt = s.wave("CHAN1")
    print(f"CHAN1: {len(v)} points, {dt * 1e9:g} ns apart, {min(v):.3f} to {max(v):.3f} V")
    print("errors:", s.q(":SYST:ERR?"))
