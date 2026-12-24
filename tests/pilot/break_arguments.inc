/* An immediate call can read either a resolved temporary or constant
 * operands. Supplying a parameter table alone does not prove that a
 * substitution actually reached the dispatcher's argument selector. */
static void absent_substitutions(void) {
    unsigned dynamic = 0, fixed = 0, wrong = 0;
    bool seen[sizeof geometry_rules / sizeof *geometry_rules] = {0};
    for (unsigned j = 0; j < sizeof geometry_areas / sizeof *geometry_areas; j++) {
        const GeometryArea *a = geometry_areas + j;
        for (unsigned i = 0; i < a->actions; i++) {
            unsigned index = a->first + i;
            if (seen[index])
                continue;
            seen[index] = true;
            const GeometryRule *r = geometry_rules + index;
            pair_init(a, i, index % 3);
            run_ticks(12);
            Client *source = index & 1 ? &host : &wing, *need = index & 1 ? &wing : &host;
            dispatch(source, PHYSICAL, 0);
            swap(need);
            prepare_event(0);
            put(EVENT + 0xf8, 0, 8);
            visit(need, MISS);
            run_ticks(60);
            CHECK(!source->retries);
            if (r->source == 255) {
                CHECK(need->retries == 1 && need->confirmed == 1);
                fixed++;
            } else {
                dynamic++;
                wrong += need->retries;
            }
        }
    }
    printf("Break operands: %u constant controls, %u substitutions without scratch, %u wrong "
           "retries.\n",
           fixed, dynamic, wrong);
    CHECK(fixed == 31 && dynamic == 58 && !wrong);
}
