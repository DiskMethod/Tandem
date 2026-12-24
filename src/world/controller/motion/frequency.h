#ifndef TANDEM_STATION_FREQUENCY_H
#define TANDEM_STATION_FREQUENCY_H
/* The first eight to show to a player need not be the first eight
   who need game simulation time. A controller that has just crossed an
   area can be running at 1/30 cadence even while the on-screen targets
   are already at full rate. Use the original set of candidates and the
   original number of inspections, not a second actor sampling pass. */
static bool af_resident(const Campaign *, unsigned, const WTrack *);

typedef struct {
    double cost;
    unsigned tier, index;
    bool remote;
} AFVisit;

typedef struct {
    AFVisit row[WT_SLOTS];
    unsigned count;
} AFWork;

static inline void af_plan(AFWork *work, const Campaign *campaign, unsigned i, double cost,
                           bool remote, unsigned interest) {
    WTrack *track = w_track(i);
    unsigned tier = 2;
    if (track->distance > WT_CLOSE * WT_CLOSE && !w_bar(i))
        tier = 3;
    else if ((interest & (WP_LOCK | WP_SHOT | WP_THREAT)) || w_bar(i))
        tier = 0;
    else if (remote && track->distance <= WT_FRONT * WT_FRONT && af_resident(campaign, i, track))
        tier = 1;
    unsigned k = work->count;
    while (k
           && (work->row[k - 1].tier > tier
               || (work->row[k - 1].tier == tier && work->row[k - 1].cost > cost)))
        k--;
    if (k == WT_SLOTS)
        return;
    if (work->count < WT_SLOTS)
        work->count++;
    for (unsigned j = work->count - 1; j > k; j--)
        work->row[j] = work->row[j - 1];
    work->row[k] = (AFVisit){cost, tier, i, remote};
}

static inline void af_service(const Campaign *campaign, const AFWork *work) {
    for (unsigned j = 0; j < work->count; j++)
        wt_inspect(campaign, work->row[j].index, work->row[j].remote);
}
#endif
