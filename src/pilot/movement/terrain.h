#ifndef TANDEM_TERRAIN_H
#define TANDEM_TERRAIN_H

/* This read-only ground query takes an origin and a displacement, not two endpoints. It cannot
 * authorize movement by itself. */
enum { LAND_MAP = 0x4e210f8, LAND_CAST = 0x14ac120, LAND_MASK = 0x02000061 };

typedef struct {
    _Alignas(16) float x;
    float y, z, w;
} LandVector;

_Static_assert(sizeof(LandVector) == 16 && _Alignof(LandVector) == 16, "AC6 ray vector");

typedef struct {
    uintptr_t manager, map, space, table, method, filter, exclude;
} LandWorld;

typedef struct {
    const Campaign *c;
    LandWorld world;
    unsigned rays;
    bool invalid;
} LandProbe;

typedef struct {
    LandVector position, normal;
} LandHit;

typedef uint8_t (*LandTrace)(uintptr_t, uint32_t, const LandVector *, const LandVector *, uintptr_t,
                             LandVector *, LandVector *, uint32_t *, uint32_t *, float *,
                             uint8_t *);

static const struct {
    uint32_t at;
    uint64_t word;
} land_abi[] = {{0x14ac120, 0x4154415756555340ULL}, {0x14abd60, 0x57565510245c8948ULL},
                {0x8d3d55, 0x74c08400bd83c6e8ULL},  {0x8cefe0, 0x8b4840ec83485340ULL},
                {0x8c8470, 0x83485708245c8948ULL},  {0x73ca10, 0x8b4820ec83485340ULL},
                {0x7030c0, 0x8b4820ec83485340ULL},  {0x1471de0, 0xec834808244c8948ULL}};
#ifdef TERRAIN_TEST
static uint8_t test_land_trace(uintptr_t, uint32_t, const LandVector *, const LandVector *,
                               uintptr_t, LandVector *, LandVector *, uint32_t *, uint32_t *,
                               float *, uint8_t *);
#endif
static bool land_capture(const Campaign *campaign, LandWorld *out) {
    TandemRead read = campaign->read;
    uintptr_t owner, tag, grid = campaign->guest->physics;
    LandWorld w = {0};
    if (!campaign->engine || !campaign->world || !GET(campaign->image, LAND_MAP, w.manager)
        || !GET(w.manager, 0x78, w.map) || !GET(w.map, 0x10, w.space)
        || !GET(w.space, 0x20, w.table) || !GET(w.table, 0x148, w.method)
        || w.method < campaign->image + 0x1000 || w.method >= campaign->image + 0x6c31110
        || !GET(grid, 0, tag) || tag != campaign->image + AC6_PHYSICS_TYPE || !GET(grid, 8, owner)
        || owner != campaign->guest->actor || !GET(grid, 0xe0, w.filter)
        || (w.filter && !GET(w.filter, 0x10, w.exclude)))
        return false;
    *out = w;
    return true;
}

/* Require actual physics contact. Idle animation, facing, altitude or a roof nearby does not
 * establish support. */
static bool land_contact(const Campaign *campaign, uintptr_t actor, uintptr_t body) {
    TandemRead read = campaign->read;
    uint64_t abi, owner, tag;
    uint8_t support, again;
    float gap, n[3];
    if (!campaign->engine || !read || !valid(campaign->image)
        || !GET(campaign->image, 0x8cefe0, abi) || abi != UINT64_C(0x8b4840ec83485340)
        || !GET(body, 0, tag) || tag != campaign->image + AC6_PHYSICS_TYPE || !GET(body, 8, owner)
        || owner != actor || !GET(body, 0x271, support) || support != 1 || !GET(body, 0x88, gap)
        || !(fabsf(gap) < .075f) || !GET(body, 0x90, n) || !GET(body, 0x271, again)
        || again != support)
        return false;
    float sq = n[0] * n[0] + n[1] * n[1] + n[2] * n[2];
    return sq > .96f && sq < 1.04f && n[1] >= .9f;
}

static bool land_begin(const Campaign *campaign, LandProbe *p) {
    TandemRead read = campaign->read;
    *p = (LandProbe){.c = campaign};
    if (!campaign->engine || !read || !valid(campaign->image) || !campaign->guest
        || !land_capture(campaign, &p->world))
        return false;
    for (unsigned j = 0; j < sizeof land_abi / sizeof *land_abi; j++) {
        uint64_t v;
        if (!GET(campaign->image, land_abi[j].at, v) || v != land_abi[j].word)
            return false;
    }
    return true;
}

static bool land_same(LandProbe *p) {
    LandWorld x;
    if (p->invalid || !land_capture(p->c, &x) || memcmp(&p->world, &x, sizeof x)) {
        p->invalid = true;
        return false;
    }
    return true;
}

/* Distinguish a miss (necessary for an open corridor) from inability
   to ask. A lost physics world must never look like an empty one. */
