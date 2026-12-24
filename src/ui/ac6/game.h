#ifndef TANDEM_AC6_GAME_H
#define TANDEM_AC6_GAME_H
#include "game/reader.h"

enum { AC_LISTS = 1, AC_TOAST = 2, AC_VERSION = 4, AC_CONTACT = 8, AC_PROFILES = 16 };

unsigned ac_install(uintptr_t image, TandemRead read);
/* Menu-thread only. If the visible commands are ours, the garage
   observer still needs the original pause/garage identity. */
bool ac_parent(uintptr_t view, uintptr_t *begin, uintptr_t *end);
/* Local input only. Was this exact prompt actually supplied to AC6
   across multiple updates, and does it still own the notice slot? */
bool ac_notice_current(uint64_t prompt);
/* Same thread, once at the end of CSMenuMan's update. */
void ac_menu_end(void);
#endif
