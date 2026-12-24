#ifndef TANDEM_GAMEPLAY_LAYOUT_H
#define TANDEM_GAMEPLAY_LAYOUT_H
#include "content/gameplay.h"

/* Rounded up to whole presence words. These are map slots, not the
   number of simultaneous controllers or sends. Armoury peaks at 267. */
enum { TD_MAP_SEATS = TD_GAMEPLAY == TD_ARMOURY ? 320 : 256 };

/* File counts belong to a particular distribution. Structure strides,
   row offsets and the ownership checks belong to the game executable. */
#if TD_GAMEPLAY == 1
enum {
    TD_MISSIONS = 231,
    TD_MISSION_BYTES = 86945,
    TD_CHARACTERS = 825,
    TD_CHARACTER_BYTES = 353193,
    TD_SEED_MISSION = 9200,
    TD_SEED_AC = 50000000,
    TD_PILOT_BULLETS = 2403,
    TD_NPC_BULLETS = 2573,
    TD_PILOT_ACTIONS = 1918,
    TD_ACTOR_ACTIONS = 3188,
    TD_BULLET_GAPS = 2,
};
#elif TD_GAMEPLAY == 2
enum {
    TD_MISSIONS = 120,
    TD_MISSION_BYTES = 50035,
    TD_CHARACTERS = 891,
    TD_CHARACTER_BYTES = 416509,
    TD_SEED_MISSION = 2010,
    TD_SEED_AC = 30000020,
    TD_PILOT_BULLETS = 601,
    TD_NPC_BULLETS = 2677,
    TD_PILOT_ACTIONS = 771,
    TD_ACTOR_ACTIONS = 3382,
    TD_BULLET_GAPS = 0,
};
#else
enum {
    TD_MISSIONS = 111,
    TD_MISSION_BYTES = 41912,
    TD_CHARACTERS = 802,
    TD_CHARACTER_BYTES = 343345,
    TD_SEED_MISSION = 2010,
    TD_SEED_AC = 30000020,
    TD_PILOT_BULLETS = 568,
    TD_NPC_BULLETS = 2539,
    TD_PILOT_ACTIONS = 722,
    TD_ACTOR_ACTIONS = 3069,
    TD_BULLET_GAPS = 2,
};
#endif
#endif
