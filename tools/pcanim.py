"""Animation frames from the PC version of FNaF World (used by build_data.py --pc).

The Android data has fewer animation frames for several objects (enemies, your party and
challengers in battle, shopkeepers and a few more). This reads those animations out of the
PC .exe. Keep the result for yourself: it is made from the game's files.
"""
import struct, sys, zlib

import numpy as np

OBJECTS = ["target", "character", "character 2", "shopkeeper", "souldozer", "blizzard", "Active 15", "Active 17", "black 2"]


def ks(s):
    out = bytearray()
    for ch in s:
        c = ord(ch)
        if c & 0xFF: out.append(c & 0xFF)
        if (c >> 8) & 0xFF: out.append((c >> 8) & 0xFF)
    return bytes(out)


def rot(v): return ((v << 7) | (v >> 1)) & 0xFF


def make_table(strings, magic=99):
    data = bytearray(b"".join(ks(s) for s in strings)); n = len(data); data += bytes(256 - n)
    last = v = magic
    for i in range(n + 1):
        v = ((v << 7) + (v >> 1)) & 0xFF; data[i] ^= v; last = (last + data[i] * ((v & 1) + 2)) & 0xFF
    data[n + 1] = last
    buf = list(range(256)); h = magic; never = True; i2 = 0; key = 0; accum = magic
    for i in range(256):
        h = rot(h)
        if never: accum = ((accum + (2 if (h & 1) == 0 else 3)) * data[key]) & 0xFF
        if h == data[key]: h = rot(magic); key = 0; never = False
        i2 = (i2 + ((h ^ data[key]) + buf[i])) & 0xFF
        buf[i2], buf[i] = buf[i], buf[i2]
        key = (key + 1) & 0xFF
    return buf


def transform(table, chunk):
    t = list(table); i = i2 = 0; out = bytearray(chunk)
    for j in range(len(out)):
        i = (i + 1) & 0xFF; i2 = (i2 + t[i]) & 0xFF; t[i], t[i2] = t[i2], t[i]
        out[j] ^= t[(t[i] + t[i2]) & 0xFF]
    return bytes(out)


