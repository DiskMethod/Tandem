/* Campaign profile. The ordering of progression bits is persistent save data. */
#ifndef TANDEM_CONTENT_PROFILE_DATA_H
#define TANDEM_CONTENT_PROFILE_DATA_H
#include <stdint.h>
#define TD_COUNT_ALIASES 74u
#define TD_COUNT_AREAS 53u
#define TD_COUNT_ARENA_MATCHES 41u
#define TD_COUNT_ASSET_CABINS 2u
#define TD_COUNT_BEHAVIORS 250u
#define TD_COUNT_BOXES 44u
#define TD_COUNT_COMMON_FILMS 69u
#define TD_COUNT_CONTRACTS 59u
#define TD_COUNT_DOORS 35u
#define TD_COUNT_FIELDS 34u
#define TD_COUNT_FRAME 120u
#define TD_COUNT_GEOMETRY_AREAS 21u
#define TD_COUNT_GEOMETRY_RULES 103u
#define TD_COUNT_LIFTS 1u
#define TD_COUNT_MILESTONES 416u
#define TD_COUNT_POINTS 92u
#define TD_COUNT_RADIO_RULES 459u
#define TD_COUNT_W_FORMS 3225u
#define TD_COUNT_W_GOAL_MEMBERS 118u
#define TD_COUNT_W_GOALS 79u
#define TD_COUNT_W_MAPS 88u
#define TD_COUNT_W_MEMBERS 7112u
#define TD_COUNT_W_NORMAL_SITES 117u
#define TD_COUNT_W_ORIGINS 3225u
#define TD_COUNT_W_PHASE_IDS 187u
#define TD_COUNT_W_PHASE_RULES 161u
#define TD_COUNT_W_PROXIES 72u
#define TD_COUNT_W_RATIOS 11u
#define TD_COUNT_W_ROSTER 155u
#define TD_COUNT_W_ROUTES 59u
#define TD_COUNT_W_SLOTS 3225u
#define TD_COUNT_W_SUBJECTS 2172u
#define TD_COUNT_W_TEMPLATES 2572u
#define TD_COUNT_WAVE_AREA_RULES 166u
#define TD_COUNT_WAVE_ARMS 1942u
#define TD_COUNT_WAVE_PEAK 192u
#define TD_COUNT_WAVE_RECIPIENTS 98u
#define TD_COUNT_WEAPONS 226u
#define TD_TRACK_GROUPS 144u
#define TD_PROGRESS_COUNT 59u
#define TD_PROGRESS_MASK UINT64_C(0x07ffffffffffffff)
#define TD_GAMEPLAY_HEX "0495eea0e14e12d54db8b42975eef8f4f651872d33254256f5ada80e910218ad"
#define TD_REGISTRY_HEX "ff5b2d17c667cb5b07c9e8566b5fcf75adde8ab81a3a8062c3a1121d054b1bd3"
#define TD_GAMEPLAY_BYTES                                                 \
    {                                                                     \
        0x04, 0x95, 0xee, 0xa0, 0xe1, 0x4e, 0x12, 0xd5, 0x4d, 0xb8, 0xb4, \
        0x29, 0x75, 0xee, 0xf8, 0xf4, 0xf6, 0x51, 0x87, 0x2d, 0x33, 0x25, \
        0x42, 0x56, 0xf5, 0xad, 0xa8, 0x0e, 0x91, 0x02, 0x18, 0xad}
#define TD_REGISTRY_BYTES                                                 \
    {                                                                     \
        0xff, 0x5b, 0x2d, 0x17, 0xc6, 0x67, 0xcb, 0x5b, 0x07, 0xc9, 0xe8, \
        0x56, 0x6b, 0x5f, 0xcf, 0x75, 0xad, 0xde, 0x8a, 0xb8, 0x1a, 0x3a, \
        0x80, 0x62, 0xc3, 0xa1, 0x12, 0x1d, 0x05, 0x4b, 0x1b, 0xd3}
/* Sorted local expansion events. Zero is not a behavior. */
static const uint32_t td_core_events[] = {
    0,         170000000, 170000010, 170000100, 170000110, 170100000, 170100001,
    170100009, 170200000, 170200009, 170300000, 170300001, 170300009,
};

typedef struct {
    uint32_t behavior, part, family;
    uint16_t mounts, rows, ordinal;
    uint32_t authored;
} TdVolley;

static const TdVolley td_volleys[] = {
    {0},
    {121000000, 20100000, 21000, 5, 35, 9, 65549},
    {121000001, 20100000, 21000, 5, 35, 9, 65549},
    {121000002, 20100000, 21000, 5, 35, 9, 65549},
    {121000003, 20100000, 21000, 5, 35, 9, 65549},
    {121000004, 20100000, 21000, 5, 35, 9, 65549},
    {121000005, 20100000, 21000, 5, 35, 9, 65549},
    {121000006, 20100000, 21000, 5, 35, 9, 65549},
};

/* Derived by joining field ordinals to local map labels and model references. */
typedef struct {
    uint16_t area, actor;
    uint32_t placement;
    uint16_t model;
} TdAccessOwner;

