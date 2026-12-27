"""Make ps5/menu_font.h: the PS5 menu's letters as 8-bit pictures, from the Ubuntu font egui ships
(Ubuntu Font Licence, ps5/FONT-LICENCE.txt), a regular and a bold (drawn thicker) weight.

    python ps5/tools/make_font.py <Ubuntu-Light.ttf> [<fallback.ttf>]

The fallback supplies letters Ubuntu Light lacks. The heart, the arrow and the stars are drawn here."""
import math
import sys
from PIL import Image, ImageDraw, ImageFont

SIZE = 64
CHARS = [chr(c) for c in range(32, 127)] + list("\u201c\u201d\u2018\u2019\u2026\u2039\u203a\u2605\u2606\u2665\u25b6\u2014\u2013")
CHARS += [chr(c) for c in range(0xA1, 0x180) if c != 0xAD]   # level names from all over Europe


def bitmap(font, ch, bold):
    left, top, right, bottom = font.getbbox(ch, stroke_width=bold)
    w, h = max(right - left, 1), max(bottom - top, 1)
    im = Image.new("L", (w, h), 0)
    ImageDraw.Draw(im).text((-left, -top), ch, font=font, fill=255, stroke_width=bold, stroke_fill=255)
    return im, left, top, font.getlength(ch) + 2 * bold


def drawn(ch):
    """the heart, the arrow and the stars, which neither font has"""
    big = Image.new("L", (400, 400), 0)
    d = ImageDraw.Draw(big)
    if ch == "\u2665":
        d.ellipse([10, 30, 210, 230], fill=255)
        d.ellipse([190, 30, 390, 230], fill=255)
        d.polygon([(34, 185), (366, 185), (200, 385)], fill=255)
    elif ch in "\u2605\u2606":
        def star(big_r, small_r):
            return [(200 + (small_r if i % 2 else big_r) * math.sin(math.pi * i / 5),
                     215 - (small_r if i % 2 else big_r) * math.cos(math.pi * i / 5)) for i in range(10)]
        d.polygon(star(200, 80), fill=255)
        if ch == "\u2606":
            d.polygon(star(135, 54), fill=0)
    else:
        d.polygon([(60, 30), (60, 370), (360, 200)], fill=255)
    return big.resize((42, 42), Image.LANCZOS), 3, 21, 48


def main():
    main_font = ImageFont.truetype(sys.argv[1], SIZE)
    spare = ImageFont.truetype(sys.argv[2], SIZE) if len(sys.argv) > 2 else None
    missing = bitmap(main_font, "\ue000", 0)[0].tobytes()
    ascent, descent = main_font.getmetrics()
    out = ["/* made by ps5/tools/make_font.py from the Ubuntu font (Ubuntu Font Licence, ps5/FONT-LICENCE.txt) */",
           "#pragma once", "#include <stdint.h>",
           f"#define MENU_FONT_SIZE {SIZE}", f"#define MENU_FONT_ASCENT {ascent}", f"#define MENU_FONT_DESCENT {descent}",
           "typedef struct { uint32_t code; int16_t left, top, w, h, advance; uint32_t at; } menu_glyph;"]
    for weight, bold in (("regular", 0), ("bold", 2)):
        pixels = bytearray()
        glyphs = []
        for ch in CHARS:
            font = main_font
            im, left, top, adv = bitmap(font, ch, bold)
            if ch != " " and im.tobytes() == missing and spare:
                font = spare
                im, left, top, adv = bitmap(font, ch, bold)
            if ch in "\u2665\u25b6\u2605\u2606":
                im, left, top, adv = drawn(ch)
            glyphs.append((ord(ch), left, top, im.width, im.height, round(adv), len(pixels)))
            pixels += im.tobytes()
        out.append(f"static const menu_glyph menu_font_{weight}[] = {{")
        out += [f"    {{ 0x{g[0]:x}, {g[1]}, {g[2]}, {g[3]}, {g[4]}, {g[5]}, {g[6]} }}," for g in glyphs]
        out.append("};")
        out.append(f"static const uint8_t menu_font_{weight}_px[{len(pixels)}] = {{")
        for i in range(0, len(pixels), 32):
            out.append("    " + ",".join(str(b) for b in pixels[i:i + 32]) + ",")
        out.append("};")
    sys.stdout.reconfigure(newline="\n")
    print("\n".join(out))


main()
