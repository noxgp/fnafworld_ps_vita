"""Rebuild vpk/data/fonts/NotoSansCJK*-subtitles.otf: Noto Sans CJK cut down to the characters
used by the game's Japanese, Korean and Chinese subtitles (embedded files in game.ccn).
usage: python tools/dev/cjk_subset.py game.ccn NotoSansCJK-Regular.ttc   (needs fonttools)"""
import os, struct, sys
from fontTools import subset
from fontTools.ttLib import TTFont

sys.path.insert(0, os.path.join(os.path.dirname(__file__), '..'))
from ccn import R, chunks

def embedded(path):
    d = open(path, 'rb').read()
    for cid, fl, sz, p in chunks(R(d, 16)):
        if cid != 0x2238: continue
        n = struct.unpack_from('<I', d, p)[0]; p += 4
        for _ in range(n):
            L = struct.unpack_from('<H', d, p)[0]; p += 2
            name = d[p:p + L * 2].decode('utf-16le').split('\\')[-1]; p += L * 2
            s = struct.unpack_from('<I', d, p)[0]; p += 4
            yield name, d[p:p + s]; p += s

ccn, ttc = sys.argv[1], sys.argv[2]
files = dict(embedded(ccn))
out = os.path.join(os.path.dirname(__file__), '..', '..', 'vpk', 'data', 'fonts')
for lang, num, tag in (('ja-JP', 0, 'JP'), ('ko-KR', 1, 'KR'), ('zh-CHS', 2, 'SC')):
    cps = set(range(0x20, 0x7F)) | set(range(0x3000, 0x3040)) | set(range(0xFF01, 0xFF5F))
    if tag == 'JP': cps |= set(range(0x3040, 0x3100))
    for n, data in files.items():
        if n.startswith('subtitles_' + lang + '_'):
            cps |= {ord(c) for c in data.decode('utf-8', 'ignore') if ord(c) >= 0x80}
    font = TTFont(ttc, fontNumber=num)
    o = subset.Options(); o.layout_features = []; o.hinting = False; o.desubroutinize = True; o.name_IDs = ['*']; o.notdef_outline = True
    s = subset.Subsetter(o); s.populate(unicodes=sorted(cps)); s.subset(font)
    dst = os.path.join(out, 'NotoSansCJK%s-subtitles.otf' % tag)
    font.save(dst)
    print(dst, len(cps), 'chars', os.path.getsize(dst), 'bytes')
