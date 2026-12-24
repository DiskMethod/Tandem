#ifndef TANDEM_READING_READER_H
#define TANDEM_READING_READER_H

/* Only a positive local pause decision identifies a reader. Tutorial toasts and the garage Archives
 * tab do not count as modal pages. */
enum {
    READ_HELP = 1,
    READ_ARCHIVE = 2,
    READ_BOTH = 3,
    READ_DONE = 4,
    READ_CLOCK = 5,
    READ_RESUME = 0x8000,
    READ_TAG = 63,
    READ_DUE = 511
};

/* Every new panel advances the owner's 3-bit visit, even when a previous
   release is still being repeated. A close must echo BOTH visits. On a
   release, the remaining 9 bits are a bounded 8-ms clock, with zero for
   an untimed release. Neither the selected log nor a button is relayed. */
static inline uint16_t read_kind(uint16_t word) {
    return word & READ_RESUME ? READ_RESUME : word & 7u;
}

static inline uint8_t read_tag(uint16_t word) {
    return (uint8_t)((word >> (word & READ_RESUME ? 9 : 3)) & READ_TAG);
}

static inline bool valid_page(uint16_t word, bool host) {
    if (!word)
        return true;
    uint16_t kind = read_kind(word);
    uint8_t tag = read_tag(word);
    if (!tag)
        return false;
    if (kind == READ_RESUME)
        return host;
    return word < 512 && kind && kind <= READ_CLOCK
           && (kind >= READ_DONE || (tag & (host ? 7u : 56u)));
}

typedef struct {
    uint16_t page, left;
} ReadingWire;

/* Local sample only. Keep the native map-stop bit distinct from the
   two positive layer bits; neither a pause nor a covered layer is a
   new archive visit. This extra bit is never a wire state. */
enum { READ_SAMPLE_STOP = 4, READ_SAMPLE_BITS = 3 };

typedef struct {
    uint64_t first, last, reported;
    unsigned steps, map, pilot;
    bool slow;
} StepPace;

typedef struct {
    StepPace pace;
    uint64_t began, contact, ends, after, remote, logged, diag, uncovered;
    uint16_t release;
    uint8_t local, tag;
    bool waiting, saw, covered;
} ReadingWork;

static const struct {
    uint32_t at;
    uint64_t word;
} reading_abi[] = {{0xcd096c, 0xe083303844be0f41ULL},  {0xcd0997, 0x3c0724303944b60fULL},
                   {0xcd09a6, 0x48000000a0878b48ULL},  {0xcd09ad, 0x4902c0dcb4358d48ULL},
                   {0x1c9ce4, 0x48010a4c45058d48ULL},  {0x126e930, 0x5441575655c48b48ULL},
                   {0x1269a06, 0x48027f35333d8d48ULL}, {0x1269a45, 0x4800001c989e8d48ULL},
                   {0x1269a59, 0x48187389483b8948ULL}, {0x1269a60, 0x480000a869058d48ULL},
                   {0x126c0a0, 0x4818498b48c18b48ULL}, {0x126c0a3, 0x2060ff4818498b48ULL},
                   {0x12742d0, 0xc74850ec83485740ULL}, {0x1274400, 0xcb8b480000311be8ULL},
                   {0x1277577, 0x8b48000001619988ULL}, {0x12775b7, 0xf0b60fffa5ad24e8ULL},
                   {0x12777b5, 0x4800000161b70840ULL}, {0xcd2375, 0x49000000a0838b48ULL},
                   {0xcd2353, 0x5193e800000053baULL},  {0xcd24a0, 0xc48348c0940fc084ULL},
                   {0x126efbc, 0x1000020f087c766ULL},  {0x126efe6, 0xf0000000161bf80ULL},
                   {0x126eff3, 0x4c00000020f087c6ULL}, {0x126f0ed, 0x75c084ffa631eee8ULL},
                   {0x12764d0, 0x8b4840ec83485340ULL}};

