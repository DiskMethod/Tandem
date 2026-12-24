#ifndef TANDEM_SCRIPT_OUTPUTS_H
#define TANDEM_SCRIPT_OUTPUTS_H
/* A transient output is evidence, not a request to repeat a command. Reserve it only for an actual
 * local MAIN registration. The host's acknowledgement may arrive before or after that registration.
 * A second registration is distinct. */
#include "content/tables/campaign/ownership_routes.h"

bool story_owns_output(const Campaign *campaign, uint32_t entity, int32_t marker) {
    const Inputs *inputs = &story.input;
    uint64_t token = inputs->token;
    if (!campaign || campaign->host || !campaign->engine || !campaign->linked || !campaign->world
        || !campaign->synced || !campaign->guest || !campaign->epoch || !campaign->peer_epoch
        || !campaign->scene || campaign->scene != campaign->peer_scene
        || campaign->mission != campaign->peer_mission || !token || inputs->local != campaign->epoch
        || inputs->peer != campaign->peer_epoch || inputs->mission != campaign->mission
        || atomic_load(&bridge.active) != token || atomic_load(&bridge.encounter) != token)
        return false;
    const Area *area = bridge_area(token);
    if (!area || area != story_map(campaign->mission))
        return false;
    for (unsigned j = 0; j < sizeof(native_outputs) / sizeof(*native_outputs); j++) {
        const ScriptOutput *q = native_outputs + j;
        if (q->area != area->mst || marker < 0 || q->output != (uint32_t)marker
            || entity != 2100000000u + q->area * 10000u + q->object)
            continue;
        for (unsigned i = 0; i < area->n_input; i++) {
            const InputRule *rule = sensors + area->input + i;
            if (rule->event != q->producer || rule->slot != q->slot || rule->kind != BOSS_EFFECT
                || rule->test != 1 || rule->witness || rule->object != q->object
                || rule->threshold != q->wait || !ep_rule(rule))
                continue;
            uint64_t cycle = atomic_load(&bridge.cycle[i]);
            if ((cycle >> 8) != token || !(cycle & 255) || atomic_load(&bridge.active) != token)
                continue;
            if (campaign->report)
                campaign->report("story.output", rule->event, cycle & 255, q->output);
            return true;
        }
    }
    return false;
}
#endif
