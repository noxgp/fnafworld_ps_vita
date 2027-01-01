#!/usr/bin/env python3
"""Build the FNaF World PS Vita game data from your own Android APK.

usage:
    python tools/build_data.py fnaf-world.apk [--pc "FNaF World.exe"] [--out fnafworld_data] [--vpk FNaFWorld_Vita.vpk]

Writes <out>/game/ with:
    game.ccn      the game's application.ccn without its image bank
    images.pak    all images in GPU texture formats
    snd/sNNNN.ogg all sounds as Ogg Vorbis
    pcanim.map    with --pc: the PC version's extra animation frames (pictures go into images.pak)
    pctext.map    with --pc: the PC version's dialogue (8-bit Fredbear, endings)
    pcscene.map   with --pc: the PC version's intro and its last ending
    snd/pNNNN.ogg with --pc: full-length music and the sounds of those scenes

With --vpk, also writes <out>/FNaFWorld_Vita_full.vpk: the given VPK with the data inside
(installed to app0:data/). Keep that file for yourself: it contains the game's files.
"""
import argparse, glob, io, json, os, struct, subprocess, sys, tempfile, zipfile
from multiprocessing import Pool

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from imgdec import decode, iter_images   # noqa: E402
from ccn import read_ois                  # noqa: E402

SX, SY = 960 / 1024, 544 / 768   # images are stored at exactly the Vita's screen scale (set from the game's size in main)
KYSO = set()                     # jumpscare frames: stored at half that size


def chunks(d):
    p = 16
    while p + 8 <= len(d):
        cid, fl, sz = struct.unpack_from('<HHI', d, p)
        yield cid, p, sz
        p += 8 + sz
        if cid == 0x7F7F:
            break


def kyso_images(d, oi_pos):
    hs = set()
    for o in read_ois(d, oi_pos).values():
        if o['type'] != 44:
            continue
        ed = o['oc'].get('extdata', b'')
        if len(ed) < 26:
            continue
        p = 24
        n = struct.unpack_from('<h', ed, p)[0]
        p += 2
        for i in range(n):
            hs.add(struct.unpack_from('<h', ed, p + 2 * i)[0])
    return hs


def to_ogg(src, dst):
    """OGG files are copied as they are; WAV is encoded to Ogg Vorbis with soundfile (or ffmpeg if soundfile is missing)."""
    if src.endswith('.ogg'):
        with open(src, 'rb') as f, open(dst, 'wb') as g:
            g.write(f.read())
        return
    if src.endswith('.mp3'):
        try:   # pip install miniaudio soundfile (no ffmpeg needed)
            import miniaudio, soundfile as sf
            dec = miniaudio.decode_file(src, output_format=miniaudio.SampleFormat.FLOAT32)
            pcm = np.frombuffer(dec.samples, dtype=np.float32).reshape(-1, dec.nchannels)
            with sf.SoundFile(dst, 'w', dec.sample_rate, dec.nchannels, format='OGG', subtype='VORBIS') as f:
                for i in range(0, len(pcm), 32768):   # in blocks: one big write crashes some libsndfile builds
                    f.write(pcm[i:i + 32768])
        except ImportError:
            subprocess.run(['ffmpeg', '-v', 'error', '-y', '-i', src, '-c:a', 'libvorbis', '-q:a', '4', dst], check=True)
        return
    try:
        import soundfile as sf
        data, rate = sf.read(src, always_2d=True)
        with sf.SoundFile(dst, 'w', rate, data.shape[1], format='OGG', subtype='VORBIS') as f:
            for i in range(0, len(data), 32768):
                f.write(data[i:i + 32768])
    except ImportError:
        subprocess.run(['ffmpeg', '-v', 'error', '-y', '-i', src, '-c:a', 'libvorbis', '-q:a', '4', dst], check=True)


def align8(x):
    return (x + 7) & ~7


