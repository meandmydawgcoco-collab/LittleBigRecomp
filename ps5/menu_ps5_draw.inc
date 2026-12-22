/* src/port/menu.c's letters and buttons on the PS5 (included there in place of the GDI parts): letters
 * come from ps5/menu_font.h, and buttons are drawn as a DualSense's. */
#include "menu_font.h"

static const menu_glyph* find_glyph(int bold, uint32_t code)
{
    const menu_glyph* set = bold ? menu_font_bold : menu_font_regular;
    const int n = (int)(sizeof menu_font_regular / sizeof menu_font_regular[0]);
    if (code >= 32 && code < 127) return &set[code - 32];
    for (int i = 95; i < n; i++) if (set[i].code == code) return &set[i];
    return &set['?' - 32];
}

/* width in pixels of s at size (in 720ths) */
static float text_px(float size, int bold, const wchar_t* s)
{
    const float k = size * s_scale / (float)MENU_FONT_SIZE;
    float w = 0;
    for (; *s; s++) w += (float)find_glyph(bold, (uint32_t)*s)->advance * k;
    return w;
}

/* align: 0 left of x, 1 centred on it, 2 ending there; y is the middle. Returns the width. */
static float text(float x, float y, float size, int bold, int align, ink c, const wchar_t* s)
{
    const float k = size * s_scale / (float)MENU_FONT_SIZE;
    const uint8_t* atlas = bold ? menu_font_bold_px : menu_font_regular_px;
    const float wide = text_px(size, bold, s);
    float pen = x * s_scale - (align == 1 ? wide / 2 : align == 2 ? wide : 0);
    const float line_top = y * s_scale - (float)(MENU_FONT_ASCENT + MENU_FONT_DESCENT) * k / 2;
    for (; *s; s++) {
        const menu_glyph* g = find_glyph(bold, (uint32_t)*s);
        if (g->w > 1 && g->h > 1) {
            const float gx = pen + (float)g->left * k, gy = line_top + (float)g->top * k;
            const int x0 = (int)floorf(gx), y0 = (int)floorf(gy);
            const int x1 = (int)ceilf(gx + (float)g->w * k), y1 = (int)ceilf(gy + (float)g->h * k);
            const uint8_t* px = atlas + g->at;
            for (int py = y0; py < y1; py++)
                for (int qx = x0; qx < x1; qx++) {
                    /* the letter's picture at this pixel's middle, between its four nearest */
                    const float u = ((float)qx + 0.5f - gx) / k - 0.5f, v = ((float)py + 0.5f - gy) / k - 0.5f;
                    const int iu = (int)floorf(u), iv = (int)floorf(v);
                    const float fu = u - (float)iu, fv = v - (float)iv;
                    float a = 0;
                    for (int dy = 0; dy < 2; dy++)
                        for (int dx = 0; dx < 2; dx++) {
                            const int sx = iu + dx, sy = iv + dy;
                            if (sx < 0 || sy < 0 || sx >= g->w || sy >= g->h) continue;
                            a += (float)px[sy * g->w + sx] * (dx ? fu : 1 - fu) * (dy ? fv : 1 - fv);
                        }
                    if (a > 1.0f) blend(qx, py, c, a / 255.0f);
                }
        }
        pen += (float)g->advance * k;
    }
    return wide / s_scale;
}

/* ---- DualSense buttons ---- */

/* a line from (x0, y0) to (x1, y1), w thick, in 720ths */
static void seg(float x0, float y0, float x1, float y1, float w, ink c)
{
    x0 *= s_scale; y0 *= s_scale; x1 *= s_scale; y1 *= s_scale; w *= s_scale;
    const float dx = x1 - x0, dy = y1 - y0, len2 = dx * dx + dy * dy;
    const int left = (int)floorf(fminf(x0, x1) - w), right = (int)ceilf(fmaxf(x0, x1) + w);
    const int top = (int)floorf(fminf(y0, y1) - w), bottom = (int)ceilf(fmaxf(y0, y1) + w);
    for (int py = top; py <= bottom; py++)
        for (int px = left; px <= right; px++) {
            const float qx = (float)px + 0.5f - x0, qy = (float)py + 0.5f - y0;
            float t = len2 > 0 ? (qx * dx + qy * dy) / len2 : 0;
            t = t < 0 ? 0 : t > 1 ? 1 : t;
            const float ex = qx - t * dx, ey = qy - t * dy, d = sqrtf(ex * ex + ey * ey) - w / 2;
            if (d < 0.5f) blend(px, py, c, d < -0.5f ? 1.0f : 0.5f - d);
        }
}

