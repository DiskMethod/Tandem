/* Portable checks for the real rider clock and presentation transform. */
#include "pilot/movement/support.h"
#include <assert.h>
#include <stdio.h>

int main(void) {
    DeckTrack local = {0};
    DeckReading read = {
        .body = 1, .contact = 548, .surface = 0x2001, .origin = {1000, 500000, 4000}};
    int32_t feet[3] = {1000, 500000, 4000};
    for (unsigned j = 0; j < 3; j++) {
        read.origin[1] = feet[1] = 500000 - 1600 * (int)j;
        deck_sample(&local, &read, feet, 1000 + j * 20);
    }
    assert(local.frame.speed[1] == -800 && local.frame.passage == 1 && deck_valid(&local.frame));
    CTrack packets = {0};
    CPose sample = {.flags = CP_HERE,
                    .q = {0, 0, 0, 32767},
                    .clock = 1,
                    .hp = 10,
                    .capacity = 100,
                    .deck = local.frame};
    sample.deck.passage = 95;
    sample.deck.origin[1] += 4000;
    sample.xyz[0] = 13000;
    sample.xyz[2] = 4000;
    sample.xyz[1] = sample.deck.origin[1];
    sample.vel[1] = -800;
    assert(cp_append(&packets, &sample, 1, 2, 2000, 1000));
    sample.clock++;
    sample.deck.origin[1] -= 1600;
    sample.xyz[1] -= 1600;
    assert(cp_append(&packets, &sample, 1, 2, 2020, 1020));
    CPlayback view;
    float center[3] = {0};
    packets.queue = 30;
    assert(cp_play(&packets, 1040, center, &view));
    assert(view.deck.origin[1] == 500000 && view.xyz[1] == 500.f);
    /* 40ms queue behind a descending floor, plus a remote body
       currently trailing by 11 metres. No horizontal magnetism. */
    int32_t other[3] = {13000, 507800, 4000};
    PilotPose pose = {.world = {13, 500, 4}, .aim = {17, 501, 4}, .velocity = {0, -80, 0}};
    DeckLead lead = {0};
    assert(deck_present(&lead, &local, &view, feet, other, 1040, &pose));
    assert(fabs(pose.world[1] - 496.8) < .001 && pose.world[0] == 13
           && pose.aim[1] - pose.world[1] == 1);
    assert(lead.lag == 11000 && lead.advance == 0 && lead.delta == 3200);
    pose.world[1] = 500;
    pose.aim[1] = 501;
    assert(deck_present(&lead, &local, &view, feet, other, 1056, &pose) && lead.advance > 0
           && lead.advance < 1);
    view.deck.origin[0] += 8000;
    assert(!deck_present(&lead, &local, &view, feet, other, 1056, &pose));
    view.deck.origin[0] -= 8000;
    view.deck.speed[1] = 800;
    assert(!deck_present(&lead, &local, &view, feet, other, 1056, &pose));
    sample.clock++;
    sample.deck = (CDeck){0};
    assert(cp_append(&packets, &sample, 1, 2, 2040, 1041));
    assert(cp_play(&packets, 1042, center, &view) && !view.deck.surface);
    assert(!deck_present(&lead, &local, &view, feet, other, 1042, &pose));
    read.contact++;
    assert(!deck_sample(&local, &read, feet, 1060).surface);
    assert(!deck_sample(&local, &read, feet, 1080).surface
           && !deck_sample(&local, &read, feet, 1100).surface);
    sample.deck.speed[0] = 1;
    assert(!cp_valid(&sample));
    puts("Pilot support: descending ride, calibrated lag, adjacent floor, reversal, dismount and "
         "ordinary ground.");
}
