"""Make ps5/menu_font.h: the PS5 menu's letters as 8-bit pictures, from the Ubuntu font egui ships
(Ubuntu Font Licence, ps5/FONT-LICENCE.txt), a regular and a bold (drawn thicker) weight.

    python ps5/tools/make_font.py <Ubuntu-Light.ttf> [<fallback.ttf>]

The fallback supplies letters Ubuntu Light lacks (stars, the heart)."""
import sys
from PIL import Image, ImageDraw, ImageFont

SIZE = 64
CHARS = [chr(c) for c in range(32, 127)] + list("\u201c\u201d\u2018\u2019\u2026\u2039\u203a\u2605\u2606\u2665\u00e9\u00d7\u00b0\u2014\u2013")


def bitmap(font, ch, bold):
    left, top, right, bottom = font.getbbox(ch, stroke_width=bold)
    w, h = max(right - left, 1), max(bottom - top, 1)
    im = Image.new("L", (w, h), 0)
    ImageDraw.Draw(im).text((-left, -top), ch, font=font, fill=255, stroke_width=bold, stroke_fill=255)
    return im, left, top, font.getlength(ch) + 2 * bold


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
