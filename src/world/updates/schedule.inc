/* Budget movement and state changes across both pilots' areas of interest. */
/* Select both batches together so AP is not read twice for the same scheduling decision. Share only
 * priorities; verify the actor and area again at submission. */
#include "world/updates/airtime.h"
#include "world/controller/motion/basis.h"

static unsigned w_select_pulse(const Campaign *campaign, unsigned budget,
                               unsigned selected[W_POST_LIMIT]) {
    unsigned priority[W_POST_LIMIT] = {0}, n = 0, close = 0;
    if (!budget || budget > 2 * W_BURST)
        return 0;
    unsigned borrow = wp_allowance(campaign, budget + (budget == 2 * W_BURST ? 4 : 2));
    unsigned capacity = budget + 4 + borrow, band = 0;
    unsigned spare[2] = {0}, extras = 0;
    double cost[2] = {0};
    for (unsigned k = 0; k < ws.units; k++) {
        unsigned i = ws.active[k];
        WTrack *track = w_track(i);
        if (!track->ref.actor)
            continue;
        /* All authored health bars, not just the two bespoke phase
           controllers. Dormant placements retain the ordinary cadence. */
        bool concluding = w_recent(campaign->now, track->post_ap, 4200);
        bool boss = concluding
                    || ((w_bar(i) || w_driven[i] || w_special(campaign, w_slots[i]))
                        && (!track->sent || (track->phase & W_ACTIVE)));
        bool falling = (track->drains || track->terminal) && w_fall_window(campaign, i, track);
        unsigned interval = track->drains == 1           ? WD_CONFIRM
                            : falling                    ? (w_bar(i) || track->ref.ac ? 30 : 65)
                            : track->drains              ? WD_RENEW
                            : concluding                 ? W_PERIOD
                            : !track->sent               ? (track->sampled ? 200 : 1)
                            : boss                       ? 20
                            : !(track->phase & W_ACTIVE) ? 650
                            : (track->play.level || track->distance < WT_CLOSE * WT_CLOSE) ? 30
                            : track->distance < WP_MEDIUM * WP_MEDIUM                      ? 80
                                                                                           : 260;
        unsigned age = track->sampled && campaign->now >= track->sampled
                           ? (unsigned)fmin(60000., (double)(campaign->now - track->sampled))
                           : 60000;
        if (!age)
            continue;
        /* One contact may be followed by an independent scripted
           depletion and then a native mode transition. Reserve the
           next few observations without increasing the world budget. */
        if (atomic_load(&charge_changed[i])
            && atomic_exchange(&charge_changed[i], 0) == track->ref.handle)
            track->shield_observe = campaign->now;
        bool shield = !track->terminal && (track->phase & W_ACTIVE)
                      && w_recent(campaign->now, track->shield_observe, 72);
        /* A cheap liveness edge prioritizes AP changes over scenery. No
           decisions follow this prefilter without the full observation. */
        unsigned rank = age * 1000u / interval;
        bool altered =
                 track->rush || shield
                 || ((track->phase & W_ACTIVE) && track->movement.kind != track->movement.sent),
             zero = false, heavy = false;
        /* On a 36–60 Hz host a recent movement sample must not hide a
           zero until the following turn. At most the preceding batch
           needs the extra scalar read. Never spend a full early visit
           on chip damage alone. */
        bool early = age >= W_PERIOD && (track->phase & W_ACTIVE);
        if (track->sent && (track->applied_hp || track->terminal)
            && (age >= 30 || track->rush || early)) {
            TandemRead read = campaign->read;
            uint32_t hp;
            if (GET(track->ref.data, 0x278, hp) && hp != track->applied_hp) {
                zero = !hp;
                heavy = hp < track->applied_hp && track->applied_hp - hp >= track->applied_hp / 16;
                altered = altered || zero || heavy || age >= 30;
            }
        }
        if (!altered && av_closing(campaign, track, age))
            altered = zero = true;
        unsigned demand = ob_pressure(campaign, i, track, age);
        unsigned recovery = wl_pressure(campaign, i, age);
        if (recovery > demand)
            demand = recovery;
        /* A discrete native wake-up can happen just after a 650 ms
           parked-body check. Revisit promptly, never ahead of terminal
           work or a first discovery and still inside the usual budget. */
        if (w_alerted(campaign, i) && !track->terminal && !track->drains && age >= W_PERIOD
            && (track->sampled < ws.alert[i] || (!(track->phase & W_ACTIVE) && age >= 95))) {
            unsigned wake = 7000000u + age + 275;
            if (wake > demand)
                demand = wake;
        }
        if (age < interval && !altered && !demand) {
            /* Nothing due? Fill otherwise unused places with up to two
               moving subjects nearest the joining camera. A spare is
               never ranked against a due actor, and doesn't increase
               the batch budget, cadence cap or worst-case row count. */
            if (age >= W_PERIOD && track->pace.priority && (track->phase & W_ACTIVE)
                && w_recent(campaign->now, track->pace.displaced, 130) && !track->inert
                && !track->terminal && !w_driven[i] && !w_proxy(i)) {
                double d = w_distance(track->pace.position, wt_viewer(campaign));
                unsigned at = 0;
                while (at < extras && cost[at] <= d)
                    ++at;
                if (at < 2) {
                    if (!at && extras) {
                        spare[1] = spare[0];
                        cost[1] = cost[0];
                    }
                    spare[at] = i;
                    cost[at] = d;
                    if (extras < 2)
                        ++extras;
                }
            }
            continue;
        }
        /* Convert visibility, repeats and AP changes to offsets on ONE
           age scale. A hot squad gets a head start but cannot permanently
           evict older bodies, dormant spawns or newly admitted actors. */
        if (!track->sent && !track->sampled)
            rank = 8000000u + age;
        else if (track->drains == 1)
            rank = 8500000u + age;
        /* Four close opponents are the visual foreground on the copy
           that needs received positions. A plain weighting stops working
           in a crowd when every overdue contender reaches the age lane.
           Never displace admissions, first drains or zero-AP edges. */
        else if (altered || boss)
            rank = 7000000u + age + (shield ? 550u : heavy ? 430u : boss ? 205u : 145u);
        else if (track->play.level && interval == 30) {
            if (track->play.level == 1)
                ++close;
            else if (track->play.level == 2)
                ++band;
            rank = 7000000u + wp_rank(track, age);
        } else if (track->pace.priority && interval == 30) {
            ++close;
            rank = 7000000u + age + 360u;
        } else if (track->pace.nearby && interval == 30) {
            /* Even in a crowded scene, moving actors need two sufficiently close observations to
             * sustain ordinary motion. */
            ++band;
            rank = 7000000u + age + 260u;
        } else if (track->phase & W_ACTIVE) {
            if (age >= 185)
                rank = 7000000u + age;
        } else if (age >= interval)
            rank = 7000000u + age - interval + 170;
        /* Ramp towards the ordinary renewal limit. Moving the whole
           background to the head of the line in one frame can starve
           exactly the next locomotion sample a close actor needs. */
        if (ws.audience.count && track->sent && !track->drains && (track->phase & W_ACTIVE)
            && age > WP_RENEW) {
            unsigned renew = 7000000u + age + 2 * (age - WP_RENEW);
            if (ws.audience.spill && age > 300)
                renew += 3 * (age - 300);
            if (renew > rank)
                rank = renew;
        }
        if (wp_departed(track, campaign->now) && rank < 7000310u + age)
            rank = 7000310u + age;
        unsigned renewal = ob_background(track, age);
        if (renewal > rank)
            rank = renewal;
        if (demand > rank)
            rank = demand;
        if (zero)
            rank = 9000000u + age;
        unsigned j = n;
        while (j && priority[j - 1] < rank)
            j--;
        if (j == capacity)
            continue;
        if (n < capacity)
            n++;
        for (unsigned v = n - 1; v > j; v--) {
            priority[v] = priority[v - 1];
            selected[v] = selected[v - 1];
        }
        priority[j] = rank;
        selected[j] = i;
    }
    /* Two front seats can borrow two places. Only on a slow host
       (full second batch) may actual second-line movers borrow up to
       two more. Keep all packet sizes and the three-batch ceiling.
       Do not consume a single reserve for discretionary refreshes. */
    unsigned cap = budget + (close < 2 ? close : 2);
    if (budget == 2 * W_BURST)
        cap += band < 2 ? band : 2;
    if (n > cap && borrow) {
        if (borrow > n - cap)
            borrow = n - cap;
        cap += borrow;
        ws.audience.borrowed += borrow;
    }
    for (unsigned j = 0; j < extras && n < budget; j++) {
        selected[n++] = spare[j];
        ++ws.spares;
    }
    return n < cap ? n : cap;
}