static const TdAccessOwner td_access_owners[TD_COUNT_POINTS] = {
    {70, 700, 99800002u, 9980},   {70, 701, 99800003u, 9980},   {70, 702, 99800012u, 9980},
    {80, 370, 99800002u, 9980},   {80, 371, 99800003u, 9980},   {100, 750, 99800001u, 9980},
    {100, 810, 99800003u, 9980},  {100, 800, 99800005u, 9980},  {100, 801, 99800006u, 9980},
    {100, 802, 99800007u, 9980},  {100, 803, 99800008u, 9980},  {100, 804, 99800009u, 9980},
    {100, 805, 99800010u, 9980},  {100, 806, 99800011u, 9980},  {100, 807, 99800012u, 9980},
    {110, 923, 99800007u, 9980},  {110, 292, 99800008u, 9980},  {110, 290, 99800013u, 9980},
    {110, 291, 99800014u, 9980},  {110, 295, 99800015u, 9980},  {250, 600, 99800002u, 9980},
    {250, 610, 99800006u, 9980},  {250, 620, 99800007u, 9980},  {250, 613, 99800008u, 9980},
    {250, 611, 99800009u, 9980},  {250, 601, 99800011u, 9980},  {250, 621, 99800012u, 9980},
    {260, 603, 99800004u, 9980},  {350, 600, 99800001u, 9980},  {350, 601, 99800002u, 9980},
    {350, 602, 99800003u, 9980},  {350, 603, 99800004u, 9980},  {350, 604, 99800005u, 9980},
    {350, 605, 99800006u, 9980},  {350, 606, 99800007u, 9980},  {350, 607, 99800008u, 9980},
    {360, 900, 99800001u, 9980},  {360, 901, 99800002u, 9980},  {370, 612, 99800010u, 9980},
    {370, 610, 99800011u, 9980},  {390, 610, 99800002u, 9980},  {390, 520, 99800003u, 9980},
    {390, 570, 99800004u, 9980},  {390, 540, 99800005u, 9980},  {390, 560, 99800007u, 9980},
    {390, 541, 99800009u, 9980},  {390, 551, 99800010u, 9980},  {390, 510, 99800013u, 9980},
    {390, 561, 99800014u, 9980},  {390, 571, 99800015u, 9980},  {390, 581, 99800016u, 9980},
    {390, 591, 99800017u, 9980},  {390, 550, 99800018u, 9980},  {390, 590, 99800020u, 9980},
    {390, 580, 99800022u, 9980},  {470, 255, 31000010u, 3100},  {470, 252, 31000011u, 3100},
    {470, 253, 31000012u, 3100},  {470, 254, 31000013u, 3100},  {470, 257, 31000015u, 3100},
    {470, 600, 99800002u, 9980},  {470, 601, 99800003u, 9980},  {470, 602, 99800004u, 9980},
    {470, 603, 99800005u, 9980},  {480, 826, 99800004u, 9980},  {480, 825, 99800005u, 9980},
    {490, 560, 99800008u, 9980},  {490, 561, 99800027u, 9980},  {530, 910, 99800001u, 9980},
    {530, 911, 99800002u, 9980},  {530, 912, 99800003u, 9980},  {610, 700, 99800005u, 9980},
    {620, 500, 99800004u, 9980},  {620, 501, 99800006u, 9980},  {620, 510, 99800007u, 9980},
    {620, 511, 99800008u, 9980},  {620, 512, 99800009u, 9980},  {660, 801, 99800001u, 9980},
    {660, 800, 99800002u, 9980},  {660, 802, 99800003u, 9980},  {850, 700, 99800038u, 9980},
    {850, 701, 99800039u, 9980},  {860, 540, 99800011u, 9980},  {880, 680, 99800001u, 9980},
    {880, 690, 99800002u, 9980},  {890, 701, 99800001u, 9980},  {890, 700, 99800002u, 9980},
    {890, 703, 99800004u, 9980},  {890, 702, 99800005u, 9980},  {1040, 310, 99800001u, 9980},
    {1230, 400, 99800002u, 9980}, {1230, 410, 99800003u, 9980},
};

typedef struct {
    uint16_t area, input, actor, event, slot;
    uint32_t effect;
    uint16_t arm;
} TdCircuit;

#define TD_CIRCUITS 2u
static const TdCircuit td_circuits[] = {
    {480, 1, 826, 3410, 0, 5010012, 139},
    {480, 2, 825, 3410, 1, 5010012, 140},
    {0},
};
static const uint16_t td_param_rows[4] = {
    568,
    2539,
    722,
    3069,
};
static const uint16_t td_progress_ids[TD_PROGRESS_COUNT] = {
    2010, 2020, 2025, 2030, 2050, 2055, 2060, 2080, 2100, 2120, 2140, 2170, 2180, 2200, 2211,
    2220, 2230, 2240, 2250, 3011, 3030, 3043, 3230, 3320, 3420, 3430, 3500, 4000, 4010, 4015,
    4020, 4021, 4026, 4030, 4035, 4100, 4110, 4200, 5010, 5020, 5030, 5040, 5050, 5100, 5105,
    5110, 6000, 6010, 6020, 7900, 7910, 7920, 7930, 7940, 7950, 7960, 7970, 7980, 7990,
};
/* Sorted lookup, storing stable bit numbers, never the other way around. */
static const uint8_t td_progress_by_id[TD_COUNT_CONTRACTS] = {
    0,  1,  2,  3,  4,  5,  6,  7,  8,  9,  10, 11, 12, 13, 14, 15, 16, 17, 18, 19,
    20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39,
    40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58,
};
#endif
