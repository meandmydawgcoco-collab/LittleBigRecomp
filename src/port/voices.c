/* The narrator and the films in another language than the console's.
 *
 * A European disc has fourteen recordings of the narrator's lines,
 * gamedata/audio/[<language>/]voiceover.fsb, all laid out alike, and the game
 * only ever opens the English one. The one picked in the menu is opened in its
 * place, if the disc has it.
 *
 * A film (Bink) holds a sound track for each language, numbered as the console
 * numbers them, and the game plays the one with the console's number. The file
 * is left alone: as its header is read, the numbers of that track and the one
 * picked change places. */
#include "settings.h"
#include "ps3emu/host_options.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* in the menu's order */
static const struct { const char* folder; uint32_t track; } k_voice[] = { { "", 0 }, { "", 1 },   /* the game's own; English */
    { "chinese", 10 }, { "danish", 14 }, { "dutch", 6 }, { "finnish", 12 }, { "french", 2 }, { "german", 4 }, { "italian", 5 },
    { "japanese", 0 }, { "korean", 9 }, { "norwegian", 15 }, { "portuguese", 7 }, { "spanish", 3 }, { "swedish", 13 } };

static int ends_in(const char* s, const char* end)
{
    const size_t n = strlen(s), e = strlen(end);
    return n >= e && !strcmp(s + n - e, end);
}

static void voice_instead(char* path, size_t cap)
{
    static const char NAME[] = "voiceover.fsb";
    const size_t n = strlen(path), len = sizeof NAME - 1;
    const int which = lbp_setting(LBP_VOICE_LANGUAGE);
    if (!which || n <= len || !ends_in(path, NAME)) return;
    size_t dir = n - len;                               /* past "audio/", and past a language the game chose itself */
    if (dir < 6 || strncmp(path + dir - 6, "audio", 5)) {
        for (dir--; dir && path[dir - 1] != '/' && path[dir - 1] != '\\'; dir--) { }
        if (dir < 6 || strncmp(path + dir - 6, "audio", 5)) return;
    }
    char other[1100];
    const char* folder = k_voice[which].folder;
    const int m = snprintf(other, sizeof other, "%.*s%s%s%s", (int)dir, path, folder, *folder ? "/" : "", NAME);
    if (m < 0 || (size_t)m >= sizeof other || (size_t)m >= cap || !strcmp(other, path)) return;
    FILE* f = fopen(other, "rb");
    if (!f) { fprintf(stderr, "[voices] this disc has no %s narrator\n", folder); return; }
    fclose(f);
    memcpy(path, other, (size_t)m + 1);
    fprintf(stderr, "[voices] narrator: %s\n", *folder ? folder : "english");
}

static uint32_t le32(const uint8_t* b) { return b[0] | b[1] << 8 | b[2] << 16 | (uint32_t)b[3] << 24; }

static void film_read(const char* path, uint64_t pos, void* bytes, size_t n)
{
    enum { TRACKS = 32, HEAD = 44 + 12 * TRACKS };   /* the count, then a size, a rate and a number for each */
    const int which = lbp_setting(LBP_VOICE_LANGUAGE);
    if (!which || pos >= HEAD || !ends_in(path, ".bik")) return;
    uint8_t h[HEAD];
    FILE* f = fopen(path, "rb");
    if (!f) return;
    const size_t got = fread(h, 1, sizeof h, f);
    fclose(f);
    const uint32_t count = got >= 44 && !memcmp(h, "BIK", 3) ? le32(h + 40) : 0;
    if (!count || count > TRACKS || got < 44 + 12 * count) return;
    const uint32_t own = (uint32_t)ps3_system_language(), want = k_voice[which].track;
    size_t a = 0, b = 0;
    for (uint32_t i = 0; i < count; i++) {
        const size_t at = 44 + 8 * count + 4 * i;
        if (le32(h + at) == own) a = at;
        if (le32(h + at) == want) b = at;
    }
    if (!a || !b || a == b) return;
    for (size_t i = 0; i < 4; i++) {
        const uint8_t t = h[a + i]; h[a + i] = h[b + i]; h[b + i] = t;
    }
    for (size_t at = a, k = 0; k < 2; at = b, k++)
        for (size_t i = at; i < at + 4; i++)
            if (i >= pos && i - pos < n) ((uint8_t*)bytes)[i - pos] = h[i];
}

void lbp_voices_install(void)
{
    g_ps3_host_options.file_instead = voice_instead;
    g_ps3_host_options.file_read = film_read;
}
