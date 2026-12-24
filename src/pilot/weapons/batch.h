#ifndef TANDEM_CAMPAIGN_ACTIONBATCH_H
#define TANDEM_CAMPAIGN_ACTIONBATCH_H
#include "pilot/movement/graph.h"

static inline bool native_batch(const Campaign *campaign, NrBus *bus, const CAction *events,
                                const int *rows, unsigned n, uint32_t serial, uint64_t generation) {
    static const NrWriterTable table = {.send = nr_collect};
    NrVector vectors[5] = {0};
    NrBody body = {0};
    NrSlot other[3][16];
    unsigned used[3] = {0};
    NrBatch batch = {.serial = serial};
    NrCollector sink = {.table = &table, .dest = &batch};
    for (unsigned i = 0; i < n; i++) {
        const CAction *e = &events[i];
        if (e->group == CG_BODY) {
            body.row = (uint16_t)rows[i];
            body.parameter = e->parameter * (3.14159265358979323846f / 32767.f);
            nr_vector(vectors, &body, sizeof(body));
            sink.expected |= 1;
        } else {
            unsigned j = e->group - 1;
            if (j >= 3 || used[j] >= 16)
                return false;
            other[j][used[j]++] = (NrSlot){(uint16_t)rows[i], e->index, e->part};
        }
    }
    for (unsigned j = 0; j < 3; j++)
        if (used[j]) {
            nr_vector(&vectors[j + 1], other[j], used[j] * sizeof(NrSlot));
            sink.expected |= 1u << (j + 1);
        }
    NrView view = {.local = &sink, .id = -1}, *helper = &view;
    ((NrWrite)(campaign->image + 0x9543b0))(&helper, vectors, 0);
    if (helper != &view || sink.errors || batch.mask != sink.expected)
        return false;
    return nr_stage(bus, generation, campaign->now, &batch);
}

#endif
