/* Validate incoming snapshots before queuing work for the game thread. */
/* ----- Typed receive side: no engine calls or peer-supplied references. ----- */
static bool w_receive_limbs(const Campaign *campaign, const WHeader *header, const uint8_t *data,
                            size_t n, uint32_t lag);
static bool w_receive_armor(const Campaign *campaign, const WHeader *header, const uint8_t *data,
                            size_t n, uint32_t lag, uint64_t sample);
static bool w_receive_lookout(const Campaign *campaign, const WHeader *header, const uint8_t *src,
                              size_t n, uint32_t lag);
#include "world/controller/scheduling/demand.h"
#include "network/flow.h"
#include "world/actors/directory.h"
#include "world/updates/ownership_plan.h"

bool world_receive_aged(const Campaign *campaign, uint16_t type, const void *data, size_t n,
                        uint32_t lag, uint64_t sample) {
    if (!data || !w_session(campaign)
        || (campaign->host && type != W_OBJECTIVE && type != W_LOOKOUT && type != W_NEED
            && type != AL_VIEW && type != AL_QUERY && type != TC_DELIVERY && type != TC_RECOVER)
        || n < sizeof(WHeader) || n > 1000 || type < W_MOTION || type > TC_RECOVER)
        return false;
    WHeader header;
    memcpy(&header, data, sizeof(header));
    bool steer = (type == W_MOTION || type == W_EDGE) && header.unused == WD_DIRECTION;
    if (header.source != campaign->peer_epoch || header.destination != campaign->epoch
        || header.scene != campaign->peer_scene || header.version != W_VERSION || !header.serial
        || !header.count || (header.unused && !steer))
        return false;
    const uint8_t *src = (const uint8_t *)data + sizeof(header);
    if (type == TC_DIRECTORY || type == TC_RECOVER)
        return wl_receive(campaign, type, &header, src, n - sizeof header, lag, sample);
    if (type == AL_QUERY)
        return al_query(campaign, &header, src, n - sizeof(header), lag, sample);
    if (type == TC_ROSTER)
        return or_accept_plan(campaign, &header, src, n - sizeof(header), lag, sample);
    if (type == TC_DELIVERY)
        return or_accept_delivery(campaign, &header, src, n - sizeof(header), lag, sample);
    if (type == AL_VIEW)
        return al_receive(campaign, &header, src, n - sizeof(header), lag, sample);
    if (type == OD_DRIVE) {
        if (campaign->host)
            return false;
        if (!od_decode(od.inbox, campaign->mission, &header, src, n - sizeof(header), campaign->now,
                       lag, sample))
            return false;
        od.rx += header.count;
        if (lag > OD_LAG)
            od.wait += header.count;
        return true;
    }
    if (type == W_NEED)
        return wp_receive(campaign, &header, src, n - sizeof(header), lag);
    if (type == W_LOOKOUT)
        return w_receive_lookout(campaign, &header, src, n - sizeof(header), lag);
    if (campaign->host)
        return w_receive_step(campaign, &header, src, n - sizeof(header), lag);
    if (type == W_OBJECTIVE)
        return w_receive_objectives(campaign, &header, src, n - sizeof(header));
    if (type == W_TOTALS)
        return w_receive_totals(campaign, &header, src, n - sizeof(header));
    if (type == W_LIMBS)
        return w_receive_limbs(campaign, &header, src, n - sizeof(header), lag);
    if (type == W_ARMOR || type == W_PHASE)
        return w_receive_armor(campaign, &header, src, n - sizeof(header), lag, sample);
    bool impacts = type == W_IMPACT;
    size_t stride = impacts ? sizeof(WImpact) : sizeof(WFrame);
    if (header.count > (impacts ? 6 : W_BURST)
        || n != sizeof(header) + (stride + steer) * header.count)
        return false;
    const uint8_t *directions = steer ? src + stride * header.count : NULL;
    unsigned ids[W_BURST];
    /* Validate the whole message before moving any watermark. Unaligned
       transport buffers are fine; wire structs have no pointer fields. */
    for (unsigned j = 0; j < header.count; j++) {
        uint64_t key;
        if (impacts) {
            WImpact a;
            memcpy(&a, src + stride * j, stride);
            if (!a.frame || a.frame >= header.serial || !w_impact_ok(&a))
                return false;
            key = a.key;
        } else {
            WFrame frame;
            memcpy(&frame, src + stride * j, stride);
            if (!w_frame_ok(&frame) || (frame.focus > W_PARTNER && w_find(frame.focus) < 0))
                return false;
            if (frame.flags & W_WITHDRAWN) {
                int site = w_find(frame.key);
                if (type != W_EDGE || site < 0 || !al_ordinary(wl.map, (unsigned)site))
                    return false;
            }
            if (directions && directions[j]
                && (!(frame.flags & W_ACTIVE) || (frame.flags & W_ACS_HELD)
                    || !steer_code(directions[j])))
                return false;
            if (frame.flags & (W_DRAINED | W_SETTLING)) {
                int slot = w_find(frame.key);
                if (slot < 0 || w_proxy((unsigned)slot)
                    || ((frame.flags & W_SETTLING) && w_driven[slot]))
                    return false;
            }
            key = frame.key;
        }
        int i = w_find(key);
        if (i < 0)
            return false;
        for (unsigned k = 0; k < j; k++)
            if (ids[k] == (unsigned)i)
                return false;
        ids[j] = (unsigned)i;
    }
    for (unsigned j = 0; j < header.count; j++) {
        WRemote *t = w_remote(ids[j]);
        if (impacts) {
            WImpact p;
            memcpy(&p, src + stride * j, stride);
            if (p.frame <= w_track(ids[j])->resume_floor || header.serial <= t->gauge
                || p.lifetime < t->latest.lifetime
                || (p.lifetime == t->impact.lifetime && p.frame < t->impact.frame)
                || p.lifetime < t->impact.lifetime) {
                ws.stale++;
                continue;
            }
            if (p.frame > t->frame)
                ++ws.timing.gauges;
            t->impact = p;
            t->gauge = header.serial;
            t->gauge_time = w_sample_at(campaign->now, lag);
        } else {
            WFrame f;
            memcpy(&f, src + stride * j, stride);
            /* Ordered within each channel is not ordered across channels.
               A later dormancy or stale positive AP must not erase a
               terminal receipt. A stock revival uses a new lifetime. */
            if (header.serial <= t->frame || f.lifetime < t->latest.lifetime
                || !wl_accepts(ids[j], &f, header.serial)
                || (t->latest.lifetime == f.lifetime && (t->latest.flags & W_DEFEAT)
                    && !(t->latest.flags & W_HIDDEN)
                    && (!(f.flags & W_DEFEAT) || (f.flags & W_HIDDEN)))) {
                ws.stale++;
                continue;
            }
            unsigned mover = (f.flags & W_MOVER_MASK) >> W_MOVER_SHIFT;
            f.flags &= ~W_MOVER_MASK;
            bool handoff = t->frame
                           && (t->mover != mover || t->latest.lifetime != f.lifetime
                               || t->latest.placement != f.placement);
            md_received(campaign, ids[j], t, &f, mover, header.serial);
            /* Revoke immediately on a changed or retired owner, even if
               the local actor cannot consume that row until another tick. */
            uint32_t intent = w_intent_age(campaign, sample, lag);
            if (t->latest.lifetime != f.lifetime || f.focus != t->latest.focus
                || intent >= W_AUTH_MS || !(f.flags & W_ACTIVE) || !f.health || lag >= W_POSE_MS
                || !w_recent(campaign->now, w_motion_at(t), W_AUTH_MS))
                w_bias_drop(ids[j]);
            if (handoff || t->latest.lifetime != f.lifetime
                || !w_recent(campaign->now, t->when, W_VITAL_MS)) {
                t->series = 1;
                t->before = 0;
                t->prior_lag = 0;
                t->prior_frame = 0;
                t->previous = (WFrame){0};
            } else {
                t->previous = t->latest;
                t->before = t->when;
                t->prior_lag = t->lag;
                t->prior_frame = t->frame;
                if (t->series < UINT32_MAX)
                    t->series++;
            }
            if (t->latest.lifetime != f.lifetime) {
                t->held = false;
                t->reaction_edge = header.serial;
                t->vital_edge = 0;
            } else if ((f.flags & W_ACTIVE) && f.health != t->latest.health)
                t->vital_edge = header.serial;
            if ((f.flags & W_ACS_KNOWN) && t->held != !!(f.flags & W_ACS_HELD)) {
                md_yield(ids[j]);
                t->reaction_edge = header.serial;
                t->held = !!(f.flags & W_ACS_HELD);
            }
            if (f.lifetime != t->latest.lifetime || !(f.flags & W_ACTIVE) || (f.flags & W_ACS_HELD)
                || lag >= W_POSE_MS || t->latest.placement != f.placement)
                steer_retire(ids[j]);
            t->direction = directions && !md_owned(mover) ? directions[j] : 0;
            if (handoff || md_owned(mover) || w_driven[ids[j]] || w_proxy(ids[j])
                || lag >= W_POSE_MS)
                t->glide.count = 0;
            else if (wg_push(&t->glide, &t->latest, &f, sample, w_sample_at(campaign->now, lag))) {
                ++ws.reseeded;
                steer_retire(ids[j]);
            }
            if (t->glide.count)
                t->glide.point[t->glide.count - 1].direction = t->direction;
            t->latest = f;
            t->frame = header.serial;
            t->when = campaign->now;
            t->lag = lag;
            t->intent = intent;
            t->sender_time = sample;
            wl_record(campaign, ids[j], &f, header.serial, w_motion_at(t));
            wp_motion(ids[j], t);
            if (!md_owned(mover))
                steer_arrival(ids[j], t, campaign->now);
        }
        ++ws.rx;
    }
    return true;
}
