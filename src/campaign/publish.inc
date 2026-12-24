/* Send snapshots on change, with bounded refreshes for the slow peer. */
/* Separate a long round trip from an actual stall. When both streams
   show a long route, send the next replaceable snapshot sooner instead
   of building a queue of reliable copies behind a late one. Arrival
   time can change delivery cadence, never the permission to play. */
static bool long_route(const Campaign *campaign, uint64_t gap) {
    return story.me.duo.state == DUO_FLYING && gap >= 3 * HEARTBEAT && gap < DUO_HICCUP
           && recent(campaign->now, campaign->pose_data, DUO_HICCUP)
           && !recent(campaign->now, campaign->pose_data, 3 * HEARTBEAT);
}

#include "campaign/progress/last_pilot.h"
#include "campaign/events/encounter_sync.inc"
#include "campaign/events/script_outputs.inc"

static void publish_story(const Campaign *campaign) {
    uint64_t gap = duo_silence(&story.departure, campaign->now);
    bool paced = long_route(campaign, gap);
    unsigned interval = paced ? HEARTBEAT / 2 : HEARTBEAT;
    if (!campaign->send || (!story.urgent && recent(campaign->now, story.tx, interval)))
        return;
    /* Keep sequence monotonic over a one-sided reconnection to the same
       room. Otherwise the still-connected pilot would reject new votes. */
    if (++next_frame == 0)
        ++next_frame;
    story.me.seq = next_frame;
    if (duo_motion_activity(story.me.duo.activity) && story.me.duo.state != DUO_FLYING)
        story.me.duo.activity = DUO_FLIGHT;
    /* A stalled acknowledgement still gets a reliable retry, at most
       once per two original heartbeat intervals. Urgent changes always
       keep their reliable path. Never extend either loss deadline. */
    bool probe = gap >= 3 * HEARTBEAT && gap < DUO_HICCUP
                 && (!paced || !recent(campaign->now, story.departure.advanced_at, 3 * HEARTBEAT))
                 && !recent(campaign->now, story.last_probe, 2 * HEARTBEAT);
    StoryFrame loss;
    const StoryFrame *payload = &story.me;
    if (last_pilot_echo(campaign)) {
        loss = story.me;
        loss.defeat = story.last_ap.ko;
        if (terminal_echo(&loss))
            payload = &loss;
    }
    if (payload == &story.me && ep_publish(campaign, &loss))
        payload = &loss;
    if (campaign->send(STORY_PACKET, payload, sizeof *payload, story.urgent || probe)) {
        wave_extend(campaign, payload);
        if (story.me.defeat && !story.loss_sent)
            story.loss_sent = story.me.seq;
        if (probe)
            story.last_probe = campaign->now;
        tc_stamp(&story.flight_receipts, story.me.seq, campaign->now, false);
        story.tx = campaign->now;
        story.urgent = false;
    }
}
