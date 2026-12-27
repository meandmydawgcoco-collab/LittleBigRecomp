#ifndef LBP_COMMUNITY_H
#define LBP_COMMUNITY_H
#include <wchar.h>

typedef struct {
    const char* root;       /* 40 hex digits: the level's own file */
    const char* name;
    const char* author;
    const char* about;
    int hearts, plays;
} lbp_level;

enum { LBP_LV_IDLE, LBP_LV_GETTING, LBP_LV_READY, LBP_LV_FAILED };

int  lbp_levels_count(void);                /* that match the search: found so far, while it is busy */
int  lbp_levels_busy(void);                 /* the list is still being looked through */
int  lbp_levels_last(void);                 /* the place of the level chosen last, or -1 (or not found yet) */
const lbp_level* lbp_levels_at(int i);      /* for right now: it goes after 64 other levels are looked at */
void lbp_levels_search(const char* words);  /* every word, in the name or the author */
void lbp_level_get(const lbp_level* lv);    /* starts; lbp_level_state says how it goes */
int  lbp_level_state(wchar_t* say, int n);
int  lbp_level_is_ready(const lbp_level* lv);
int  lbp_level_play(const lbp_level* lv);   /* for the next start; NULL: the story again */
const wchar_t* lbp_level_playing(void);     /* this start's level, or NULL */
const char* lbp_level_last(void);           /* the root of the level chosen last (levels\last.txt), or "" */
void lbp_level_at_start(void);
#endif
