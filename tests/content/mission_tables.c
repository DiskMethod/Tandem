/* Check the joins that the runtime relies on. Counting rows alone would miss
   a shifted input range, a stale switch ordinal or a reordered mission bit. */
#include "campaign/catalog.h"
#include <assert.h>
#include <stdio.h>

#define COUNT(table) (sizeof(table) / sizeof((table)[0]))

static void contracts_and_progress(void) {
    bool referenced[AREAS] = {0};
    uint64_t progress = 0;
    for (unsigned i = 0; i < CONTRACTS; ++i) {
        const Contract *row = contracts + i;
        assert(row->area < AREAS);
        assert(!i || row->id > contracts[i - 1].id);
        assert(contract(row->id) == row);
        assert(story_map(row->id) == areas + row->area);
        assert(reel_specs[i].mission == row->id);
        assert(!row->follow || contract(row->follow));
        referenced[row->area] = true;
        uint64_t bit = bit_for(row->id);
        assert(bit && !(progress & bit));
        progress |= bit;
    }
    assert(progress == ALL_CONTRACTS);
    for (unsigned i = 0; i < AREAS; ++i)
        assert(referenced[i]);
}

static void area_slices(void) {
    for (unsigned i = 0; i < AREAS; ++i) {
        const Area *area = areas + i;
        assert(area->input + area->n_input <= COUNT(sensors));
        assert(area->marker + area->n_marker <= COUNT(markers));
        assert(area->flag + area->n_flag <= COUNT(observed_flags));
        assert(area->n_flag <= 64 * FLAG_WORDS);
        assert(radio_spans[i].mst == area->mst);
        assert(radio_spans[i].first + radio_spans[i].count <= COUNT(radio_rules));
        assert(moment_spans[i].first + moment_spans[i].count <= COUNT(moments));
        assert(milestone_spans[i].first + milestone_spans[i].count <= COUNT(milestones));
        const SequenceArea *sequence = sequence_area(area);
        assert(sequence && sequence->first + sequence->count <= COUNT(common_films));
        for (unsigned n = 0; n < area->n_input; ++n) {
            const InputRule *input = story_rule(area, n);
            assert(input == sensors + area->input + n);
            /* The binary search assumes event order within each area, not globally. */
            assert(!n || input->event >= input[-1].event);
            int found = rule_index(area, input);
            assert(found >= 0 && found < area->n_input);
            assert(story_rule(area, found)->event == input->event);
        }
        assert(!story_rule(area, area->n_input + sequence->count));
    }
}

static const InputRule *area_input(unsigned mst, unsigned sensor, const Area **owner) {
    for (unsigned i = 0; i < AREAS; ++i) {
        const Area *area = areas + i;
        if (area->mst != mst)
            continue;
        assert(sensor >= area->input && sensor < area->input + area->n_input);
        *owner = area;
        return story_rule(area, sensor - area->input);
    }
    assert(0 && "switch references an unknown mission area");
    return NULL;
}

static void interaction_sites(void) {
    const Area *area = NULL;
    for (unsigned i = 0; i < COUNT(supply_sites); ++i) {
        const SupplySite *entry = supply_sites + i;
        assert(entry->ordinal && entry->ordinal <= 3);
        for (unsigned j = 0; j < i; ++j)
            if (supply_sites[j].mst == entry->mst) {
                assert(supply_sites[j].ordinal != entry->ordinal);
                assert(supply_sites[j].script != entry->script);
            }
    }
    assert(COUNT(asset_cabins) == TD_COUNT_ASSET_CABINS);
    assert(COUNT(lifts) == TD_COUNT_LIFTS);
    assert(COUNT(doors) == TD_COUNT_DOORS);
    for (unsigned i = 0; i < COUNT(asset_cabins); ++i) {
        const AssetCabin *cabin = asset_cabins + i;
        const InputRule *input = area_input(cabin->mst, cabin->sensor, &area);
        assert(story_cabin(input) == cabin && story_travel(input));
        assert(cabin->inside > 0 && cabin->cell);
        assert(!single_door(area, input));
    }
    for (unsigned i = 0; i < COUNT(lifts); ++i) {
        const LiftGate *gate = lifts + i;
        const InputRule *input = area_input(gate->mst, gate->sensor, &area);
        assert(story_lift(input) == gate && story_travel(input));
        /* The entrance lock is a local sibling callback, not a second network input.
           It must resolve to exactly the same departure slot, and no other event. */
        InputRule lock = {.event = gate->lock,
                          .kind = ACCESS_RATIO,
                          .test = 1,
                          .object = gate->actor,
                          .threshold = UINT32_C(0x3f800000)};
        assert(rule_index(area, &lock) < 0);
        assert(lift_lock(area, &lock) == gate->sensor - area->input);
        lock.event = gate->event;
        assert(lift_lock(area, &lock) < 0);
        lock.event = gate->lock;
        lock.object++;
        assert(lift_lock(area, &lock) < 0);
    }
    for (unsigned i = 0; i < COUNT(doors); ++i) {
        const DoorSite *door = doors + i;
        const InputRule *input = area_input(door->mst, door->sensor, &area);
        assert(input->event == door->event && input->object == door->actor);
        assert(single_door(area, input) == (door->single ? door : NULL));
        assert(!lift_input(input));
    }
}

int main(void) {
    contracts_and_progress();
    area_slices();
    interaction_sites();
    puts("Mission tables: stable progress, input ranges, switch ownership and lift locks.");
    return 0;
}
