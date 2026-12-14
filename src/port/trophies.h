#ifndef LBP_TROPHIES_H
#define LBP_TROPHIES_H
#include <wchar.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct { int id; char grade; wchar_t name[64], detail[160]; } lbp_trophy;   /* grade: P G S B */
void lbp_trophies_poll(void);            /* about once a second, from the menu's thread */
int  lbp_trophy_count(void);
const lbp_trophy* lbp_trophy_at(int i);
int  lbp_trophy_won(int id);
int  lbp_trophies_won(void);
const wchar_t* lbp_trophy_toast(void);   /* a trophy just won, or NULL */
#ifdef __cplusplus
}
#endif
#endif