static bool reading_image(TandemRead read, uintptr_t image) {
    for (unsigned i = 0; i < sizeof reading_abi / sizeof *reading_abi; i++) {
        uint64_t value;
        if (!GET(image, reading_abi[i].at, value) || value != reading_abi[i].word)
            return false;
    }
    return true;
}

#include "campaign/presentation/layers.h"

static unsigned reading_menu(TandemRead read, uintptr_t image) {
    uintptr_t manager;
    uint8_t dialog;
    if (!GET(image, STORY_DIALOG, manager) || !GET(manager, 0x30 + 0x53, dialog))
        return 0;
    unsigned page = (dialog & 1) ? READ_HELP : 0;
    if (reading_layer(read, manager, "02_ArchiveDialog"))
        page |= READ_ARCHIVE;
    return story_ptr(read, image, STORY_DIALOG, manager) ? page : 0;
}

/* This particular task belongs to the outer map, not the numbered
   pilot test step. Verify both directions and the embedded menu task. */
static bool reading_owner(TandemRead read, uintptr_t image, uintptr_t owner, uintptr_t world) {
    uintptr_t maps;
    return valid(owner) && valid(world) && story_ptr(read, image, AC6_WORLD_RVA, world)
           && story_ptr(read, owner, 0, image + 0x3a5cfa0)
           && story_ptr(read, owner, 0x10, image + 0x4e19b00)
           && story_ptr(read, owner, 0x108, world) && GET(world, 0x18, maps) && valid(maps)
           && story_ptr(read, owner, 0xb8, maps)
           && story_ptr(read, owner, 0x1c98, image + 0x3a5cf40)
           && story_ptr(read, owner, 0x1cb0, owner)
           && story_ptr(read, owner, 0x1cb8, image + 0x12742d0);
}

typedef void (*ReadingStep)(uintptr_t, uintptr_t);
static _Atomic(StoryMapPresentation) after_map;

void story_map_presentation(StoryMapPresentation after) {
    atomic_store(&after_map, after);
}

/* Measure only the deltas supplied to an already-validated map step and
   the local AC. No timing commands or extra game callbacks. One atomic
   sum handles map and pilot jobs that don't alternate exactly. Drop a
   batch if one of its steps was paused or the actor was decimated. */
static void observe_step(ReadingBox *box, TandemRead read, uintptr_t context, uintptr_t pilot) {
    float map;

    struct {
        float dt;
        uint32_t reserved, period;
    } ac;

    if (!GET(context, 8, map) || !GET(pilot, 0x180, ac) || ac.period > 1
        || !(map >= .0001f && map < .065f && ac.dt >= .0001f && ac.dt < .065f)) {
        atomic_fetch_or(&box->step_time, UINT64_C(1) << 63);
        return;
    }
    uint64_t dm = (unsigned)(map * 1000000.f + .5f), da = (unsigned)(ac.dt * 1000000.f + .5f);
    atomic_fetch_add(&box->step_time, (UINT64_C(1) << 48) + (dm << 24) + da);
}