class Exe:
    def __init__(self, path):
        self.d = open(path, "rb").read(); d = self.d
        pe = struct.unpack_from("<I", d, 0x3C)[0]; ns = struct.unpack_from("<H", d, pe + 6)[0]
        opt = struct.unpack_from("<H", d, pe + 20)[0]; st = pe + 24 + opt
        end = max(sum(struct.unpack_from("<II", d, st + i * 40 + 16)) for i in range(ns))
        self.start = d.find(b"PAMU", end)
        if self.start < 0: raise SystemExit("This does not look like the PC FNaF World .exe (no game data found).")
        self.build = struct.unpack_from("<I", d, self.start + 12)[0]
        self.table = None

    def chunks(self):
        d = self.d; pos = self.start + 16
        while pos + 8 <= len(d):
            cid, fl, sz = struct.unpack_from("<HHI", d, pos); pos += 8
            yield cid, fl, pos, sz
            pos += sz
            if cid == 0x7F7F: break

    def body(self, fl, raw, cid=0):
        if fl == 0: return raw
        if fl == 1:
            cs = struct.unpack_from("<I", raw, 4)[0]; return zlib.decompress(raw[8:8 + cs])
        if fl == 3:
            enc = bytearray(raw[4:])
            if (cid & 1) and self.build > 284: enc[0] ^= (cid & 0xFF) ^ (cid >> 8)
            dec = transform(self.table, enc); cs = struct.unpack_from("<I", dec, 0)[0]
            return zlib.decompress(dec[4:4 + cs])
        raise ValueError("unsupported chunk flag %d" % fl)

    def setup_key(self):
        s = {}
        for cid, fl, off, sz in self.chunks():
            if cid in (0x2224, 0x223B, 0x222E):
                s[cid] = self.body(fl, self.d[off:off + sz]).decode("utf-16le", "replace").rstrip("\0")
        name, copy, ed = s.get(0x2224, ""), s.get(0x223B, ""), s.get(0x222E, "")
        self.table = make_table((name, copy, ed) if self.build > 284 else (ed, name, copy))

    def objects(self, wanted):
        """(name, properties) of every active object whose name is in wanted, in file order."""
        d = self.d; out = []
        for cid, fl, off, sz in self.chunks():
            if cid != 0x2229: continue
            p = off; n = struct.unpack_from("<i", d, p)[0]; p += 4
            for _ in range(n):
                o = {}
                while True:
                    c, f, s = struct.unpack_from("<HHI", d, p); p += 8
                    if c == 0x7F7F: break
                    o[c] = (f, d[p:p + s]); p += s
                if 0x4445 not in o or 0x4446 not in o: continue
                name = self.body(*o[0x4445]).decode("utf-16le", "replace").rstrip("\0")
                if name in wanted:
                    hdr = self.body(o[0x4444][0], o[0x4444][1], 0x4444)
                    if struct.unpack_from("<h", hdr, 2)[0] == 2: out.append((name, self.body(o[0x4446][0], o[0x4446][1], 0x4446)))
        return out

    def frame_objects(self, wanted):
        """{frame name: [(object name, type, properties)]} of the objects of the PC frames whose name is in wanted."""
        d = self.d; objs, out = {}, {}
        for cid, fl, off, sz in self.chunks():
            if cid == 0x2229:
                p = off; n = struct.unpack_from("<i", d, p)[0]; p += 4
                for _ in range(n):
                    o = {}
                    while True:
                        c, f, s = struct.unpack_from("<HHI", d, p); p += 8
                        if c == 0x7F7F: break
                        o[c] = (f, d[p:p + s]); p += s
                    if 0x4444 not in o: continue
                    h, typ = struct.unpack_from("<Hh", self.body(o[0x4444][0], o[0x4444][1], 0x4444), 0)
                    objs[h] = (typ, o)
            if cid != 0x3333: continue
            p, end, r = off, off + sz, {}
            while p + 8 <= end:
                c, f, s = struct.unpack_from("<HHI", d, p); p += 8
                if c == 0x7F7F: break
                if c in (0x3335, 0x3338): r[c] = (f, d[p:p + s])
                p += s
            if 0x3335 not in r or 0x3338 not in r: continue
            name = self.body(r[0x3335][0], r[0x3335][1], 0x3335).decode("utf-16le", "replace").rstrip("\0")
            if name in wanted: out[name] = self.body(r[0x3338][0], r[0x3338][1], 0x3338)
        for name, b in out.items():
            seen, L = set(), []
            for i in range(struct.unpack_from("<i", b, 0)[0]):
                h = struct.unpack_from("<H", b, 6 + i * 20)[0]
                if h in seen or h not in objs: continue
                seen.add(h); typ, o = objs[h]
                if 0x4445 not in o or 0x4446 not in o: continue
                L.append((self.body(*o[0x4445]).decode("utf-16le", "replace").rstrip("\0"), typ, self.body(o[0x4446][0], o[0x4446][1], 0x4446)))
            out[name] = L
        return out

    def image_index(self):
        idx = {}
        for cid, fl, off, sz in self.chunks():
            if cid == 0x6666:
                n = struct.unpack_from("<i", self.d, off)[0]; p = off + 4
                for _ in range(n):
                    h, ds, cs = struct.unpack_from("<III", self.d, p)
                    if self.build >= 284: h -= 1                # newer builds store handles one higher than objects refer to them
                    idx[h] = (p + 12, cs); p += 12 + cs
        return idx

    def sounds(self):
        """{handle: file bytes} of the PC version's sound bank."""
        d = self.d; out = {}
        for cid, fl, off, sz in self.chunks():
            if cid == 0x6668:
                n = struct.unpack_from("<i", d, off)[0]; p = off + 4
                for _ in range(n):
                    h, _, _, _, _, _, nl = struct.unpack_from("<IIIIIII", d, p); p += 28
                    cs = struct.unpack_from("<I", d, p)[0]; p += 4
                    out[h] = zlib.decompress(d[p:p + cs])[nl * 2:]; p += cs
        return out

    def frame_events(self, wanted):
        """{frame name: raw event data} of the PC frames whose name is in wanted (needs setup_key)."""
        out = {}
        for cid, fl, off, sz in self.chunks():
            if cid != 0x3333: continue
            p, end, r = off, off + sz, {}
            while p + 8 <= end:
                c, f, s = struct.unpack_from("<HHI", self.d, p); p += 8
                if c == 0x7F7F: break
                if c in (0x3335, 0x333D): r[c] = (f, self.d[p:p + s])
                p += s
            if 0x3335 not in r or 0x333D not in r: continue
            name = self.body(r[0x3335][0], r[0x3335][1], 0x3335).decode("utf-16le", "replace").rstrip("\0")
            if name in wanted: out[name] = self.body(r[0x333D][0], r[0x333D][1], 0x333D)
        return out

    def image_rgba(self, idx, h):
        """(w, h, hx, hy, ax, ay, RGBA bytes) of PC image h."""
        p, cs = idx[h]; r = zlib.decompress(self.d[p:p + cs])
        size, w, hh, mode, flags = struct.unpack_from("<IHHBB", r, 8)
        hx, hy, ax, ay = struct.unpack_from("<hhhh", r, 20); key = r[28:31]
        if mode != 4 or flags & ~0x10: raise ValueError("image %d: unsupported format mode=%d flags=%#x" % (h, mode, flags))
        px = np.frombuffer(r, np.uint8, offset=32)
        rgb_stride = w * 3 + (w % 2) * 3; a_stride = w + (4 - w % 4) % 4
        rgb = px[:rgb_stride * hh].reshape(hh, rgb_stride)[:, :w * 3].reshape(hh, w, 3)
        out = np.empty((hh, w, 4), np.uint8)
        out[:, :, 0] = rgb[:, :, 2]; out[:, :, 1] = rgb[:, :, 1]; out[:, :, 2] = rgb[:, :, 0]
        if flags & 0x10:
            out[:, :, 3] = px[rgb_stride * hh:rgb_stride * hh + a_stride * hh].reshape(hh, a_stride)[:, :w]
        else:
            k = np.frombuffer(key, np.uint8)
            out[:, :, 3] = np.where((rgb == k).all(axis=2), 0, 255)
        return w, hh, hx, hy, ax, ay, out


