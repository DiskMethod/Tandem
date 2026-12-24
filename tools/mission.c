/* Source navigation only: the same typed tables and lookup functions as
   the coordinator. Never reads a game, profile, save or runtime report. */
#include "campaign/catalog.h"
#include "campaign/interactions/boarding_policy.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print_contract(const Contract *entry, const Area *area) {
    printf("Mission %u | area %u | chapter %u", entry->id, area->mst, entry->chapter);
    if (entry->alt)
        printf(" | alternate");
    if (entry->follow)
        printf(" | successor %u", entry->follow);
    if (entry->group) {
        printf(" | branch siblings:");
        for (unsigned i = 0; i < CONTRACTS; ++i)
            if (contracts[i].group == entry->group && contracts[i].id != entry->id)
                printf(" %u", contracts[i].id);
    }
    putchar('\n');
}

/* Only print explicit specializations. A generic access input is not
   enough evidence to infer a single-operator door or a lift. */
static void print_sites(const Contract *entry, const Area *area, bool rides_only) {
    for (unsigned i = 0; i < area->n_input; ++i) {
        const InputRule *input = story_rule(area, i);
        if (story_travel(input)) {
            const AssetCabin *cabin = story_cabin(input);
            const LiftGate *gate = story_lift(input);
            const char *kind = cabin                     ? "lift cabin"
                               : gate                    ? "interlocked lift"
                               : input->kind == MAP_RIDE ? "map ride"
                                                         : "launch pad";
            printf("  Mission %u: %s | local %u | global %u | event %u | boarding site %u",
                   entry->id, kind, i, area->input + i, input->event, boarding_site_id(i));
            if (gate)
                printf(" | lock %u", gate->lock);
            if (cabin)
                printf(" | asset %u | radius %d mm", cabin->asset, cabin->inside);
            putchar('\n');
        } else if (!rides_only && single_door(area, input)) {
            printf("  Single-operator door | local %u | global %u | event %u\n", i, area->input + i,
                   input->event);
        }
    }
    if (!rides_only)
        for (unsigned i = 0; i < sizeof supply_sites / sizeof *supply_sites; ++i)
            if (supply_sites[i].mst == area->mst)
                printf("  Resupply %u | script %u\n", supply_sites[i].ordinal,
                       supply_sites[i].script);
}

/* This tool is also useful while editing a catalog. Refuse a bad range
   before dereferencing it, even if the catalog tests haven't run yet. */
static const Area *checked_area(const Contract *entry) {
    if (entry->area < AREAS) {
        const Area *area = &areas[entry->area];
        if (area->input + area->n_input <= sizeof sensors / sizeof *sensors)
            return area;
    }
    fprintf(stderr, "Invalid area or input range for mission %u\n", entry->id);
    return NULL;
}

static int describe(const Contract *entry) {
    const Area *area = checked_area(entry);
    if (!area)
        return 1;
    print_contract(entry, area);
    for (unsigned slot = 0; slot < TD_PROGRESS_COUNT; ++slot)
        if (td_mission_at(slot) == entry->id)
            printf("Progress slot %u | inputs [%u, %u) | %u event conditions | %u checkpoints\n",
                   slot, area->input, area->input + area->n_input, moment_spans[entry->area].count,
                   area->n_marker);
    print_sites(entry, area, false);
    return 0;
}

int main(int argc, char **argv) {
    const char *usage = "Usage: tandem-mission MISSION_ID | --list | --rides\n";
    if (argc == 2 && !strcmp(argv[1], "--help")) {
        fputs(usage, stdout);
        return 0;
    }
    if (argc == 2 && (!strcmp(argv[1], "--rides") || !strcmp(argv[1], "--list"))) {
        bool rides_only = !strcmp(argv[1], "--rides");
        for (unsigned i = 0; i < CONTRACTS; ++i) {
            const Contract *entry = contracts + i;
            const Area *area = checked_area(entry);
            if (!area)
                return 1;
            if (rides_only)
                print_sites(entry, area, true);
            else
                print_contract(entry, area);
        }
        return 0;
    }
    if (argc == 2 && *argv[1] && strspn(argv[1], "0123456789") == strlen(argv[1])) {
        unsigned long id = strtoul(argv[1], NULL, 10);
        const Contract *entry = id <= UINT16_MAX ? contract((int32_t)id) : NULL;
        if (entry)
            return describe(entry);
        fprintf(stderr, "Unknown campaign mission: %s\n", argv[1]);
        return 1;
    }
    fputs(usage, stderr);
    return 2;
}
