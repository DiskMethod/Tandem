#ifndef TANDEM_DELIVERY_POLICY_H
#define TANDEM_DELIVERY_POLICY_H

#include "pilot/streams/fire_status.h"
#include <stdbool.h>
#include <stdint.h>

/* Local outcomes, not message kinds. Keep the diagnostic numbers stable.
   Values below 100 are the native projection stages in fire_status.h. */
enum DeliveryStatus {
    CS_WRONG_OWNER = 101,
    CS_NO_PERMIT = 102,
    CS_NO_POSITION = 103,
    CS_BAD_TRANSFORM = 104,
    CS_TOO_DISTANT = 105,
    CS_POOL_UNAVAILABLE = 106,
    CS_HOLD_LOCAL = 107,
    CS_CHECK_LOCAL = 108,
    CS_GRAPH_OWNED = 109
};

enum DeliveryDecision {
    DELIVERY_COMPLETE,      // Accepted or already owned locally. Never submit again.
    DELIVERY_ORIGINAL_TIME, // No early submission. The original deadline still applies.
    DELIVERY_OBSERVE,       // Wait for a native counterpart, not a second submission.
    DELIVERY_RETRY,         // Brief grace period for a missing prerequisite.
    DELIVERY_DECLINED
};

enum { DELIVERY_RETRY_MS = 65 };

/* Elapsed time is measured from the original deadline. Never extend it
   when retrying. A graph-owned action can span many samples but must not
   create any independent projections, even when its effect is invisible. */
static inline enum DeliveryDecision delivery_decision(unsigned status, bool early,
                                                      uint64_t elapsed_ms) {
    if (early && (status < NF_REMOTE || (status >= CS_NO_PERMIT && status <= CS_POOL_UNAVAILABLE)))
        return DELIVERY_ORIGINAL_TIME;
    if (status == CS_CHECK_LOCAL)
        return DELIVERY_OBSERVE;
    if (status == NF_ACCEPTED || status == CS_HOLD_LOCAL || status == CS_GRAPH_OWNED)
        return DELIVERY_COMPLETE;
    if (!early && elapsed_ms < DELIVERY_RETRY_MS
        && (status == CS_NO_PERMIT || status == CS_NO_POSITION || status == NF_OWNER
            || status == CS_POOL_UNAVAILABLE))
        return DELIVERY_RETRY;
    return DELIVERY_DECLINED;
}

#endif