static void reading_frame(uintptr_t owner, uintptr_t context, ReadingStep run) {
    ReadingBox *box = &control.pages;
    uint64_t t = atomic_load(&box->armed);
    if (!t || atomic_load(&bridge.active) != t || !atomic_load(&installed)) {
        run(owner, context);
        return;
    }
    uintptr_t image = atomic_load(&bridge.image), world = atomic_load(&box->world);
    uintptr_t pilot = atomic_load(&box->pilot);
    TandemRead read = atomic_load(&bridge.read);
    uint64_t now = callback_now();
    uint8_t current;
    if (!read || !context || now >= atomic_load(&box->deadline)
        || !reading_owner(read, image, owner, world) || !GET(owner, 0x161, current) || current > 1
        || !control_local(read, image) || !can_pause_here(read, image, pilot)) {
        run(owner, context);
        return;
    }
    unsigned page = current ? reading_menu(read, image) : 0;
    if (atomic_load(&box->armed) != t || atomic_load(&bridge.active) != t) {
        run(owner, context);
        return;
    }
    atomic_fetch_add(&box->calls, 1);
    atomic_store(&box->sample, (t << READ_SAMPLE_BITS) | (current ? READ_SAMPLE_STOP : 0) | page);
    atomic_store(&box->sampled_at, now);
    if (page)
        atomic_fetch_add(&box->native, 1);
    bool held = atomic_load(&box->hold) == t && now < atomic_load(&box->until);
    if (!current && !held && atomic_load(&box->pilot) == pilot)
        observe_step(box, read, context, pilot);
    else
        atomic_fetch_or(&box->step_time, UINT64_C(1) << 63);
    if (!held) {
        run(owner, context);
        return;
    }
    uint64_t pause = atomic_load(&control.pause);
    if (current && !pause) {
        run(owner, context);
        return;
    }
    /* Borrow one menu-stop vote ONLY across the stock map step. Never
       overwrite a native pause, close an active dialog, mask controls,
       edit a countdown or set the outcome. AC6 makes the final decision.
       Arm before dismissal so a reader finishing early loses no tick. */
    _Atomic(uint8_t) *vote = (_Atomic(uint8_t) *)(owner + 0x161);
    uint8_t clear = 0;
    if (!current && !atomic_compare_exchange_strong(vote, &clear, 1)) {
        run(owner, context);
        return;
    }
    run(owner, context);
    if (!reading_owner(read, image, owner, world)) {
        atomic_fetch_add(&box->bypassed, 1);
        return;
    }
    uint8_t ours = 1, advance = 1;
    if (!current) {
        atomic_compare_exchange_strong(vote, &ours, 0);
        atomic_fetch_add(&box->loans, 1);
    }
    bool stopped = GET(owner, 0x20f0, advance) && !advance;
    if (!current)
        atomic_fetch_add(stopped ? &box->stopped : &box->bypassed, 1);
    if (pause && pause == atomic_load(&control.pause) && atomic_load(&box->armed) == t
        && t == atomic_load(&bridge.active)) {
        atomic_store(&box->pause_checked, now);
        atomic_store(&box->pause_ack, stopped ? pause : 0);
    }
}

static void reading_step(uintptr_t owner, uintptr_t context) {
    reading_frame(owner, context, (ReadingStep)(atomic_load(&bridge.image) + 0x126e930));
}

/* Pausing the map and presenting it are independent tasks. Bracket only the job that sets primary
 * gear visibility; never infer its position from the camera, renderer or clock. */
typedef uintptr_t (*MapJob)(uintptr_t, uintptr_t);

static uintptr_t reading_present(uintptr_t task, uintptr_t context, MapJob run) {
    ReadingBox *box = &control.pages;
    uint64_t before = atomic_load(&box->armed);
    uintptr_t result = run(task, context);
    StoryMapPresentation draw = atomic_load(&after_map);
    if (before && draw && context && atomic_load(&installed) && before == atomic_load(&box->armed)
        && before == atomic_load(&bridge.active) && callback_now() < atomic_load(&box->deadline)) {
        /* The stock step may have replaced the whole map. The renderer
           independently checks the pilot, shot and its own actor lease. */
        TandemRead read = atomic_load(&bridge.read);
        uintptr_t owner, world = atomic_load(&box->world), pilot = atomic_load(&box->pilot);
        if (read && pilot && GET(task, 0x18, owner) && task == owner + 0x1c98
            && reading_owner(read, atomic_load(&bridge.image), owner, world)
            && before == atomic_load(&box->armed) && before == atomic_load(&bridge.active))
            draw(world, pilot);
    }
    return result;
}

static uintptr_t map_job(uintptr_t task, uintptr_t context) {
    return reading_present(task, context, (MapJob)(atomic_load(&bridge.image) + 0x126c0a0));
}
#endif