def conv(item):
    h, hdr, data, kyso = item
    fmt, _, w, hh, hx, hy, ax, ay = hdr
    if fmt == 'rgba':                       # a picture from the PC version, already decoded
        a = data
        has_alpha = bool((a[:, :, 3] < 255).any())
    else:
        a = decode(fmt, w, hh, data)
        has_alpha = fmt in (0, 1, 2) and bool((a[:, :, 3] < 255).any())
    k = 0.5 if kyso else 1.0
    tw = max(1, round(w * SX * k))
    th = max(1, round(hh * SY * k))
    if (tw, th) != (w, hh):
        im = Image.fromarray(a, 'RGBA')
        if has_alpha:
            im = im.convert('RGBa').resize((tw, th), Image.LANCZOS).convert('RGBA')
        else:
            im = im.resize((tw, th), Image.LANCZOS)
        a = np.asarray(im)
    stride = align8(tw)
    if not has_alpha:                       # RGB565
        tf = 3
        v = ((a[:, :, 0].astype(np.uint16) >> 3) << 11) | ((a[:, :, 1].astype(np.uint16) >> 2) << 5) | (a[:, :, 2].astype(np.uint16) >> 3)
        buf = np.zeros((th, stride), np.uint16)
        buf[:, :tw] = v
        blob = buf.astype('<u2').tobytes()
    elif False:                             # RGBA8888 (not used for FNaF World: too big)
        tf = 1
        buf = np.zeros((th, stride, 4), np.uint8)
        buf[:, :tw] = a
        blob = buf.tobytes()
    else:                                   # RGBA4444
        tf = 2
        bayer = np.array([[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]], np.float32) / 16.0 - 0.5
        dm = np.tile(bayer, (th // 4 + 1, tw // 4 + 1))[:th, :tw, None]
        q = np.clip(np.floor(a.astype(np.float32) * 15 / 255 + 0.5 + dm), 0, 15).astype(np.uint16)
        q[:, :, 3] = (a[:, :, 3].astype(np.uint16) * 15 + 127) // 255          # alpha without dither
        v = (q[:, :, 0] << 12) | (q[:, :, 1] << 8) | (q[:, :, 2] << 4) | q[:, :, 3]
        buf = np.zeros((th, stride), np.uint16)
        buf[:, :tw] = v
        blob = buf.astype('<u2').tobytes()
    return h, (tf, tw, th, w, hh, hx, hy, ax, ay, len(blob)), blob


def build_pak(d, img_pos, kyso, out, extra=()):
    nslots = struct.unpack_from('<H', d, img_pos)[0]
    items = [(h, hdr, data, h in kyso) for h, hdr, data in iter_images(d, img_pos)] + list(extra)
    with Pool() as p:
        res = p.map(conv, items, chunksize=8)
    entries = {h: e for h, e, b in res}
    n = max(nslots, max(entries) + 1)
    with open(out, 'wb') as f:
        f.write(b'F3PK' + struct.pack('<I', n))
        off = 8 + n * 28
        offs = {}
        for h, e, b in res:
            offs[h] = off
            off += len(b)
        for i in range(n):
            if i in entries:
                tf, tw, th, w, hh, hx, hy, ax, ay, sz = entries[i]
                f.write(struct.pack('<IIHHHHHhhhhH', offs[i], sz, tf, tw, th, w, hh, hx, hy, ax, ay, 0))
            else:
                f.write(bytes(28))
        for h, e, b in res:
            f.write(b)
    return len(entries), off


# sounds only the PC version has: the noise of the intro and two voice lines of the last ending; music of the glitched
# worlds, the bosses and Freddy in Space, its guns, voice lines of Foxy Fighters, noises of the Chipper scene
SCENE_SOUNDS = (150, 153, 286, 288, 95, 110, 113, 115, 117, 124, 160, 162, 163, 164, 165, 166, 174, 175, 176, 177, 178,
                179, 180, 181, 182, 183, 184, 185, 204, 206, 211, 212, 275)
RENUMBER = {123: 319}   # a different sound has this number in the Android version


def pc_music(exe_path, snd_dir):
    """The Android data cuts much of the music down to a few seconds (the shop theme is under 5 s): use the PC
    version's full tracks. Android sound s0125 is PC sound 126. They are saved as pNNNN.ogg next to the Android sNNNN.ogg
    (PC OPTIONS > PC MUSIC picks one), together with the sounds of the PC-only scenes, which the Android data lacks."""
    import io
    import pcanim
    import soundfile as sf

    def seconds(src):
        i = sf.info(src)
        return i.frames / i.samplerate

    n = 0
    for h, data in pcanim.Exe(exe_path).sounds().items():
        old_file = os.path.join(snd_dir, 's%04d.ogg' % (h - 1))
        dst = os.path.join(snd_dir, 'p%04d.ogg' % RENUMBER.get(h - 1, h - 1))
        scene = h - 1 in SCENE_SOUNDS or h - 1 in RENUMBER
        ext = {b'RIFF': '.wav', b'OggS': '.ogg'}.get(data[:4])
        if data[:3] == b'ID3' or (len(data) > 1 and data[0] == 0xFF and data[1] & 0xE0 == 0xE0):
            ext = '.mp3'
        if ext is None or not (scene or os.path.exists(old_file)):
            continue
        if not scene:
            try:
                old, new = seconds(old_file), seconds(io.BytesIO(data))
            except Exception:
                continue
            # long tracks only: short effects stay as they are in the Android version
            if new < 40 or old < 2.5 or new < old * 1.15:
                continue
        with tempfile.TemporaryDirectory() as tmp:
            src = os.path.join(tmp, 'pc' + ext)
            with open(src, 'wb') as f:
                f.write(data)
            to_ogg(src, dst)
        n += not scene
    return n


def pc_anims(exe_path, first):
    """Pictures and animation table from the PC .exe. Pictures get handles from `first` up.
    pcanim.map: "FWPM", u16 version 1, u16 objects; per object: u8 name length, name (UTF-8),
    u8 occurrence (n-th object of that name), u16 animations; per animation: u16 number, u8 directions;
    per direction: u8 dir, u8 min speed, u8 max speed, i16 repeat, i16 repeat frame, u16 frames, u32 handles."""
    import pcanim
    print('PC animations...')
    exe = pcanim.Exe(exe_path); exe.setup_key(); idx = exe.image_index()
    objs = exe.objects(set(pcanim.OBJECTS))
    if not objs:
        sys.exit('None of the animated objects were found in this .exe.')
    handles, extra = {}, []

    def image(h):
        if h not in handles:
            w, hh, hx, hy, ax, ay, rgba = exe.image_rgba(idx, h)
            handles[h] = first + len(handles)
            extra.append((handles[h], ('rgba', 0, w, hh, hx, hy, ax, ay), rgba, False))
        return handles[h]

    body, occ, skipped = bytearray(), {}, 0
    for name, props in objs:
        occ[name] = occ.get(name, -1) + 1
        anims = []
        for a, dirs in pcanim.read_anims(props):
            try:
                anims.append((a, [(k, mn, mx, rep, repf, [image(h) for h in fr]) for k, mn, mx, rep, repf, fr in dirs]))
            except (KeyError, ValueError):
                skipped += 1
        nb = name.encode('utf-8')
        body += struct.pack('<B', len(nb)) + nb + struct.pack('<BH', occ[name], len(anims))
        for a, dirs in anims:
            body += struct.pack('<HB', a, len(dirs))
            for k, mn, mx, rep, repf, fr in dirs:
                body += struct.pack('<BBBhhH', k, mn, mx, rep, repf, len(fr)) + struct.pack('<%dI' % len(fr), *fr)
    print('  %d objects, %d pictures%s' % (len(objs), len(extra), ', %d animations skipped' % skipped if skipped else ''))
    return extra, b'FWPM' + struct.pack('<HH', 1, len(objs)) + bytes(body), pc_scenes(exe, image)


# the scenes the Android version does not have (or replaced, the clock ending): PC frame -> {name in pcscene.map: (object, animation)}
SCENES = {
    'intro': {'line1': ('Active', 0), 'line2': ('Active', 12), 'line3': ('Active', 13), 'line4': ('Active', 14),
              'line5': ('Active', 15), 'box': ('black box', 0), 'dot': ('Active 2', 0)},
    'ending': {'top': ('Backdrop', None), 'bottom': ('Backdrop 3', None), 'side': ('Backdrop 2', None),
               'work': ('Active', 0), 'look': ('Active', 12), 'down': ('Active', 13), 'dark': ('Active 2', 0),
               'white': ('white', 0), 'eyes': ('Active 3', 0)},
    'room': {'exit': ('exit', 0)},
    'ending 4': {'line1': ('Active', 0), 'line2': ('Active', 12), 'line3': ('Active', 13), 'line4': ('Active', 14),
                 'line5': ('Active', 15)},
}
SCENE_NAME = {'ending 4': 'clock'}


def pc_scenes(exe, image):
    """pcscene.map: "FWPS", u16 version 1, u16 entries; per entry: u8 length + name, u8 kind;
    kind 0: u16 pictures, u32 handles; kind 1: u16 texts, each u16 length + UTF-8."""
    import pcanim
    used = exe.frame_objects(set(SCENES))
    body, n = bytearray(), 0

    def entry(name, kind):
        nonlocal n
        n += 1
        b = name.encode()
        body.extend(struct.pack('<B', len(b)) + b + struct.pack('<B', kind))

    for scene, want in SCENES.items():
        placed = {name: props for name, typ, props in used.get(scene, [])}
        for key, (obj, an) in want.items():
            props = placed.get(obj)
            if props is None:
                sys.exit('This .exe has no "%s" in its "%s" scene.' % (obj, scene))
            if an is None:
                frames = [struct.unpack_from('<H', props, 16)[0]]
            else:
                frames = [d[5] for a, d in ((a, d[0]) for a, d in pcanim.read_anims(props) if d) if a == an][0]
            entry(SCENE_NAME.get(scene, scene) + '.' + key, 0)
            body.extend(struct.pack('<H', len(frames)) + struct.pack('<%dI' % len(frames), *[image(h) for h in frames]))
    ev = exe.frame_events({'ending', 'room'})
    for scene in ('ending', 'room'):
        lines = pcanim.dialogue(ev[scene])
        while lines and not lines[0]:   # the first ones only clear the text
            lines.pop(0)
        entry(scene + '.text', 1)
        body.extend(struct.pack('<H', len(lines)))
        for t in lines:
            b = t.encode('utf-8')
            body.extend(struct.pack('<H', len(b)) + b)
    print('  4 scenes from the PC version')
    return b'FWPS' + struct.pack('<HH', 1, n) + bytes(body)


# 8-bit Fredbear's and the endings' dialogue: Android frame number (from 0) -> name of the PC frame
PC_TEXT = {20: 'ending 1', 21: 'ending 2', 26: 'cinematic'}


def pc_texts(exe_path):
    """pctext.map: "FWPT", u16 version 1, u16 frames; per frame: u8 Android frame, u16 texts, each u16 length + UTF-8."""
    import pcanim
    exe = pcanim.Exe(exe_path); exe.setup_key()
    ev = exe.frame_events(set(PC_TEXT.values()))
    body, n, frames = bytearray(), 0, 0
    for fr, name in sorted(PC_TEXT.items()):
        if name not in ev:
            continue
        t = pcanim.dialogue(ev[name]); n += len(t); frames += 1
        body += struct.pack('<BH', fr, len(t))
        for s in t:
            b = s.encode('utf-8'); body += struct.pack('<H', len(b)) + b
    print('  %d lines of dialogue from the PC version' % n)
    return b'FWPT' + struct.pack('<HH', 1, frames) + bytes(body)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('apk')
    ap.add_argument('--out', default='fnafworld_data')
    ap.add_argument('--vpk', help='engine VPK to combine with the data into an all-in-one VPK')
    ap.add_argument('--pc', help='your PC FNaF World .exe: adds its extra animation frames (enemies, party, shopkeepers)')
    args = ap.parse_args()

    z = zipfile.ZipFile(args.apk)
    d = z.read('res/raw/application.ccn')
    game = os.path.join(args.out, 'game')
    os.makedirs(os.path.join(game, 'snd'), exist_ok=True)

    oi_pos = img_pos = None
    for cid, p, sz in chunks(d):
        if cid == 0x2229:
            oi_pos = p + 8
        if cid == 0x6666:
            img_pos = p + 8
    if oi_pos is None or img_pos is None:
        sys.exit('application.ccn has an unexpected layout: is this the FNaF World Android APK?')

    global SX, SY
    for cid, p, sz in chunks(d):
        if cid == 0x2223:
            gw, gh = struct.unpack_from('<hh', d, p + 8 + 12); SX = SY = 1.0; break
    print('images...  (game %dx%d)' % (gw, gh))
    kyso = kyso_images(d, oi_pos)
    extra = []
    pcmap = os.path.join(game, 'pcanim.map')
    pctext = os.path.join(game, 'pctext.map')
    pcscene = os.path.join(game, 'pcscene.map')
    for old in [pcmap, pctext, pcscene] + glob.glob(os.path.join(game, 'snd', 'p*.ogg')):
        if os.path.exists(old):
            os.remove(old)
    if args.pc:
        extra, blob, scenes = pc_anims(args.pc, struct.unpack_from('<H', d, img_pos)[0])
        with open(pcmap, 'wb') as f:
            f.write(blob)
        with open(pctext, 'wb') as f:
            f.write(pc_texts(args.pc))
        with open(pcscene, 'wb') as f:
            f.write(scenes)
    n, size = build_pak(d, img_pos, kyso, os.path.join(game, 'images.pak'), extra)
    print('  %d images, %.0f MB' % (n, size / 1e6))

    print('game.ccn...')
    out = bytearray(d[:16])
    for cid, p, sz in chunks(d):
        if cid != 0x6666:
            out += d[p:p + 8 + sz]
    with open(os.path.join(game, 'game.ccn'), 'wb') as f:
        f.write(out)

    print('sounds...')
    names = sorted(x for x in z.namelist() if x.startswith('res/raw/s') and x[-4:] in ('.wav', '.ogg', '.mp3'))
    with tempfile.TemporaryDirectory() as tmp:
        for nm in names:
            base = os.path.basename(nm)[:-4]
            src = os.path.join(tmp, os.path.basename(nm))
            with open(src, 'wb') as f:
                f.write(z.read(nm))
            dst = os.path.join(game, 'snd', base + '.ogg')
            to_ogg(src, dst)
    print('  %d sounds' % len(names))
    if args.pc:
        print('  %d music tracks taken in full length from the PC version' % pc_music(args.pc, os.path.join(game, 'snd')))

    if args.vpk:
        full = os.path.join(args.out, 'FNaFWorld_Vita_full.vpk')
        print('all-in-one VPK...')
        with zipfile.ZipFile(args.vpk) as src, zipfile.ZipFile(full, 'w', zipfile.ZIP_DEFLATED) as dst:
            ours = set()
            for root, _, files in os.walk(game):
                for fn in files:
                    ours.add('data/' + os.path.relpath(os.path.join(root, fn), game).replace(os.sep, '/'))
            for it in src.infolist():
                if it.filename not in ours:
                    dst.writestr(it, src.read(it.filename))
            for root, _, files in os.walk(game):
                for fn in files:
                    p = os.path.join(root, fn)
                    dst.write(p, 'data/' + os.path.relpath(p, game).replace(os.sep, '/'))
        print('  ' + full)
    print('done: copy %s to ux0:data/fnafworld/game/' % game)


if __name__ == '__main__':
    main()
