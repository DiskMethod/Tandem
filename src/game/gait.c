/* The ground graph is evidence of the current movement state, not a rendered pose. */
#include "game/gait.h"
#include "game/pose.h"
#include "game/reader.h"
#include <string.h>
#include <stdio.h>
#include <math.h>

static bool matches(TandemRead read, uintptr_t at, size_t off, uintptr_t expected) {
    uintptr_t p;
    return GET(at, off, p) && p == expected;
}

/* Only the supported 384-row movement graphs have these ground signatures. */
static enum GraphCheck graph(TandemRead read, GroundState *v) {
    uintptr_t header;
    uint32_t offset, branch, idle, run, left, right;
    uint8_t decision;
    if (!GET(v->act, 0x88, v->view) || !GET(v->view, 8, header) || !GET(v->view, 0x10, v->version)
        || !GET(v->view, 0x18, v->data) || !GET(header, 0, offset) || !GET(header, 4, v->count))
        return GRAPH_MISSING;
    if (v->version != 0x3000c || offset != 0x100 || v->count != 384)
        return GRAPH_LAYOUT;

    enum { STRIDE = 0xa0 };

    if (!GET(v->data, offset, branch) || branch || !GET(v->data, offset + 0x70, decision)
        || decision != 1 || !GET(v->data, offset + GROUND_IDLE_ROW * STRIDE, idle) || idle != 2
        || !GET(v->data, offset + GROUND_RUN_ROW * STRIDE, run) || run != 0x000e001a
        || !GET(v->data, offset + 35 * STRIDE, left) || left != 36
        || !GET(v->data, offset + 36 * STRIDE, right) || right != 37)
        return GRAPH_ROWS;
    if (!GET(v->act, 0x1c4, v->parameter) || !isfinite(v->parameter))
        return GRAPH_PARAMETER;
    return GRAPH_OK;
}

static bool read_once(uintptr_t image, TandemRead read, uintptr_t actor, GroundState *v) {
    uintptr_t modules;
    v->actor = actor;
    if (!matches(read, actor, 0, image + AC6_PLAYER_TYPE) || !GET(actor, 0x320, modules)
        || !GET(modules, 0x28, v->act) || !GET(modules, 0xc8, v->priv)
        || !matches(read, v->act, 0, image + 0x37ff2d8) || !matches(read, v->act, 8, actor)
        || !matches(read, v->priv, 0, image + 0x37fc628) || !matches(read, v->priv, 8, actor)
        || !GET(v->act, 0x30, v->ordinal) || !GET(v->act, 0x34, v->pending)
        || !GET(v->priv, 0x68, v->state) || !GET(v->priv, 0x74, v->kind) || v->state < 0
        || v->state >= 65535 || v->kind < 0 || v->kind >= 65535)
        return false;
    v->check = graph(read, v);
    v->graph = v->check == GRAPH_OK;
    return true;
}

bool ground_read(uintptr_t image, TandemRead read, uintptr_t actor, GroundState *out) {
    GroundState a = {0}, b = {0};
    *out = (GroundState){0};
    if (!read_once(image, read, actor, &a) || !read_once(image, read, actor, &b)
        || a.actor != b.actor || a.act != b.act || a.priv != b.priv || a.view != b.view
        || a.data != b.data || a.check != b.check || a.version != b.version || a.count != b.count
        || a.ordinal != b.ordinal
        || (a.graph && memcmp(&a.parameter, &b.parameter, sizeof(a.parameter)))
        || a.pending != b.pending || a.state != b.state || a.kind != b.kind)
        return false;
    *out = b;
    return true;
}

bool ground_rest(const GroundState *v) {
    return v->graph && v->state == 2 && v->ordinal == GROUND_IDLE_ROW && v->kind == 0
           && v->pending == -1;
}

bool ground_moving(const GroundState *v) {
    return v->graph && v->state == 26 && v->ordinal == GROUND_RUN_ROW && v->kind == 14
           && v->pending == -1;
}
