/* The narrator and the films in another language than the console's.
 *
 * A European disc has fourteen recordings of the narrator's lines,
 * gamedata/audio/[<language>/]voiceover.fsb, all laid out alike, and the game
 * only ever opens the English one. The one picked in the menu is opened in its
 * place, if the disc has it.
 *
 * A film (Bink) holds a sound track for each language, numbered as the console
 * numbers them. The game looks for its own language's number, then for
 * English's; and its own language is English on a console set to one the disc
 * has no text for (Japanese, Korean, Chinese, Russian). So the track picked gets
 * English's number, and the two the game could find instead get numbers nobody
 * asks for. The file is left alone: only its header, as it is read, changes. */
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

#ifdef LBP_V130
/* "Skip the opening films" in 1.30, whose makers' switch for it is gone: the film is one picture long. (Without
 * its file the game's film player never recovers: the Introduction's television stays black, and it never ends.) */
static void film_skip(const char* path, uint64_t pos, uint8_t* bytes, size_t n)
{
    static const uint8_t ONE[4] = { 1, 0, 0, 0 };   /* the number of pictures, in the header twice */
    if (pos >= 20 || !lbp_setting(LBP_SKIP_FILMS) || !ends_in(path, "lbpintro.bik")) return;
    for (uint64_t i = 0; i < 4; i++) {
        if (8 + i >= pos && 8 + i < pos + n) bytes[8 + i - pos] = ONE[i];
        if (16 + i >= pos && 16 + i < pos + n) bytes[16 + i - pos] = ONE[i];
    }
}
#endif

static void film_read(const char* path, uint64_t pos, void* bytes, size_t n)
{
#ifdef LBP_V130
    film_skip(path, pos, bytes, n);
#endif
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
    enum { ENGLISH = 1, NOBODYS = 0x100 };
    const uint8_t* numbers = h + 44 + 8 * count;
    int there = 0;
    for (uint32_t i = 0; i < count; i++) there |= le32(numbers + 4 * i) == want;
    if (!there) return;                                 /* the one-track films */
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t is = le32(numbers + 4 * i);
        if (is != want && is != own && is != ENGLISH) continue;
        const uint32_t now = is == want ? ENGLISH : NOBODYS + is;
        for (size_t k = 0; k < 4; k++) {
            const size_t at = 44 + 8 * count + 4 * i + k;
            if (at >= pos && at - pos < n) ((uint8_t*)bytes)[at - pos] = (uint8_t)(now >> 8 * k);
        }
    }
}

void lbp_voices_install(void)
{
    g_ps3_host_options.file_instead = voice_instead;
    g_ps3_host_options.file_read = film_read;
}
