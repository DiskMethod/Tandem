/* Typed reliable records inside the already authenticated, ordered pair
   channel. No general-purpose chunk destination, no dynamic allocation.
   Fixed little-endian fields. Body IDs are not addresses or inventory keys. */
enum {
    BUILD_CHUNK = 16,
    BUILD_RECEIPT = 17,
    BUILD_BAY = 18,
    BUILD_ARMOR = 19,
    BUILD_GARAGE = 20,
    BUILD_GARAGE_ACK = 21,
    BUILD_OFFER = 22,
    BUILD_OFFER_ACK = 23,
    CHUNK = 11776,
    WIRE_MAX = 16384 + NODES * 22,
    RESEND_MS = 2500,
    PACE_MS = 65
};

typedef struct {
    uint64_t from, to, fingerprint;
    int32_t mission;
    uint32_t bytes, offset, format;
} Header;

enum { FORMAT = 0x01434154 }; /* TAC + schema revision */

_Static_assert(sizeof(Header) == 40 && offsetof(Header, mission) == 24
                   && sizeof(Header) + CHUNK <= 12000,
               "assembly framing");

typedef struct {
    const uint8_t *from;
    uint8_t *to;
    size_t cursor, size;
} Cursor;

static bool copy_field(Cursor *s, void *v, size_t n) {
    if (n > s->size - s->cursor)
        return false;
    if (s->from)
        memcpy(v, s->from + s->cursor, n);
    else
        memcpy(s->to + s->cursor, v, n);
    s->cursor += n;
    return true;
}

#define MOVE(s, v)                             \
    do {                                       \
        if (!copy_field((s), &(v), sizeof(v))) \
            return false;                      \
    } while (0)

static bool contents(Cursor *s, Build *build) {
    MOVE(s, build->part);
    MOVE(s, build->os);
    MOVE(s, build->pilot);
    MOVE(s, build->ac);
    for (unsigned i = 0; i < PANELS; ++i) {
        Palette *p = &build->paint[i];
        MOVE(s, p->selector);
        MOVE(s, p->weather);
        MOVE(s, p->rgba);
        MOVE(s, p->material);
        MOVE(s, p->pattern);
        MOVE(s, p->scale);
        MOVE(s, p->pattern_rgba);
        MOVE(s, p->mask);
    }
    MOVE(s, build->emblem);
    MOVE(s, build->mark);
    MOVE(s, build->flag);
    MOVE(s, build->count);
    for (unsigned k = 0; k < GROUPS; ++k) {
        if (build->count[k] > PLACEMENTS)
            return false;
        for (unsigned i = 0; i < build->count[k]; ++i) {
            Placement *p = &build->placement[k][i];
            MOVE(s, p->image);
            MOVE(s, p->transform);
            MOVE(s, p->channel);
            MOVE(s, p->opacity);
            MOVE(s, p->mirror);
            MOVE(s, p->mask);
            MOVE(s, p->enabled);
        }
    }
    MOVE(s, build->pictures);
    if (build->pictures > IMAGES)
        return false;
    unsigned total = 0;
    for (unsigned i = 0; i < build->pictures; ++i) {
        Picture *p = &build->picture[i];
        MOVE(s, p->id);
        MOVE(s, p->roots);
        MOVE(s, p->count);
        if (!p->roots || p->roots > ROOTS || p->count > IMAGE_NODES || p->count < p->roots
            || p->count > NODES - total)
            return false;
        p->first = (uint16_t)total;
        /* Each layer has exactly eleven scalar words; no padding, labels,
           thumbnail, UGC identifiers, author data or opaque archive. */
        if (!copy_field(s, &build->layer[total], p->count * sizeof(Layer)))
            return false;
        total += p->count;
    }
    build->nodes = (uint16_t)total;
    return true;
}

#undef MOVE

/* A consistency tag to distinguish builds, never an authentication token. */
static uint64_t fingerprint(const uint8_t *p, size_t n) {
    uint64_t h = UINT64_C(14695981039346656037);
    for (size_t i = 0; i < n; ++i)
        h = (h ^ p[i]) * UINT64_C(1099511628211);
    return h ? h : 1;
}

typedef struct {
    uint8_t bytes[WIRE_MAX];
    uint64_t tag;
    uint32_t size, offset;
} Body;

typedef struct {
    uint64_t sent, received, attempt[2];
    uint64_t bank_attempt[MOUNTS];
    uint32_t serial, incoming, scene, last_scene;
    uint8_t last[2], active[2];
    uint8_t valid, fists, last_valid, last_fists;
    uint8_t primary_os, last_os, local_os;
    uint64_t checked_os;
    uint64_t tune_at;
    int32_t levels[2];
    bool inspected;
} Bay;

