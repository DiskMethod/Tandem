/* Physical table sizes, not limits on network input. */
#undef TD_COUNT_FRAME
#define TD_COUNT_FRAME 120u
#undef TD_COUNT_ALIASES
#define TD_COUNT_ALIASES 3u
#undef TD_COUNT_WEAPONS
#define TD_COUNT_WEAPONS 203u
#undef TD_COUNT_BEHAVIORS
#define TD_COUNT_BEHAVIORS 250u
#define TD_SHOT_KEYS 2821u
static const uint32_t td_overhaul_cores[] = {
    0,         170000000, 170000010, 170000100, 170000110, 170100000, 170100001,
    170100009, 170200000, 170200009, 170300000, 170300001, 170300009,
};
