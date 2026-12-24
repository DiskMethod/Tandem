#ifndef TANDEM_TEST_CAMPAIGN_FIXTURE_H
#define TANDEM_TEST_CAMPAIGN_FIXTURE_H
/* Portable ABI-boundary fixtures. No image mapping, game, network or saves.
   Uses the production state machine with simulated game callbacks. */
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdlib.h>
#define STORY_TEST
#include "campaign/campaign.c"

/* Keep synthetic game addresses separate from actual fixture objects, including when ASLR is
 * absent. */
#define IMAGE UINT64_C(0x5100000000)

static void put8(void *p, unsigned off, uint8_t v) {
    memcpy((char *)p + off, &v, 1);
}

static void put16(void *p, unsigned off, uint16_t v) {
    memcpy((char *)p + off, &v, 2);
}

static void put32(void *p, unsigned off, uint32_t v) {
    memcpy((char *)p + off, &v, 4);
}

static void put64(void *p, unsigned off, uintptr_t v) {
    memcpy((char *)p + off, &v, 8);
}

static void ptr(void *p, unsigned off, void *v) {
    put64(p, off, (uintptr_t)v);
}

static uint32_t key(const Area *a) {
    return 0x1000000u | ((a->mst / 100u) << 16) | ((a->mst % 100u) << 8);
}

/* Synthetic read-only backend for the exact local preflight. Reverse
   the physical rows to catch confusing the sorted key with a row slot. */
typedef struct {
    uint8_t record[0x50], pilot_modules[16], pilot_data[0x400], tree[0x20], root[0x20];
    uint8_t repo[0x91 * 0x48 + 0x90], file[0x90], resource[0x90];
    uint8_t param[16 + 41920 + 8 * 111];
} RetryBackend;

static unsigned route_at(unsigned pos) {
    return 64 + 24 * 111 + 352 * (110 - pos);
}

typedef struct {
#ifdef TANDEM_PILOT_SCENE
    TestPilotScene scene;
#endif
    uint8_t flow[0xf00], journal[0x20], session[0x90], movie[0x20], movie_data[0x180];
    uint8_t profiles[0x180], tally[0xa0], helper[0x30], misc[0x40], world[0x40], chars[0xa600],
        actor[0x330];
    RetryBackend backend;
    uint8_t step[0x2140], active_menu[4][0x48];
    uint16_t panel_name[4][28];
    uint8_t manager[0x200], root[0x400], item[0x180], slide[0x40];
    uint8_t cinema_manager[0x140], screen[0x180], library[0x20], library_head[0x40];
    uint8_t directory_tae[0x40], groups_tae[0x20], group_tae[144][16], movie_tae[32],
        movie_track[48];
    uint8_t inventory[0x14040], keys[0x200], flags[0x60], tree[0x50], category[0x50];
    uint8_t target[0x400], modules[0x1b8], component[0x68], body[0x100];
    uint8_t vital[0x500], slot[16], label[32];
    uint8_t talks[0xb0], query[0x60], command[0x40], button_owner[0x90], button_row[0x80];
    uint8_t radio_channel[0x100], radio_hub[0x5210];
    StoryDecision bound;
    bool bind_press;
    uint8_t geom_tree[0x40], geom_node[0x40], geom_cell[0x200], objects[0x20], device[0x40];
    uint8_t pilots[9][16], directory[64], wing[0x4800], wing_data[0x1400], wing_modules[0x240];
    uint8_t wing_body[0x28], wing_tune[0x20], wing_os[0x50];
    SupplyWatch stations[3];
    AccessPartner scanner;
    uint8_t sensor_event[0x100], phrase[10][0x60];
    uint8_t countdown[0x98], moment_node[0x60];
    uint8_t moment_group[2][0x20], moment_leaf[11][0x28];
    uint8_t wave_event[0x200], wave_script[0x140], wave_blob[0x2300];
    uint8_t wave_state[TD_COUNT_W_SLOTS], wave_calls[TD_COUNT_W_SLOTS], wave_ignore;
    unsigned wave_steps;
    uint8_t text_root[0x20], groups[8], bank[0x200], titles[0x300];
    CandidateIdentity guest;
    uint8_t list_owner[0x1da8];
    unsigned backed;
    uint8_t view[0x3e00], ctx[0x80], rows[5][0x308], lambda[5][0x20];
    uint8_t entries[5][8];
    int32_t ids[5];
    TandemState state;
    TandemIdentity pilot;
    Campaign c;
    Story cache;
    StoryBridge mail;
    ControlBridge controls;
    MenuOwner owner;
    CineOwner projection;
    StoryFrame out;
    NominationWire advice;
    bool advice_pending;
    unsigned moves, launches, retries, cp_retries, notes, sends, drops, pulses, visits;
    unsigned defeats;
    bool reject_ko, block_ko;
    unsigned pauses, resumes, skips, arms, clears;
    unsigned retirements;
    bool refuse_exit, skip_exit, corrupt_exit;
    bool fresh, forbidden, drift, layout, door_started, door_open, pose_gap, refuse_reload;
} Fixture;

static Fixture rigs[2], *active;
static uint64_t clock_ms;
static unsigned deny_slot;
static uint64_t hook_mask;
static uint32_t witness_flag;
static bool encounter_ok, entity_ok, registering;
static bool shield_ok, aligned_ok;
#include "tests/campaign/fixture/world.inc"
#include "tests/campaign/fixture/game.inc"
#include "tests/campaign/fixture/pilots.inc"
#include "tests/campaign/fixture/inputs.inc"
#include "tests/campaign/fixture/install.inc"

#endif
