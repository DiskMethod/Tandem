/* Content and catalog identities are independent; a host cannot opt a guest
   into a local save. No AC6 or Manager invocation. */
#include "library/state.h"
#include <assert.h>
#include <stdio.h>

static TDObservation live(TDContentStamp verified) {
    TDObservation o = {.complete = true,
                       .foyer = true,
                       .offline = true,
                       .expected_engine = true,
                       .expected_module = true};
    memcpy(o.gameplay, verified.gameplay, 32);
    return o;
}

static void refuse(TDSelection p, TDProfileStatus why) {
    assert(p.status == why && !tdp_ready(&p));
    TlLibrary lobby = {.selection = p, .title = true, .can_play = true, .enabled = true};
    TlCard c = {
        .slot = 1, .name = "A", .wing = "B", .id = {{3}}, .mate = {3}, .flags = TL_UNFINISHED};
    const char name[TL_NAME] = "PILOTS";
    assert(!tl_offer(&lobby, TL_NEW, name) && !tl_browse(&lobby));
    assert(!tl_choose(&lobby, &c, false) && !tl_reopen(&lobby, &c) && !lobby.flight.job.ticket);
}

static void exercise(TDSelection one, TDSelection two, unsigned reason) {
    TlLibrary a = {.selection = one}, b = {.selection = two};
    const char name[TL_NAME] = "WINGS";
    assert(tl_offer(&a, TL_NEW, name) && tl_browse(&b));
    a.flight.room = 4;
    a.flight.mate = 21;
    a.flight.mine.id = (PointID){{42}};
    b.flight.room = 4;
    b.flight.mate = 31;
    bool ok = tl_receive(&b.flight, 4, 31, &a.flight.mine, sizeof(TlSignal), 131);
    if (reason) {
        assert(!ok && b.flight.error == reason && !tl_sign(&b));
        assert(!tl_receive(&a.flight, 4, 21, &b.flight.mine, sizeof(TlSignal), 170)
               && a.flight.error == reason);
        assert(!a.flight.job.ticket && !b.flight.job.ticket && !a.flight.approval);
        return;
    }
    assert(ok && tl_sign(&b)
           && tl_receive(&a.flight, 4, 21, &b.flight.mine, sizeof(TlSignal), 171));
    tl_barrier(&a.flight, 173);
    tl_barrier(&b.flight, 174);
    assert(a.flight.approval && b.flight.approval);
    a.flight.mine.content.gameplay[5] ^= 128;
    a.flight.theirs.content.gameplay[5] ^= 128;
    assert(!tl_match(&a.flight)); /* two agreeing strangers still differ from local rules */
}

int main(void) {
    TDContentStamp plain = td_content_stamp(), variant = plain, patch = plain;
    variant.gameplay[0] ^= 32;
    variant.registry[1] ^= 8;
    patch.registry[5] ^= 32;
    TDObservation p = live(plain), v = live(variant);
    TDSelection direct = {0}, retail = tdp_review(plain.gameplay, &p, &plain);
    assert(retail.status == TDP_MATCH && tdp_ready(&retail));
    refuse(tdp_review(NULL, &p, &plain), TDP_AMBIGUOUS);
    refuse(tdp_review(plain.gameplay, NULL, &plain), TDP_UNAVAILABLE);
    refuse(tdp_review(plain.gameplay, &v, &plain), TDP_CHANGED);
    refuse(tdp_review(variant.gameplay, &v, &plain), TDP_MISSING_RULES);
    refuse(tdp_review(variant.gameplay, &v, NULL), TDP_MISSING_RULES);
    TDObservation bad = p;
    bad.foyer = false;
    refuse(tdp_review(plain.gameplay, &bad, &plain), TDP_SAVE_CONFLICT);
    bad = p;
    bad.offline = false;
    refuse(tdp_review(plain.gameplay, &bad, &plain), TDP_MODE);
    bad = p;
    bad.complete = false;
    refuse(tdp_review(plain.gameplay, &bad, &plain), TDP_WAIT);
    bad = p;
    bad.expected_module = false;
    refuse(tdp_review(plain.gameplay, &bad, &plain), TDP_VERSION);
    bad = p;
    bad.expected_engine = false;
    refuse(tdp_review(plain.gameplay, &bad, &plain), TDP_VERSION);
    TDSelection reviewed = tdp_review(variant.gameplay, &v, &variant);
    TlPort p1 = {.trusted = plain}, p2 = {.trusted = variant};
    TlLibrary waiting = {.selection = retail, .port = &p1};
    assert(tl_pinned(&waiting) && tl_browse(&waiting) && tl_pinned(&waiting));
    waiting.selection = reviewed;
    assert(!tl_pinned(&waiting));
    waiting.port = &p2;
    assert(!tl_pinned(&waiting)); /* changing both after a choice is still stale */
    waiting.selection = direct;
    assert(!tl_pinned(&waiting));
    waiting.port = NULL;
    assert(!tl_pinned(&waiting));
    waiting.selection = retail;
    assert(!tl_pinned(&waiting)); /* no managed storage provider */
    exercise(retail, direct, 0);
    exercise(direct, retail, 0);
    exercise(reviewed, reviewed, 0);
    exercise(retail, reviewed, TL_DIFFERENT);
    exercise(reviewed, retail, TL_DIFFERENT);
    exercise(tdp_review(plain.gameplay, &p, &patch), retail, TL_TABLES);
    puts("Title: pending/ambiguous, save conflict, missing registry, new profile, game and table "
         "mismatch.");
    return 0;
}