/* The scene and both deployment generations scope the unreliable tail.
   This is a state sample, not an instruction to create weapons or hits. */
typedef struct {
    uint64_t from, to, tag;
    uint32_t sequence;
    uint8_t format, flags;
    uint16_t stay_capacity;
    float pa, stay;
    uint32_t scene, reserved;
} ArmorSample;

_Static_assert(sizeof(ArmorSample) == 48 && offsetof(ArmorSample, pa) == 32, "armor framing");

enum { STRIKE_SLOTS = 64 };

typedef struct {
    uintptr_t actor;
    int32_t armed[STRIKE_SLOTS];
    uint8_t guard, armor;
    bool seen;
} Observation;

typedef struct {
    ArmorSample sent, peer;
    uint64_t sent_at, received, changed;
    uint32_t applied, first;
    bool attempted;
    Observation view[2];
} Combat;

typedef struct {
    uint64_t room, epoch, peer_epoch;
    int32_t mission;
    uint64_t check_at, send_at;
    bool remote, acked, receipt, issued, reseat;
    unsigned failure;
    Body tx, rx;
    Build local, peer;
    Bay bay;
    Combat combat;
    /* Last successful install, independent of a later peer generation.
       This is the canonical typed record, never a game object or pointer. */
    Body applied;
} Exchange;

static Exchange pair;
static bool receive_bay(const Campaign *campaign, const void *data, size_t n);
static bool receive_armor(const Campaign *campaign, const void *data, size_t n);

static bool scoped(const Campaign *campaign) {
    return campaign && campaign->linked && campaign->room && campaign->epoch && campaign->peer_epoch
           && campaign->mission > 0 && campaign->mission == campaign->peer_mission;
}

static bool same_sortie(const Campaign *campaign) {
    return scoped(campaign) && pair.room == campaign->room && pair.epoch == campaign->epoch
           && pair.peer_epoch == campaign->peer_epoch && pair.mission == campaign->mission;
}

static bool select_scope(const Campaign *campaign) {
    if (same_sortie(campaign))
        return true;
    if (!scoped(campaign)) {
        /* A heartbeat gap, or the remote returning to the garage, is
           not evidence the local actor and its assembly were unloaded. */
        if (pair.room && campaign && (pair.room != campaign->room || pair.epoch != campaign->epoch))
            memset(&pair, 0, sizeof(pair));
        return false;
    }
    bool retain = pair.room == campaign->room && pair.epoch == campaign->epoch
                  && pair.mission == campaign->mission;
    memset(&pair, 0, retain ? offsetof(Exchange, applied) : sizeof(pair));
    pair.room = campaign->room;
    pair.epoch = campaign->epoch;
    pair.peer_epoch = campaign->peer_epoch;
    pair.mission = campaign->mission;
    return true;
}

static bool encode(Body *dst, Build *build, int32_t mission) {
    if (!build_valid(build, mission))
        return false;
    Cursor s = {.to = dst->bytes, .size = sizeof(dst->bytes)};
    if (!contents(&s, build))
        return false;
    dst->size = (uint32_t)s.cursor;
    dst->tag = fingerprint(dst->bytes, dst->size);
    dst->offset = 0;
    return true;
}

static bool decode(const Body *src, Build *build, int32_t mission) {
    if (!src->size || src->size > WIRE_MAX || fingerprint(src->bytes, src->size) != src->tag)
        return false;
    memset(build, 0, sizeof(*build));
    Cursor s = {.from = src->bytes, .size = src->size};
    return contents(&s, build) && s.cursor == s.size && build_valid(build, mission);
}

static Header outgoing(const Body *body, uint32_t offset) {
    return (Header){pair.epoch, pair.peer_epoch, body->tag, pair.mission,
                    body->size, offset,          FORMAT};
}

static uint32_t chunk_size(uint32_t left) {
    return left > CHUNK ? CHUNK : left;
}

