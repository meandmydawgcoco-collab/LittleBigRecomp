/* Copies of the game's save, in backups/ beside settings.ini. */
#ifndef LBP_SAVES_H
#define LBP_SAVES_H
int  lbp_save_backup(void);               /* its number, 0 when there is no save */
int  lbp_save_restore_next_start(void);   /* 0 when there is no backup */
void lbp_save_at_start(void);             /* before the game opens the save */
#endif
