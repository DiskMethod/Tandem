/* The same heartbeat that proves the room must not renew motion. The
   worker can wake a paused engine; it is not a second physics thread. */
static void active_motion(void) {
    flight(2010);
    for (unsigned j = 0; j < 12; j++) {
        clock_ms += 40;
        for (unsigned k = 0; k < 2; k++) {
            Fixture *f = &rigs[k];
            f->guest.handle = 114 + k;
            f->c.guest = &f->guest;
            f->c.synced = true;
            f->c.pose_path = f->c.pose_data = clock_ms - 35;
            step(k, 0);
        }
    }
    for (unsigned k = 0; k < 2; k++) {
        select_rig(k);
        assert(story.motion.armed && story_simulation(&active->c));
    }
}

static unsigned phase_packets, phase_reliable;

static bool count_snapshot(uint16_t type, const void *buf, size_t size, bool reliable) {
    assert(type == STORY_PACKET && size == sizeof(StoryFrame) && frame_valid(buf));
    phase_packets++;
    phase_reliable += reliable;
    return true;
}

static void contact_pacing(void) {
    active_motion();

    enum {
        LINK_FAST,
        POSETIME_ONLY,
        STORY_ONLY,
        TWO_SLOW,
        STORY_STOPPED,
        EXACT_LIMIT,
        POSE_GONE,
        URGENT,
        AFTER_PROBE,
        PROFILE_COUNT
    };

    for (unsigned k = 0; k < PROFILE_COUNT; k++) {
        select_rig(0);
        Campaign c = active->c;
        c.send = count_snapshot;
        c.now = clock_ms + 3000;
        c.pose_data = c.now
                      - (k == LINK_FAST || k == STORY_ONLY ? 40
                         : k == POSE_GONE                  ? DUO_HICCUP
                                                           : 360);
        DuoDeparture *d = &story.departure;
        d->confirmed = c.now
                       - (k == LINK_FAST || k == POSETIME_ONLY ? 40
                          : k == EXACT_LIMIT                   ? DUO_HICCUP
                                                               : 360);
        d->heard = c.now - 20;
        d->advanced_at = c.now - (k == STORY_STOPPED || k == AFTER_PROBE ? 400 : 40);
        story.last_probe = k == AFTER_PROBE ? c.now - 150 : 0;
        story.urgent = k == URGENT;
        story.tx = c.now - (k == URGENT ? 1 : HEARTBEAT / 2);
        uint64_t confirmed = d->confirmed, heard = d->heard;
        phase_packets = phase_reliable = 0;
        publish_story(&c);
        publish_story(&c);
        assert(phase_packets
               == (k == TWO_SLOW || k == STORY_STOPPED || k == URGENT || k == AFTER_PROBE));
        assert(phase_reliable == (k == STORY_STOPPED || k == URGENT));
        assert(confirmed == d->confirmed && heard == d->heard);
        if (k == EXACT_LIMIT)
            assert(!story_approved(&c));
    }
    puts("Cadence: no extra LAN traffic, two slow paths, confirmed progress, probe limits and "
         "urgent changes.");
}

