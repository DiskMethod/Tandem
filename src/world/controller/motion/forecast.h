#ifndef TANDEM_STATION_FORECAST_H
#define TANDEM_STATION_FORECAST_H

/* Motion prediction uses controller feedback, not an additional command stream. */
enum { OU_APPLY = 1 };

/* The source is the already accepted ODDrive. The
   local campaign owns the class, real target, map frame and lease. No
   extra aim/trigger delivery on interpolated or repeated positions. */
static void ou_plan(const Campaign *campaign, unsigned i, const ODInbox *inbox, ODLease *lease) {
    const WTrack *track = w_track(i);
    const WFrame *frame = &w_remote(i)->latest;
    const ODDrive *drive = &inbox->data;
    if ((frame->flags & (W_ACS_HELD | W_HIDDEN | W_SETTLING | W_DRAINED | W_DEFEAT))
        || frame->lifetime != drive->life || frame->placement != drive->pose.placement)
        return;
    uint64_t stamp = steer_clock();
    unsigned ms = of_span(campaign->showtime, campaign->now, inbox->last_sample,
                          w_sample_at(inbox->seen, inbox->lag), OD_LAG);
    if (!stamp || ms > OD_LAG)
        return;
    OURequest p = {.stamp = stamp,
                   .life = drive->life,
                   .area = lease->pose.area,
                   .placement = drive->pose.placement};
    p.frame = (OUFrame){.sent = inbox->last_sample,
                        .serial = inbox->sequence,
                        .age = ms,
                        .kind = lease->ref.ac                    ? OU_FLIGHT
                                : of_profile(campaign, i, track) ? OU_SEQUENCE
                                                                 : OU_WALK};
    for (int k = 0; k < 3; k++) {
        p.frame.point[k] = drive->pose.point[k] + 1000. * campaign->center[k];
        p.reference[k] = frame->point[k] + 1000. * campaign->center[k];
    }
    lease->course = p;
}
#endif
