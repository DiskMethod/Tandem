#ifndef TANDEM_STORY_DIRECTOR_PAGES_H
#define TANDEM_STORY_DIRECTOR_PAGES_H

/* A wide count is a set of pages for ONE question on ONE attempt. Never
   compose it out of different engine polls or extend a receipt's age by
   receiving its last fragment late. */
static inline unsigned ed_pages(unsigned count) {
    return (count + WORLD_GROUP_BITS - 1) / WORLD_GROUP_BITS;
}

static inline unsigned ed_width(unsigned count, unsigned page) {
    unsigned n = count - page * WORLD_GROUP_BITS;
    return n > WORLD_GROUP_BITS ? WORLD_GROUP_BITS : n;
}

static inline unsigned ed_chunk(unsigned pages, unsigned first) {
    unsigned n = pages - first;
    return n > ED_ROWS ? ED_ROWS : n;
}

static bool ed_shape(const EdRow *r, unsigned count, unsigned site, unsigned state) {
    if (!ed_mask(count) || r->count != count || r->cycle != 1 || r->site != site
        || r->state != state || (r->ended & ~ed_mask(count)))
        return false;
    for (unsigned j = 0; j < WORLD_GROUP_BITS; j++)
        if (!!r->life[j] != (j < count) || !!r->frame[j] != (j < count))
            return false;
    return true;
}

static bool ed_complete(const Area *area, const EdRow *page, unsigned count) {
    const MomentSpan *s = moment_span(area);
    if (!count || count > WORLD_COHORT || !ed_site(area, s, page->site))
        return false;
    unsigned ended = 0;
    for (unsigned j = 0; j < ed_pages(count); j++) {
        if (!ed_shape(page + j, ed_width(count, j), page->site, page->state))
            return false;
        ended += (unsigned)__builtin_popcount(page[j].ended);
    }
    return ed_result(moments + s->first + page->site, page->state, count, ended);
}

static bool ed_collect(const Area *area, unsigned site, unsigned state, const WorldCohort *group,
                       EdRow *rows) {
    unsigned n = group->count;
    if (!n || n > WORLD_COHORT)
        return false;
    for (unsigned j = 0; j < ed_pages(n); j++) {
        unsigned width = ed_width(n, j), base = j * WORLD_GROUP_BITS;
        uint32_t mask = ed_mask(width);
        if (group->confirmed[j] != mask || (group->live[j] | group->ended[j]) != mask
            || (group->live[j] & group->ended[j]))
            return false;
        EdRow *row = rows + j;
        *row = (EdRow){.site = (uint8_t)site,
                       .cycle = 1,
                       .count = (uint8_t)width,
                       .ended = group->ended[j],
                       .state = (uint8_t)state};
        memcpy(row->life, group->life + base, width * sizeof(*row->life));
        memcpy(row->frame, group->frame + base, width * sizeof(*row->frame));
    }
    return ed_complete(area, rows, n);
}

static void ed_send_group(const Campaign *campaign, const EdPacket *header, const EdRow *rows,
                          unsigned count) {
    EdPart chunk = {.members = (uint16_t)count, .packet = *header};
    unsigned pages = ed_pages(count);
    for (unsigned start = 0; start < pages; start += ED_ROWS) {
        unsigned n = ed_chunk(pages, start);
        chunk.first = (uint8_t)start;
        chunk.packet.count = (uint8_t)n;
        memcpy(chunk.packet.row, rows + start, n * sizeof(*rows));
        if (!campaign->send(ED_PART, &chunk,
                            offsetof(EdPart, packet) + offsetof(EdPacket, row) + n * sizeof(*rows),
                            false))
            return; /* never reuse this sequence on retry */
    }
}

static const EdSeries *ed_series(const EdBoard *b, const EdObservation *o) {
    if (!o->series || o->series > ED_HISTORY)
        return NULL;
    const EdSeries *v = b->recent + o->series - 1;
    return v->source == o->source && v->site == o->value.site ? v : NULL;
}

static bool ed_scope(const Campaign *campaign, const EdSeries *s) {
    return s->token == story.input.token && s->ticket == story.me.duo.ticket
           && s->room == campaign->room && s->scene == campaign->scene && s->sequence;
}

