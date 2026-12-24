static unsigned priced, retired, tail, children;

static void price_report(const char *name, int64_t id, int64_t a, int64_t b) {
    if (!strcmp(name, "ol.cost")) {
        REQUIRE(id == 15 && a == 17 * 16 + CY_LOCAL && b > 0);
        ++priced;
    } else if (!strcmp(name, "ol.cost-action"))
        REQUIRE(id == 15 && a == 170000010 && b == 40001010);
    else if (!strcmp(name, "ol.cost-actor"))
        REQUIRE(id == 15 && a == 0x562b && !b);
    else if (!strcmp(name, "ol.tail")) {
        ++tail;
        REQUIRE(id && a == 600 && b == 1);
    } else if (!strcmp(name, "ol.retired")) {
        ++retired;
        REQUIRE(id && a == 1700 && b == 17);
    } else if (!strcmp(name, "ol.unrouted-count")) {
        ++children;
        REQUIRE(!id && a == 220 && b == 0);
    }
}

static void price_fixture(CShot bot) {
    cy_attempt();
    cy_reset();
    c.report = price_report;
    bot.behavior = 170000010;
    bot.serial = 17;
    const LaunchView group_view = {
        .serial = 0x44000, .owner = 77, .behavior = bot.behavior, .bullet = 40001010};
    const LaunchMembers rounds = {.count = 1, .ids = {0x1c001}};
    const LaunchImpact proof = {
        .key = 0x1c001, .owner = 77, .manager = MANAGER, .pool = POOL, .group = 0x44000};
    group(0, 77, 0x1c001, 1, true);
    unsigned n = cy_local(&c, &bot, &group_view, &rounds, 0);
    REQUIRE(n && !cy.obs[n % CAP_GROUPS].release);
    cy_twin(n, &bot);
    for (unsigned k = 0; k < 12; k++) {
        LaunchImpact h = proof;
        Campaign env = c;
        switch (k) {
            case 0:
                h.owner++;
                break;
            case 1:
                h.key += 0x4000;
                break;
            case 2:
                h.group += 0x4000;
                break;
            case 3:
                h.pool++;
                break;
            case 4:
                h.manager++;
                break;
            case 5:
                env.now += CY_EXPIRES + 1;
                break;
            case 6:
                env.epoch++;
                break;
            case 7:
                env.room++;
                break;
            case 8:
                state.baseline = true;
                break;
            case 9:
                cy.obs[n % CAP_GROUPS].revision++;
                break;
            case 10:
                cy.obs[n % CAP_GROUPS].revision--;
                h.bullet = 40001011;
                break;
            case 11:
                h.bullet = 40001010;
                h.behavior = 170000010;
                break;
        }
        launch_price(&env, &h, 15);
        state.baseline = false;
        REQUIRE(priced == (k == 11));
    }
    c.now += 600;
    cy_lifetimes(&c);
    put(BASE + 0x418, 4, 0x48000);
    c.now += 1100;
    cy_lifetimes(&c);
    cy_lifetimes(&c);
    REQUIRE(tail == 1 && retired == 1);
    /* A second claimed parent invalidates attribution, not the hit. */
    REQUIRE(cy_local(&c, &bot, &group_view, &rounds, 17) != n);
    launch_price(&c, &proof, 15);
    REQUIRE(priced == 1);
    for (unsigned i = 0; i < 220; i++)
        cy_unrouted(&c, &group_view, bot.actor, &rounds, false);
    cy_totals(&c);
    cy_totals(&c);
    REQUIRE(children == 1);
    cy_reset();
    launch_price(&c, &proof, 15);
    REQUIRE(priced == 1);
    puts("Price: one exact round, eleven non-matches, two lifetimes, retirement, ambiguous parent "
         "and bounded group counts.");
}
