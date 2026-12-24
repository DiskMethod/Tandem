#ifndef TANDEM_FIRE_STATUS_H
#define TANDEM_FIRE_STATUS_H

/* Ordered progress of one native projection. On reaching NF_REMOTE the
   game has been given the request; even a negative result is terminal. */
enum NrFireStep {
    NF_NONE,
    NF_SOURCE,
    NF_TARGET,
    NF_LOOKUP,
    NF_OWNER,
    NF_VALID,
    NF_EXPAND,
    NF_GEOMETRY,
    NF_REMOTE,
    NF_PREVIEW,
    NF_ACCEPTED
};

#endif
