/* The game's text in a language the console can't ask for.
 *
 * A European disc has the texts of eighteen languages in data.farc, Japanese,
 * Korean and Chinese among them, but the game only picks the one its own list
 * has for the console's language, and that list leaves those three out. Which
 * entry of data.farc is which file, output/blurayguids.map says: a path, a
 * date, a size, a SHA-1 and a number for each. So the game gets a copy of that
 * list in which every gamedata/languages/<name>.trans has the size and the
 * SHA-1 of the language picked in the menu, and whichever one the game asks for
 * is that one. The disc's own list stays as it is. (Found out by twtpandy, LittleBigRecomp#18.) */
#include "settings.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* in the menu's order, after the game's own */
static const char* const k_text[] = { "", "english", "american", "chinese", "danish", "dutch", "finnish", "french", "german", "italian",
    "japanese", "korean", "norwegian", "portuguese", "spanish", "swedish", "us french", "us spanish" };

enum { DATE = 8, SIZE = 4, SHA = 20, WHAT = SIZE + SHA, MOST = 32 };

static uint32_t be32(const uint8_t* b) { return (uint32_t)b[0] << 24 | (uint32_t)b[1] << 16 | (uint32_t)b[2] << 8 | b[3]; }

/* where in the list each language's size and SHA-1 are, and the picked one's own; 0 when it isn't a list like that */
int lbp_texts_find(const uint8_t* list, size_t n, const char* name, uint64_t* at, int most, uint8_t what[WHAT])
{
    static const char FOLDER[] = "gamedata/languages/", END[] = ".trans";
    enum { F = sizeof FOLDER - 1, E = sizeof END - 1 };
    int count = 0, found = 0;
    if (n < 8) return 0;
    size_t p = 8;                                       /* a version, how many */
    for (uint32_t left = be32(list + 4); left; left--) {
        if (n - p < 4) return 0;
        const uint32_t len = be32(list + p);
        p += 4;
        if (len > n - p || n - p - len < DATE + WHAT + 4) return 0;
        const char* path = (const char*)list + p;
        const size_t own = p + len + DATE;
        if (len > F + E && !memcmp(path, FOLDER, F) && !memcmp(path + len - E, END, E) && count < most) {
            at[count++] = own;
            if (len - F - E == strlen(name) && !memcmp(path + F, name, len - F - E)) { memcpy(what, list + own, WHAT); found = 1; }
        }
        p = own + WHAT + 4;
    }
    return found ? count : 0;
}

/* the game opens the file at path: for that list, a changed copy's path is written over it */
void lbp_texts_instead(char* path, size_t cap)
{
    static const char NAME[] = "blurayguids.map";
    const size_t len = strlen(path), m = sizeof NAME - 1;
    const int which = lbp_setting(LBP_TEXT_LANGUAGE);
    if (!which || len < m || strcmp(path + len - m, NAME)) return;
    const char* dir = getenv("TEMP");
    if (!dir || !*dir) dir = getenv("TMPDIR");
    if (!dir || !*dir) dir = "/tmp";
    char copy[1024];
    const int c = snprintf(copy, sizeof copy, "%s/lbp-text-language.map", dir);
    if (c < 0 || (size_t)c >= sizeof copy || (size_t)c >= cap) return;

    FILE* f = fopen(path, "rb");
    if (!f) return;
    fseek(f, 0, SEEK_END);
    const long n = ftell(f);
    rewind(f);
    uint8_t* list = n > 0 && n < 64 << 20 ? malloc((size_t)n) : NULL;
    const int whole = list && fread(list, 1, (size_t)n, f) == (size_t)n;
    fclose(f);
    uint64_t at[MOST];
    uint8_t what[WHAT];
    const int count = whole ? lbp_texts_find(list, (size_t)n, k_text[which], at, MOST, what) : 0;
    int done = 0;
    if (count) {
        for (int i = 0; i < count; i++) memcpy(list + at[i], what, WHAT);
        f = fopen(copy, "wb");
        if (f) {
            done = fwrite(list, 1, (size_t)n, f) == (size_t)n;
            if (fclose(f)) done = 0;
        }
    }
    free(list);
    if (done) memcpy(path, copy, (size_t)c + 1);
    fprintf(stderr, done ? "[texts] the game's text: %s\n" : count ? "[texts] no %s text: the changed list can't be written\n"
                                                                    : "[texts] this disc has no %s text\n", k_text[which]);
}
