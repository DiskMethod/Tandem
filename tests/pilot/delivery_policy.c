/* Model the decision after a local attempt. No actor, frame or game is needed. */
#include "pilot/weapons/delivery_policy.h"
#include <assert.h>
#include <stdio.h>

static void one_shot_outcomes(void) {
    for (unsigned early = 0; early <= 1; ++early) {
        assert(delivery_decision(CS_GRAPH_OWNED, early, 0) == DELIVERY_COMPLETE);
        assert(delivery_decision(CS_HOLD_LOCAL, early, 0) == DELIVERY_COMPLETE);
        assert(delivery_decision(NF_ACCEPTED, early, 0) == DELIVERY_COMPLETE);
        assert(delivery_decision(NF_REMOTE, early, 0) == DELIVERY_DECLINED);
        assert(delivery_decision(NF_PREVIEW, early, 0) == DELIVERY_DECLINED);
        assert(delivery_decision(CS_WRONG_OWNER, early, 0) == DELIVERY_DECLINED);
        assert(delivery_decision(CS_CHECK_LOCAL, early, 0) == DELIVERY_OBSERVE);
        assert(delivery_decision(999, early, 0) == DELIVERY_DECLINED);
    }
}

static void pre_submission_only(void) {
    for (unsigned step = NF_NONE; step < NF_REMOTE; ++step)
        assert(delivery_decision(step, true, 0) == DELIVERY_ORIGINAL_TIME);
    /* Missing prerequisites can be transient. A bad transform found at
       the actual deadline, by contrast, does not become a second shot. */
    const unsigned temporary[] = {CS_NO_PERMIT, CS_NO_POSITION, NF_OWNER, CS_POOL_UNAVAILABLE};
    for (unsigned i = 0; i < sizeof temporary / sizeof *temporary; ++i) {
        assert(delivery_decision(temporary[i], true, 0) == DELIVERY_ORIGINAL_TIME);
        assert(delivery_decision(temporary[i], false, 0) == DELIVERY_RETRY);
        assert(delivery_decision(temporary[i], false, DELIVERY_RETRY_MS - 1) == DELIVERY_RETRY);
        assert(delivery_decision(temporary[i], false, DELIVERY_RETRY_MS) == DELIVERY_DECLINED);
    }
    assert(delivery_decision(CS_BAD_TRANSFORM, true, 0) == DELIVERY_ORIGINAL_TIME);
    assert(delivery_decision(CS_BAD_TRANSFORM, false, 0) == DELIVERY_DECLINED);
    assert(delivery_decision(CS_TOO_DISTANT, false, 0) == DELIVERY_DECLINED);
}

int main(void) {
    one_shot_outcomes();
    pre_submission_only();
    puts("One owner per effect: no resubmission after a native attempt or local action.");
    return 0;
}