def dialogue(raw):
    """The texts an event list puts into string objects ("change text" actions with one plain string), in order."""
    from ccn import R, read_event
    r = R(raw, 0); out = []
    while r.p < len(raw):
        tag = r.bytes(4)
        if tag == b"ER>>": r.skip(40); r.skip(r.s16() * 4)
        elif tag in (b"ERes", b"ERop"): r.skip(4)
        elif tag == b"ERev":
            size = r.s32(); end = r.p + size
            while r.p < end:
                start = r.p; size = abs(r.s16()); nc, na = r.u8(), r.u8(); r.p = start + 16
                for _ in range(nc): read_event(r, True)
                out += texts([read_event(r, False) for _ in range(na)])
                r.p = start + size
        else: break
    return out


def texts(actions):
    out = []
    for a in actions:
        if a["code"] != (88 << 16 | 3) or not a["params"]: continue
        e = a["params"][0].get("exp", [])
        if len(e) == 2 and "s" in e[0]: out.append(e[0]["s"])
    return out


def read_anims(props):
    u16 = lambda p: struct.unpack_from("<H", props, p)[0]; s16 = lambda p: struct.unpack_from("<h", props, p)[0]
    ab = u16(4); na = u16(ab + 2); anims = []
    for a in range(na):
        o = s16(ab + 4 + a * 2)
        if not o: continue
        an = ab + o; dirs = []
        for k in range(32):
            do = s16(an + k * 2)
            if do:
                db = an + do; nf = u16(db + 6)
                dirs.append((k, props[db], props[db + 1], s16(db + 2), s16(db + 4), [u16(db + 8 + i * 2) for i in range(nf)]))
        if dirs: anims.append((a, dirs))
    return anims