static void contact_cases(void) {
    contact_pacing();
    unsigned exempt = 0;
    for (unsigned who = 0; who < 2; who++) {
        active_motion();
        for (unsigned test = 0; test < 13; test++) {
            select_rig(who);
            Campaign c = active->c;
            CandidateIdentity other = active->guest;
            switch (test) {
                case 0:
                    story.me.pause = 1;
                    break;
                case 1:
                    story.peer.pause = 1;
                    break;
                case 2:
                    story.me.down = 1;
                    break;
                case 3:
                    story.peer.down = 1;
                    break;
                case 4:
                    story.me.film = 1;
                    break;
                case 5:
                    story.peer.reel.phase = REEL_PLAY;
                    break;
                case 6:
                    story.input.reader.waiting = true;
                    break;
                case 7:
                    story.peer.reading.page = READ_ARCHIVE | 8;
                    break;
                case 8:
                    ++c.peer_scene;
                    break;
                case 9:
                    ++c.peer_epoch;
                    break;
                case 10:
                    ++other.handle;
                    c.guest = &other;
                    break;
                case 11:
                    story.me.outcome.edges = ESD_CLEAR;
                    break;
                default:
                    story.peer.duo.state = DUO_LOADING;
                    break;
            }
            c.now += DUO_GRACE + 200;
            contact_tick(&c);
            assert(!story.motion.armed && !story_check_motion() && !story.departure.interrupted);
            ++exempt;
        }
        /* One endpoint stops confirming. In this fixture the other
           keeps receiving genuine evidence until the native wait opens. */
        for (unsigned n = 0; n < 12; n++) {
            clock_ms += 120;
            rigs[!who].c.pose_path = rigs[!who].c.pose_data = clock_ms - 32;
            step(0, 0);
            step(1, 0);
        }
        for (unsigned k = 0; k < 2; k++) {
            select_rig(k);
            assert(story_approved(&active->c) && !story_simulation(&active->c));
            assert(control.waiting && !bridge.active && bridge.listening);
            assert((story.me.duo.activity == DUO_BUFFERING) == (k == who));
            active->c.engine = false;
            active->c.synced = false;
            active->c.guest = NULL;
            active->c.pose_path = clock_ms;
        }
        spin(3);
        for (unsigned k = 0; k < 2; k++) {
            select_rig(k);
            assert(!control.waiting);
            if (k == who)
                assert(!story_simulation(&active->c) && story.motion.wake);
            active->c.engine = true;
            active->c.synced = true;
            active->c.guest = &active->guest;
            active->c.pose_data = active->c.pose_path = clock_ms;
        }
        spin(3);
        for (unsigned k = 0; k < 2; k++) {
            select_rig(k);
            assert(!control.waiting && bridge.active && story_simulation(&active->c));
        }
        /* After a sustained motion failure, even a healthy returned
           stream must not silently restart or re-admit this old world. */
        spin(90);
        for (unsigned k = 0; k < 2; k++) {
            select_rig(k);
            assert(!story_approved(&active->c) && story.me.duo.state == DUO_RECOVER);
            assert(!active->retries && control.waiting && !bridge.active);
            active->c.pose_data = active->c.pose_path = clock_ms;
            active->c.engine = false;
        }
        spin(3);
        assert(!admitted(0) && !admitted(1));
        cycle(CAMPAIGN_RESTART, 0);
        spin(4);
        cycle(0, CAMPAIGN_CONFIRM);
        spin(4);
        for (unsigned k = 0; k < 2; k++) {
            assert(!rigs[k].controls.waiting && !rigs[k].retries);
            rigs[k].c.engine = true;
        }
        spin(8);
        assert(rigs[0].retries == 1 && rigs[1].retries == 1);
    }
    assert(exempt == 26);
    puts("Motion: 26 phase/owner exclusions; one-way hold, no reflected hold, real wake and voted "
         "regroup both ways.");
    /* A shared pause, even much longer than the contact lease, is not
       itself a disconnect. Nor may a resume forgive missing poses. */
    for (unsigned back = 0; back < 2; back++) {
        active_motion();
        for (unsigned k = 0; k < 2; k++)
            rigs[k].c.synced = false;
        cycle(CAMPAIGN_PAUSE, 0);
        for (unsigned k = 0; k < 2; k++)
            rigs[k].c.engine = false;
        spin(140);
        for (unsigned k = 0; k < 2; k++) {
            select_rig(k);
            assert(story.me.opened && story.motion.suspended && !story.departure.interrupted);
        }
        cycle(0, CAMPAIGN_PAUSE);
        for (unsigned j = 0; j < 100; j++) {
            for (unsigned k = 0; k < 2; k++) {
                Campaign *c = &rigs[k].c;
                c->engine = !rigs[k].controls.waiting;
                if (back && j >= 15) {
                    c->pose_path = clock_ms + 80;
                    if (c->engine)
                        c->pose_data = c->pose_path;
                    c->synced = c->engine;
                }
            }
            spin(1);
            if (j == 12)
                for (unsigned k = 0; k < 2; k++) {
                    select_rig(k);
                    assert(control.waiting && !story_simulation(&active->c) && !bridge.active);
                    assert(!story.departure.interrupted && story.motion.proof < clock_ms - 16000);
                }
        }
        for (unsigned k = 0; k < 2; k++) {
            select_rig(k);
            assert(!!story_simulation(&active->c) == !!back && !active->retries);
            if (back)
                assert(story.motion.armed && !control.waiting && !story.motion.excluded);
            else
                assert(story.me.duo.state == DUO_RECOVER && control.waiting);
        }
    }
    puts("Resume: a long intentional pause is free; resumed contact still needs two real pilots.");
}
