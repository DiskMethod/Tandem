#ifndef TANDEM_STORY_WAVE_READER_H
#define TANDEM_STORY_WAVE_READER_H

/* One update can execute zero or several instructions. Count only a forward, unbranched step with
 * an affirmative dispatch mask. Masked, skipped or superseded orders can revoke permission but
 * never grant it. */
#include "field/geometry_bridge.h"
typedef GeometryCursor WaveCursor;

typedef struct {
    TandemRead read;
    uint64_t token;
    uint32_t event, cell;
    uint16_t slot;
    unsigned start, end;
    WaveCursor cursor;
    uint8_t mask[32]; /* catalog length < 256, actual native limit 512 */
    /* Only the current instruction can have a temporary at +F8. Its
       storage can be reused within the original interpreter call. */
    uint32_t entry[3];
    bool captured;
} WaveVisit;

static bool wave_enter(uintptr_t event, WaveVisit *v) {
    if (!bridge_alive(&v->token))
        return false;
    const Area *area = bridge_area(v->token);
    const WaveSpan *span = wave_span(area);
    TandemRead read = atomic_load(&bridge.read);

    struct {
        uint32_t raw;
        uint16_t slot, pad;
    } id;

    if (!read || !span || !span->count || !GET(event, 0x28, id) || id.slot > 255)
        return false;
    unsigned local = local_id(area, id.raw);
    if (!local)
        return false;
    uint32_t key = (local << 8) | id.slot;
    unsigned low = span->first, high = low + span->count, limit = high;
    while (low < high) {
        unsigned mid = (low + high) / 2;
        const WaveRule *r = wave_rules + mid;
        if (((unsigned)r->event << 8 | r->slot) < key)
            low = mid + 1;
        else
            high = mid;
    }
    if (low == limit || wave_rules[low].event != local || wave_rules[low].slot != id.slot
        || !GET(event, 0xc0, v->cursor) || v->cursor.pc >= wave_rules[low].length)
        return false;
    while (low < limit && wave_rules[low].event == local && wave_rules[low].slot == id.slot
           && wave_rules[low].pc < v->cursor.pc)
        ++low;
    if (low == limit || wave_rules[low].event != local || wave_rules[low].slot != id.slot)
        return false;
    if (!GET(event, 0x88, v->cell) || !map_key(area, v->cell) || (v->cell & 255)
        || !story_ptr(read, event, 0, atomic_load(&bridge.image) + 0x387cfd0)
        || !GET(event, 0x184, v->mask))
        return false;
    v->read = read;
    v->event = id.raw;
    v->slot = id.slot;
    v->start = low;
    const WaveRule *first = wave_rules + low;
    v->captured = false;
    if (first->pc == v->cursor.pc && first->begin != WAVE_VETO && v->cursor.args)
        v->captured = field(read, v->cursor.args, 0, v->entry,
                            first->verb == WO_FADE || first->verb == WO_POINT ? 12 : 8);
    while (low < limit && wave_rules[low].event == local && wave_rules[low].slot == id.slot)
        ++low;
    v->end = low;
    return true;
}

static bool wave_arguments(const WaveVisit *v, const WaveRule *r) {
    /* Resolve constant operands separately from call arguments. Only exact four-byte substitutions
     * are valid. */
    TandemRead read = v->read;
    const WaveCursor *c = &v->cursor;
    uintptr_t data;
    uint32_t size, arg[3] = {0};
    uint64_t record[3], instructions, arguments;

    struct {
        uint32_t bank, index;
        uint64_t size, offset;
    } op;

    unsigned n = r->verb == WO_FADE || r->verb == WO_POINT ? 12 : 8;
    if (!GET(c->record, 0, record) || record[0] != r->event || record[1] != r->length
        || !GET(c->asset, 8, data) || !GET(data, 12, size) || size < 144 || size > 0x1000000
        || !GET(data, 0x28, instructions) || instructions < 144 || instructions >= size
        || record[2] >= size || instructions + record[2] + record[1] * 32 > size
        || data + instructions + record[2] + c->pc * 32 != c->instruction
        || !GET(c->instruction, (r->pc - c->pc) * 32u, op) || op.bank != 2004 || op.index != r->verb
        || op.size != n || !GET(data, 0x78, arguments) || arguments < 144 || arguments >= size
        || op.offset >= size || arguments + op.offset + n > size
        || !field(read, data, arguments + op.offset, arg, n))
        return false;
    const uint8_t replace[2] = {r->source, r->route};
    for (unsigned i = 0; i < 2; i++)
        if (replace[i] != WAVE_LITERAL
            && (c->bytes > 4096 || c->bytes < replace[i] + 4u
                || !GET(c->parameters, replace[i], arg[i])))
            return false;
    /* Dispatch can release or replace the argument buffer. Compare the entry snapshot with the
     * newly resolved instruction, not the old pointer. Without a temporary, the game reads
     * constants. */
    if (r->pc == c->pc) {
        if (c->args) {
            if (!v->captured || memcmp(v->entry, arg, n))
                return false;
        } else if (r->source != WAVE_LITERAL || r->route != WAVE_LITERAL)
            return false;
    }
    return arg[0] == r->subject
           && (r->verb == WO_PATROL || r->verb == WO_POINT ? arg[1] : (uint8_t)arg[1]) == r->value
           && arg[2] == r->duration;
}

