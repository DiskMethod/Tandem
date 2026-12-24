#ifndef TANDEM_STATION_SPENT_READER_H
#define TANDEM_STATION_SPENT_READER_H

static inline unsigned av_site(const Area *area, const MomentRule *rule, unsigned site) {
    if (area && (rule->kind == MOMENT_HEALTH || rule->kind == MOMENT_POINTS) && !rule->test
        && !rule->operand && !rule->guard && !rule->lead && rule->value == 0x3f800000) {
        for (unsigned j = 0; j < AV_WAITS; j++) {
            const AVWait *v = av_waits + j;
            if (v->mst == area->mst && v->site == site && v->entity == rule->subject
                && v->event == rule->event && v->slot == rule->slot && v->kind == rule->kind)
                return j;
        }
    }
    return AV_WAITS;
}
#endif
