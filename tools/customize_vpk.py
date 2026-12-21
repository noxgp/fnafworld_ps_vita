#!/usr/bin/env python3
"""Put your own icon, LiveArea background and start button picture into FNaFWorld_Vita.vpk.

    pip3 install pillow
    python3 customize_vpk.py FNaFWorld_Vita.vpk icon.png background.png [startup.png]

Without startup.png, the start button (the picture you tap to start the game) is made from the background.

Writes <name>_custom.vpk next to the input. Any image format Pillow can open works;
the script resizes and converts to the 8-bit indexed PNGs the Vita requires."""
import io, sys, zipfile
from PIL import Image, ImageFilter

def indexed_png(im):
    out = io.BytesIO(); im.convert("RGB").quantize(256).save(out, "PNG"); return out.getvalue()

def cover(im, w, h):                       # fill the box, cropping the overflow from the centre
    im = im.convert("RGB"); s = max(w / im.width, h / im.height)
    im = im.resize((max(w, round(im.width * s)), max(h, round(im.height * s))), Image.LANCZOS)
    x, y = (im.width - w) // 2, (im.height - h) // 2
    return im.crop((x, y, x + w, y + h))

def fit_on_blur(im, w, h):                 # whole picture visible, edges filled with a blurred copy
    im = im.convert("RGB"); back = cover(im, w, h).filter(ImageFilter.GaussianBlur(18)).point(lambda v: v * 0.55)
    s = min(w / im.width, h / im.height); fg = im.resize((round(im.width * s), round(im.height * s)), Image.LANCZOS)
    back.paste(fg, ((w - fg.width) // 2, (h - fg.height) // 2)); return back

def main():
    if len(sys.argv) < 4: sys.exit(__doc__)
    vpk, icon, bg = sys.argv[1:4]
    repl = {"sce_sys/icon0.png": indexed_png(cover(Image.open(icon), 128, 128)),
            "sce_sys/livearea/contents/bg.png": indexed_png(fit_on_blur(Image.open(bg), 840, 500))}
    start = sys.argv[4] if len(sys.argv) > 4 else bg   # the LiveArea start button
    repl["sce_sys/livearea/contents/startup.png"] = indexed_png((cover if start != bg else fit_on_blur)(Image.open(start), 280, 158))
    out = vpk.rsplit(".", 1)[0] + "_custom.vpk"
    with zipfile.ZipFile(vpk) as zin, zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as zout:
        for item in zin.infolist(): zout.writestr(item, repl.get(item.filename, zin.read(item.filename)))
    print("wrote", out, "- replaced:", ", ".join(repl))

if __name__ == "__main__": main()