bool assembly_receive(const Campaign *campaign, uint16_t type, const void *data, size_t n) {
    if (type == BUILD_BAY)
        return receive_bay(campaign, data, n);
    if (type == BUILD_ARMOR)
        return receive_armor(campaign, data, n);
    if ((type != BUILD_CHUNK && type != BUILD_RECEIPT) || !data || n < sizeof(Header)
        || n > sizeof(Header) + CHUNK || !scoped(campaign))
        return false;
    Header h;
    memcpy(&h, data, sizeof(h));
    if (h.format != FORMAT || h.from != campaign->peer_epoch || h.to != campaign->epoch
        || h.mission != campaign->mission || !h.fingerprint || !h.bytes || h.bytes > WIRE_MAX
        || !select_scope(campaign))
        return false;
    if (type == BUILD_RECEIPT) {
        if (n != sizeof(h) || h.offset || !pair.issued || pair.tx.tag != h.fingerprint
            || pair.tx.size != h.bytes)
            return false;
        pair.acked = true;
        return true;
    }
    if (h.offset >= h.bytes || h.offset % CHUNK || n - sizeof(h) != chunk_size(h.bytes - h.offset))
        return false;
    const uint8_t *src = (const uint8_t *)data + sizeof(h);
    uint32_t len = (uint32_t)(n - sizeof(h));
    Body *rx = &pair.rx;
    if (pair.remote) {
        /* Frozen for this entire deployment. A retransmit can renew a
           receipt, never replace an assembly behind a live actor. */
        if (h.bytes != rx->size || h.fingerprint != rx->tag
            || memcmp(rx->bytes + h.offset, src, len))
            return false;
        if (h.offset + len == rx->size)
            pair.receipt = true;
        return true;
    }
    if (!h.offset) {
        rx->tag = h.fingerprint;
        rx->size = h.bytes;
        rx->offset = 0;
    }
    if (rx->offset != h.offset || rx->size != h.bytes || rx->tag != h.fingerprint)
        return false;
    memcpy(rx->bytes + rx->offset, src, len);
    rx->offset += len;
    if (rx->offset != rx->size)
        return true;
    if (!decode(rx, &pair.peer, campaign->mission)) {
        rx->offset = rx->size = 0;
        rx->tag = 0;
        if (campaign->report)
            campaign->report("assembly-invalid", campaign->mission, h.bytes, 0);
        return false;
    }
    pair.reseat =
        pair.applied.size
        && (pair.applied.size != rx->size || memcmp(pair.applied.bytes, rx->bytes, rx->size));
    pair.remote = pair.receipt = true;
    if (campaign->report)
        campaign->report("assembly-peer", campaign->mission, pair.peer.pictures, pair.peer.nodes);
    if (pair.reseat && campaign->report)
        campaign->report("assembly-reseat", campaign->mission, pair.applied.size, rx->size);
    return true;
}

static void send_pending(const Campaign *campaign) {
    if (!campaign->send)
        return;
    if (pair.receipt) {
        Header h = outgoing(&pair.rx, 0);
        if (campaign->send(BUILD_RECEIPT, &h, sizeof(h), true))
            pair.receipt = false;
        return;
    }
    if (!pair.tx.size || pair.acked || campaign->now < pair.send_at)
        return;
    Body *tx = &pair.tx;
    if (tx->offset == tx->size)
        tx->offset = 0;
    uint8_t packet[sizeof(Header) + CHUNK];
    Header h = outgoing(tx, tx->offset);
    uint32_t n = chunk_size(tx->size - tx->offset);
    memcpy(packet, &h, sizeof(h));
    memcpy(packet + sizeof(h), tx->bytes + tx->offset, n);
    pair.send_at = campaign->now + PACE_MS;
    if (campaign->send(BUILD_CHUNK, packet, sizeof(h) + n, true)) {
        tx->offset += n;
        if (tx->offset == tx->size) {
            pair.issued = true;
            pair.send_at = campaign->now + RESEND_MS;
        }
    }
}

bool assembly_ready(const Campaign *campaign) {
    return same_sortie(campaign) && pair.tx.size && pair.remote && pair.acked && !pair.receipt;
}

bool assembly_reseat(const Campaign *campaign) {
    return campaign && campaign->engine && campaign->world && campaign->synced && pair.reseat
           && assembly_ready(campaign);
}

static const Build *selected(const Campaign *campaign, bool remote) {
    if (!same_sortie(campaign))
        return NULL;
    if (remote && campaign->guest && pair.reseat)
        return NULL;
    if (remote)
        return pair.remote ? &pair.peer : NULL;
    return pair.tx.size ? &pair.local : NULL;
}

bool assembly_weapon(const Campaign *campaign, bool remote, unsigned mount, int32_t *id) {
    const Build *build = selected(campaign, remote);
    if (!build || !id || mount >= MOUNTS)
        return false;
    *id = build->part[8 + mount];
    return true;
}

bool assembly_expansion(const Campaign *campaign, bool remote, int32_t behavior) {
    const Build *build = selected(campaign, remote);
    return build && matches(build->part[15], behavior);
}

bool assembly_callsign(const Campaign *campaign, bool remote, char *dest, size_t size) {
    const Build *build = selected(campaign, remote);
    return utf8(build ? build->pilot : NULL, dest, size);
}