static void wave_publish(const WaveRule *r, uint64_t token, bool proven, uint64_t now) {
    WaveReader *reader = &bridge.waves;
    const WaveSpan *span = wave_span(bridge_area(token));
    if (!span)
        return;
    unsigned which = (unsigned)(r - wave_rules) - span->first;
    if (which >= span->count || which >= TD_COUNT_WAVE_AREA_RULES)
        return;
    /* One event can address hundreds of independent members. Re-entering it
       cannot let only the unvisited tail inherit the original execution. */
    bool issue =
        r->begin != WAVE_VETO && atomic_exchange(&reader->done[which], token) != token && proven;
    if (issue)
        atomic_store(&reader->at[which], now);
    unsigned field_id = wave_field(r->verb);
    bool off =
        r->begin == WAVE_VETO
        && (r->verb == WO_END || r->verb == WO_SHOW || r->verb == WO_FADE || r->verb == WO_ALLOW);
    for (unsigned j = 0; j < r->count; j++) {
        unsigned target = wave_targets[r->members + j];
        uint64_t stamp = 0;
        if (off)
            for (unsigned k = 0; k < WAVE_FIELDS; k++)
                atomic_store(&reader->newest[target][k], 0);
        if (issue)
            stamp = wave_stamp(token, r->begin + j);
        atomic_store(&reader->newest[target][field_id], stamp);
    }
}

static void wave_leave(uintptr_t event, const WaveVisit *v, bool exclusive, uint64_t overlaps) {
    TandemRead read = v->read;
    const WaveCursor *c = &v->cursor;
    WaveCursor end;
    uint32_t raw, cell, pc;
    uint16_t slot;
    uint8_t mask[32], dispatched;
    uint64_t now = callback_now();
    if (atomic_load(&bridge.active) != v->token)
        return;
    bool have = GET(event, 0xc0, end);
    if (have && end.pc == c->pc)
        return;
    bool straight =
        have && now < atomic_load(&bridge.expires) && c->step == 1 && c->script == c->asset
        && valid(c->asset) && valid(c->instruction) && end.pc > c->pc
        && end.pc <= wave_rules[v->start].length && c->record == end.record
        && c->script == end.script && c->parameters == end.parameters && c->bytes == end.bytes
        && story_ptr(read, event, 0, atomic_load(&bridge.image) + 0x387cfd0) && GET(event, 0x60, pc)
        && pc == end.pc && GET(event, 0x68, dispatched) && dispatched == 1 && GET(event, 0x28, raw)
        && raw == v->event && GET(event, 0x2c, slot) && slot == v->slot && GET(event, 0x88, cell)
        && cell == v->cell && GET(event, 0x184, mask) && !memcmp(mask, v->mask, sizeof mask);
    for (unsigned i = v->start; i < v->end; i++) {
        const WaveRule *r = wave_rules + i;
        if (straight && r->pc >= end.pc)
            break;
        if (atomic_load(&bridge.active) != v->token)
            return;
        unsigned reason = !straight || !exclusive                          ? 1
                          : !(mask[r->pc / 8] & (1u << (r->pc % 8)))       ? 2
                          : r->begin == WAVE_VETO || !wave_arguments(v, r) ? 3
                                                                           : 0;
        wave_publish(r, v->token, !reason, now);
        /* A competing observer can also have returned during the
           post-call validation itself. Never put an older grant back
           over its revocation. No worker uses a permit while writers
           is nonzero. Revoke only this exact token and affected row. */
        if (!reason && overlaps != atomic_load(&bridge.waves.overlaps)) {
            reason = 1;
            for (unsigned j = 0; j < r->count; j++) {
                uint64_t stamp = wave_stamp(v->token, r->begin + j);
                unsigned target = wave_targets[r->members + j];
                atomic_compare_exchange_strong(&bridge.waves.newest[target][wave_field(r->verb)],
                                               &stamp, 0);
            }
        }
        if (reason && r->begin != WAVE_VETO)
            atomic_store(&bridge.waves.refused, (v->token << 24) | (reason << 16) | (i + 1));
    }
}

typedef void (*WaveStep)(uintptr_t, uintptr_t);

static void wave_observe(uintptr_t event, uintptr_t context, WaveStep original) {
    WaveVisit v;
    bool wave = wave_enter(event, &v), part = false;
#ifndef STORY_TEST
    GeometryVisit piece;
    uint64_t token = atomic_load(&bridge.active);
    const Area *area = bridge_area(token);
    part = area
           && field_geometry_enter(&piece, atomic_load(&bridge.read), atomic_load(&bridge.image),
                                   area->mst, event);
#endif
    if (!wave && !part) {
        original(event, context);
        return;
    }
    /* The count can return to one before original() returns. Remember
       overlaps even after a nested callback has fully unwound. */
    uint64_t overlaps = atomic_load(&bridge.waves.overlaps);
    bool exclusive = atomic_fetch_add(&bridge.waves.writers, 1) == 0;
    if (!exclusive)
        atomic_fetch_add(&bridge.waves.overlaps, 1);
    original(event, context);
    exclusive = exclusive && atomic_load(&bridge.waves.writers) == 1
                && atomic_load(&bridge.waves.overlaps) == overlaps;
    if (wave)
        wave_leave(event, &v, exclusive, overlaps);
#ifndef STORY_TEST
    if (part)
        field_geometry_leave(&piece, event,
                             exclusive && atomic_load(&bridge.waves.overlaps) == overlaps
                                 && atomic_load(&bridge.active) == token
                                 && callback_now() < atomic_load(&bridge.expires));
#endif
    atomic_fetch_sub(&bridge.waves.writers, 1);
}

static void wave_step(uintptr_t event, uintptr_t context) {
    wave_observe(event, context, (WaveStep)(atomic_load(&bridge.image) + 0xa97be0));
}
#endif