static void ring(float cx, float cy, float r, float w, ink c)
{
    const float s = s_scale;
    for (int py = (int)((cy - r - w) * s); py <= (int)((cy + r + w) * s); py++)
        for (int px = (int)((cx - r - w) * s); px <= (int)((cx + r + w) * s); px++) {
            const float ex = (float)px + 0.5f - cx * s, ey = (float)py + 0.5f - cy * s;
            const float d = fabsf(sqrtf(ex * ex + ey * ey) - r * s) - w * s / 2;
            if (d < 0.5f) blend(px, py, c, d < -0.5f ? 1.0f : 0.5f - d);
        }
}

/* the PC's button names (settings.c, Xbox) as on a DualSense */
static const char* ps_name(const char* name)
{
    static const struct { const char* pc; const char* ps; } k[] = {
        { "LB", "L1" }, { "RB", "R1" }, { "LT", "L2" }, { "RT", "R2" }, { "Left stick press", "L3" },
        { "Right stick press", "R3" }, { "Menu", "Options" }, { "View", "Touch pad" } };
    for (size_t i = 0; i < sizeof k / sizeof k[0]; i++) if (!strcmp(name, k[i].pc)) return k[i].ps;
    return name;
}

static float glyph_width(const char* name)
{
    name = ps_name(name);
    return strlen(name) == 1 ? 24.0f : 18.0f + 8.6f * (float)strlen(name);
}

/* a button as it looks on a DualSense; returns its width */
static float glyph(float x, float y, const char* name)
{
    static const ink DS = { 0.16f, 0.15f, 0.15f, 1 }, CROSS_INK = { 0.49f, 0.70f, 0.91f, 1 },
                     CIRCLE_INK = { 1.00f, 0.42f, 0.42f, 1 }, SQUARE_INK = { 0.98f, 0.55f, 0.85f, 1 },
                     TRIANGLE_INK = { 0.30f, 0.86f, 0.66f, 1 };
    const char* ps = ps_name(name);
    const float wide = glyph_width(name);
    if (strlen(name) == 1 && strchr("ABXY", name[0])) {
        const float cx = x + 12, cy = y;
        box(x, y - 12, 24, 24, 12, (ink){ 0.93f, 0.91f, 0.88f, 1 });
        box(x + 1.5f, y - 10.5f, 21, 21, 10.5f, DS);
        switch (name[0]) {
        case 'A': seg(cx - 5, cy - 5, cx + 5, cy + 5, 2.2f, CROSS_INK); seg(cx - 5, cy + 5, cx + 5, cy - 5, 2.2f, CROSS_INK); break;
        case 'B': ring(cx, cy, 5.5f, 2.2f, CIRCLE_INK); break;
        case 'X':
            seg(cx - 5, cy - 5, cx + 5, cy - 5, 2.0f, SQUARE_INK); seg(cx + 5, cy - 5, cx + 5, cy + 5, 2.0f, SQUARE_INK);
            seg(cx + 5, cy + 5, cx - 5, cy + 5, 2.0f, SQUARE_INK); seg(cx - 5, cy + 5, cx - 5, cy - 5, 2.0f, SQUARE_INK);
            break;
        default:
            seg(cx, cy - 6, cx + 6, cy + 4.5f, 2.0f, TRIANGLE_INK); seg(cx + 6, cy + 4.5f, cx - 6, cy + 4.5f, 2.0f, TRIANGLE_INK);
            seg(cx - 6, cy + 4.5f, cx, cy - 6, 2.0f, TRIANGLE_INK);
        }
        return wide;
    }
    wchar_t w[32];
    int i = 0;
    for (; ps[i] && i < 31; i++) w[i] = (wchar_t)ps[i];
    w[i] = 0;
    box(x, y - 12, wide, 24, 7, TRACK);
    text(x + wide / 2, y, 15, 1, 1, WHITE, w);
    return wide;
}

/* as much of s as fits */
static void fit(float x, float y, float size, int bold, int align, ink c, const char* utf8, float wide)
{
    wchar_t s[200];
    MultiByteToWideChar(CP_UTF8, 0, utf8, -1, s, 198);
    int len = (int)wcslen(s), cut = len;
    while (cut > 0) {
        const wchar_t keep = s[cut];
        s[cut] = 0;
        const float w = text_px(size, bold, s);
        s[cut] = keep;
        if (w <= wide * s_scale) break;
        cut -= cut > 40 ? 4 : 1;
    }
    if (cut < len) { if (cut > 1) cut--; s[cut] = L'\x2026'; s[cut + 1] = 0; }
    text(x, y, size, bold, align, c, s);
}