static bool ed_agree(const Campaign *campaign, const EdBoard *b, const EdObservation *o,
                     const WorldCohort *local) {
    const EdSeries *full = ed_series(b, o);
    if (o->series && (!full || !ed_scope(campaign, full)))
        return false;
    unsigned count = full ? full->members : o->value.count;
    if (!count || count != local->count || count > WORLD_COHORT)
        return false;
    const EdRow *rows = full ? full->page : &o->value;
    for (unsigned j = 0; j < ed_pages(count); j++) {
        const EdRow *r = rows + j;
        uint32_t all = ed_mask(r->count);
        if (local->ended[j] != r->ended || (local->live[j] | local->ended[j]) != all
            || (local->live[j] & local->ended[j])
            || (r->state == ED_CONCLUDED && local->confirmed[j] != all))
            return false;
        for (unsigned k = 0; k < r->count; k++) {
            unsigned i = j * WORLD_GROUP_BITS + k;
            if (local->life[i] != r->life[k] || local->frame[i] < r->frame[k])
                return false;
        }
    }
    return true;
}

static unsigned ed_all_parts(unsigned members) {
    unsigned count = (ed_pages(members) + ED_ROWS - 1) / ED_ROWS;
    return (1u << count) - 1u;
}

/* A newer poll retires partial work. The receive high-water mark survives
   suspension: a fragment from before a pause cannot restart the assembly. */
static void ed_abandon(EdBoard *b) {
    EdSeries *v = b->recent + b->next;
    if (v->sequence && v->mask != ed_all_parts(v->members)) {
        b->heard[v->site] = (EdObservation){0};
        v->sequence = 0;
    }
}

static bool ed_fragment_valid(const Area *area, const EdPart *v) {
    const EdPacket *p = &v->packet;
    unsigned count = v->members, first = v->first;
    if (count <= WORLD_GROUP_BITS || count > WORLD_COHORT || first % ED_ROWS
        || first >= ed_pages(count) || p->count != ed_chunk(ed_pages(count), first)
        || !ed_site(area, moment_span(area), p->row[0].site)
        || (p->row[0].state != ED_PENDING && p->row[0].state != ED_CONCLUDED))
        return false;
    for (unsigned j = 0; j < sizeof(v->reserved); j++)
        if (v->reserved[j])
            return false;
    for (unsigned j = 0; j < p->count; j++)
        if (!ed_shape(p->row + j, ed_width(count, first + j), p->row[0].site, p->row[0].state))
            return false;
    return true;
}

static bool ed_fragment(const Campaign *campaign, const Area *area, const EdPart *v, uint64_t at) {
    EdBoard *b = &story.input.moments.director;
    const EdPacket *p = &v->packet;
    unsigned site = p->row[0].site, state = p->row[0].state;
    if (p->sequence > b->received && p->stamp > b->source) {
        ed_abandon(b);
        b->received = p->sequence;
        b->source = p->stamp;
        b->next = (b->next + 1) % ED_HISTORY;
        b->recent[b->next] = (EdSeries){.source = p->stamp,
                                        .sequence = p->sequence,
                                        .at = at,
                                        .token = story.input.token,
                                        .ticket = p->ticket,
                                        .room = p->room,
                                        .scene = p->scene,
                                        .site = (uint8_t)site,
                                        .state = (uint8_t)state,
                                        .members = v->members};
        b->heard[site].pair = false;
    }
    EdSeries *s = b->recent + b->next;
    if (p->sequence != b->received || p->sequence != s->sequence || p->stamp != s->source)
        return true;
    if (!ed_scope(campaign, s))
        return true;
    unsigned bit = 1u << (v->first / ED_ROWS);
    size_t bytes = p->count * sizeof(EdRow);
    if (s->site != site || s->state != state || s->members != v->members
        || ((s->mask & bit) && memcmp(s->page + v->first, p->row, bytes))) {
        b->heard[s->site] = (EdObservation){0};
        s->sequence = 0;
        return false;
    }
    if (s->mask & bit)
        return true; /* no second observation from a duplicate */
    if (at < s->at)
        s->at = at;
    memcpy(s->page + v->first, p->row, bytes);
    s->mask |= (uint8_t)bit;
    if (s->mask != ed_all_parts(s->members))
        return true;
    if (!ed_complete(area, s->page, s->members)) {
        b->heard[site] = (EdObservation){0};
        return false;
    }
    EdObservation *o = b->heard + site;
    const EdSeries *last = ed_series(b, o);
    bool repeated = last && ed_scope(campaign, last) && last->members == s->members
                    && last->source < s->source && s->source - last->source <= ED_FRESH
                    && recent(campaign->now, last->at, ED_FRESH)
                    && !memcmp(last->page, s->page, ed_pages(s->members) * sizeof(EdRow));
    *o = (EdObservation){.value = s->page[0],
                         .at = s->at,
                         .source = s->source,
                         .series = (uint8_t)(b->next + 1),
                         .pair = repeated};
    return true;
}
#endif
