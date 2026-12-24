/* Observe lethal contact without transferring damage authority to the peer. */
bool recovery_install(uintptr_t image, TandemRead read) {
    if (loaded)
        return true;

    static const struct {
        unsigned rva;
        uint64_t value;
    } probes[] = {{0x5e3be0, 0x418b20ec83485340ULL}, {0x5e0989, 0x48031c9ac8058d48ULL},
                  {0x5f412c, 0x49008b4960418d4cULL}, {0x610470, 0x75c084fffe3c2be8ULL},
                  {0x6103e3, 0x9c8b48fffe3cb8e8ULL}, {0x610479, 0x70244c8b480a4788ULL},
                  {0x710860, 0x8b4820ec83485340ULL}, {0x721720, 0x40ec834857c48b48ULL},
                  {0x721480, 0xa1688d4855c48b48ULL}, {0x706d5f, 0x00009af9e8cf8b48ULL},
                  {0x82abb0, 0xe9c03345c8b60f45ULL}, {0xafdbb0, 0x818b486374c98548ULL},
                  {0x740cf0, 0x8b4820ec83485340ULL}, {0x829720, 0x6c894808245c8948ULL},
                  {0x82972f, 0xb60f4120ec834857ULL}, {0x82973c, 0x79d285d98b48f28bULL},
                  {0x829757, 0xff41088b4cc88b48ULL}, {0x82975d, 0x840000023891ff41ULL},
                  {0x829768, 0x0f4400000278bb8bULL}, {0x829778, 0x00002f20e837148dULL},
                  {0x869a55, 0xb60f44fffbfcc6e8ULL}, {0x86b515, 0x24bc83fffbe206e8ULL},
                  {0x874de8, 0xe4854dfffb4933e8ULL}, {0x877e0c, 0x75db85fffb190fe8ULL},
                  {0x86eab0, 0x6c894808245c8948ULL}, {0x8889c0, 0x74894808245c8948ULL},
                  {0x82c6a0, 0xec83485310245489ULL}};

    for (unsigned i = 0; i < sizeof(probes) / sizeof(probes[0]); i++)
        if (!equal(read, image, probes[i].rva, probes[i].value))
            return false;
    if (!equal(read, image, CR_CHECK_SLOT, image + CR_CHECK)
        || !equal(read, image, AI_CHR + 0x18, image + AI_VALID)
        || !equal(read, image, AI_CHR + 0x10, image + 0x5e3740)
        || !equal(read, image, AI_CHR + 0x20, image + 0x5e3560)
        || !equal(read, image, 0x37e0688 + 0x60, image + 0x721720)
        || !equal(read, image, 0x37e0688 + 0x38, image + 0x71fc20))
        return false;
    api = (CRActions){
        .available = (uint8_t (*)(uintptr_t))(image + AI_VALID),
        .normal = (CRUpdate)(image + 0x721480),
        .idle = (CRUpdate)(image + 0x721720),
        .clear = (void (*)(uintptr_t))(image + 0x710860),
        .hit = (void (*)(uintptr_t, uintptr_t, uintptr_t))(image + 0x8889c0),
        .direct = (void (*)(uintptr_t, uintptr_t, uintptr_t, uint8_t, uint32_t))(image + 0x86eab0),
        .floor = (void (*)(uintptr_t, int32_t))(image + 0xafdbb0),
        .ap = (void (*)(uintptr_t, int32_t, uint8_t))(image + 0x82abb0)};
    debit.check = (uint32_t (*)(uintptr_t, uint8_t))(image + CR_CHECK);
    debit.change = (void (*)(uintptr_t, int32_t, uint8_t, uint8_t))(image + CR_AP_STEP);
    if (!campaign_slot(image, AI_CHR + 0x18, AI_VALID, (void *)available_target, true))
        return false;
    bool controller = campaign_slot(image, 0x37e06d8, 0x721480, (void *)controls, true);
    loaded = controller && campaign_slot(image, CR_CHECK_SLOT, CR_CHECK, (void *)debit_entry, true);
    if (!loaded) {
        if (controller)
            campaign_slot(image, 0x37e06d8, 0x721480, (void *)controls, false);
        campaign_slot(image, AI_CHR + 0x18, AI_VALID, (void *)available_target, false);
    }
    if (loaded)
        crv_install(image, read);
    return loaded;
}

/* Called only by the AC-specific damage virtual after the world owner
   rejects the victim as an NPC. The contact carries the game's attacker
   and result, not a remote hit claim. */
bool recovery_contact(uintptr_t damage, uintptr_t source, uintptr_t result) {
    CRPair v;
    if (!valid(damage) || !valid(result) || !take(&v))
        return false;
    int side = damage == v.ac[0].damage ? 0 : damage == v.ac[1].damage ? 1 : -1;
    if (side < 0)
        return false;
    const CRPilot *p = &v.ac[side];
    TandemRead read = v.read;
    uint8_t scripted, linked, flags;
    int32_t before;
    if (!current(&v, p) || !GET(result, 0x288, scripted) || scripted || !GET(result, 0x17d, linked)
        || !GET(p->data, 0x278, before) || before <= 0 || before > p->vital.maximum
        || !GET(p->data, 0x384, flags))
        return false;
    /* Never veto story kills, scripted hazards or another AC with the
       same profile. An exact partner contact is friendly fire only. */
    uint8_t special = 0;
    bool partner = source == v.ac[!side].actor && current(&v, &v.ac[!side]);
    if (partner) {
        /* The remote representation never takes a second hit here.
           Its pilot owns AP and has an identical, local contact route.
           A hit on us needs both the private consent and the world lease. */
        if (side || !v.rivals || v.down || v.partner_down || !GET(result, 0x184, special)
            || !world_rival(damage, source)) {
            atomic_fetch_add(&friendly, 1);
            return true;
        }
    } else if (linked & 8)
        return false;
    if ((flags & 15) || assembly_protected(v.image, read, p->actor))
        return false;
    /* The single AP is an implementation detail of the disabled state.
       Don't replay normal impact, stagger and damage reactions on an AC
       already knocked out. Scripted, protected and linked hits above keep
       their AC6 route. */
    if (side ? v.partner_down : (v.down || knockout_id() == v.stamp))
        return true;
    LaunchImpact origin = side || partner ? (LaunchImpact){0} : ci_origin(&v, source, result);
    api.floor(p->actor, 1);
    /* Preserve the native guest-to-host effect selection. */
    if (partner)
        api.direct(damage, source, result, 0, special == 1 ? 2u : 0u);
    else
        api.hit(damage, source, result);
    int32_t floor, after, loss;
    if (current(&v, p) && GET(p->data, 0x384, flags) && (flags & 12) == 4
        && GET(p->data, 0x2c4, floor) && floor == 1) {
        api.floor(p->actor, -1);
        /* Compare AP with the actual amount to subtract. A nonlethal hit that leaves exactly one AP
         * is not a knockout. */
        if (!side && !v.down && GET(p->data, 0x278, after) && GET(result, 0x248, loss)
            && loss > 0) {
            if (after == 1 && loss >= before)
                record_ko(v.stamp, 5, before, (uint32_t)loss); /* normal impact callback */
            if (after >= 0)
                ci_note(v.stamp, CI_CONTACT, (uint32_t)before, (uint32_t)loss, (uint32_t)after,
                        origin);
        }
    }
    return true;
}