static int land_ray(LandProbe *p, LandVector start, LandVector delta, LandHit *hit) {
    if (p->rays >= 16 || !land_same(p)
        || !(fabsf(start.x) < 100000.f && fabsf(start.y) < 100000.f && fabsf(start.z) < 100000.f
             && fabsf(delta.x) <= 96.f && fabsf(delta.y) <= 96.f && fabsf(delta.z) <= 96.f))
        return -1;
    ++p->rays;
    LandVector a = start, d = delta;
    LandHit h = {0};
    a.w = 1;
    d.w = 0;
    uint32_t surface = 0xffffff, material = UINT32_MAX;
#ifdef TERRAIN_TEST
    LandTrace trace = test_land_trace;
#else
    LandTrace trace = (LandTrace)(p->c->image + LAND_CAST);
#endif
    uint8_t rc = trace(p->world.map, LAND_MASK, &a, &d, p->world.filter, &h.position, &h.normal,
                       &surface, &material, NULL, NULL);
    if (!land_same(p) || rc > 1)
        return -1;
    if (!rc)
        return 0;
    if (hit)
        *hit = h;
    return 1;
}

static LandVector land_point(const int32_t pos[3]) {
    return (LandVector){pos[0] * .001f, pos[1] * .001f, pos[2] * .001f, 1.f};
}

static bool land_floor(LandProbe *p, LandVector top, float depth, LandVector *floor) {
    LandHit h;
    if (land_ray(p, top, (LandVector){0, -depth, 0, 0}, &h) != 1)
        return false;
    const LandVector *n = &h.normal, *v = &h.position;
    const float square = n->x * n->x + n->y * n->y + n->z * n->z;
    /* Reject steep slopes, bad normals, an edge or another floor. */
    if (!(square > .96f && square < 1.04f && n->y >= .94f && fabsf(v->x - top.x) < .07f
          && fabsf(v->z - top.z) < .07f && top.y >= v->y && top.y - v->y <= depth + .02f))
        return false;
    *floor = *v;
    return true;
}

static bool land_passage(LandProbe *p, LandVector from, LandVector to) {
    float dx = to.x - from.x, dz = to.z - from.z;
    float length = hypotf(dx, dz);
    if (!(length >= 8 && length <= 95.f))
        return false;
    /* This checks the approach, not just the final floor. Do not put
       the pilot across a fence, a closed door or an adjacent overpass. */
    for (unsigned i = 0; i < 2; i++) {
        LandVector start = from;
        start.y += i ? 10.f : 2.6f;
        if (land_ray(p, start, (LandVector){dx, to.y - from.y, dz, 0}, NULL) != 0)
            return false;
    }
    return true;
}

/* A ray starting above the AC's clearance must reach the same platform
   at the center and across the footprint. A single hit at its center
   could put the feet over a cliff or into moving debris. */
static bool land_pad(LandProbe *p, LandVector origin, LandVector target, float radius,
                     int32_t out[3]) {
    static const float edge[9][2] = {{0, 0},
                                     {1, 0},
                                     {0, 1},
                                     {-1, 0},
                                     {0, -1},
                                     {.7071f, .7071f},
                                     {-.7071f, .7071f},
                                     {-.7071f, -.7071f},
                                     {.7071f, -.7071f}};
    if (!(radius >= 3.f && radius <= 10.f))
        return false;
    LandVector anchor = {0};
    for (unsigned i = 0; i < 9; i++) {
        LandVector top = {target.x + radius * edge[i][0], target.y + 17.f,
                          target.z + radius * edge[i][1], 1};
        LandVector foot;
        if (!land_floor(p, top, 23.f, &foot) || !(fabsf(foot.y - target.y) <= 4.f))
            return false;
        if (i == 0)
            anchor = foot;
        else if (fabsf(foot.y - anchor.y) > 1.35f)
            return false;
    }
    /* Back-face culling can let a top-down ray miss an overhang.
       Check upwards from the feet and across the proposed envelope,
       then check both low and high approaches to the survivor. */
    LandVector sole = anchor;
    sole.y += .4f;
    if (land_ray(p, sole, (LandVector){0, 16.f, 0, 0}, NULL) != 0)
        return false;
    for (unsigned i = 0; i < 2; i++) {
        LandVector across = anchor, span = {0};
        across.y += i ? 8.f : 3.f;
        if (i) {
            across.z -= radius;
            span.z = 2.f * radius;
        } else {
            across.x -= radius;
            span.x = 2.f * radius;
        }
        if (land_ray(p, across, span, NULL) != 0)
            return false;
    }
    if (!land_passage(p, origin, anchor))
        return false;
    out[0] = (int32_t)lroundf(anchor.x * 1000.f);
    out[1] = (int32_t)lroundf((anchor.y + .25f) * 1000.f);
    out[2] = (int32_t)lroundf(anchor.z * 1000.f);
    return true;
}

static LandVector land_offset(LandVector origin, float distance, unsigned j) {
    /* Adjacent frames search opposite sides. Keep X/Z local to the
       observed foothold; never infer the ground Y from the remote AC. */
    static const float axis[12][2] = {{1, 0},
                                      {-1, 0},
                                      {0, 1},
                                      {0, -1},
                                      {.8660254f, .5f},
                                      {-.8660254f, -.5f},
                                      {-.5f, .8660254f},
                                      {.5f, -.8660254f},
                                      {-.8660254f, .5f},
                                      {.8660254f, -.5f},
                                      {.5f, .8660254f},
                                      {-.5f, -.8660254f}};
    origin.x += axis[j % 12][0] * distance;
    origin.z += axis[j % 12][1] * distance;
    return origin;
}
#endif
