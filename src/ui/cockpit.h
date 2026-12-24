#ifndef TANDEM_CAMPAIGN_UI_H
#define TANDEM_CAMPAIGN_UI_H
#include "runtime/context.h"
#include "campaign/campaign.h"
#include "network/transport.h"

enum {
    WING_HOME = 1,
    WING_HOST,
    WING_JOIN,
    WING_ACTIVE,
    WING_CONFIRM_LEAVE,
    WING_MISSION,
    WING_POINTS,
    WING_CONFIRM_POINT,
    WING_CONFIRM_RETURN,
    WING_DIRECTORY,
    WING_HOSTING,
    WING_REVIEW,
    WING_WAITING,
    WING_INVITE,
    WING_CONFIRM_INVITE,
    WING_DIRECT
};

enum { CO_ROWS = 7 };

typedef struct {
    unsigned revision, layout;
    unsigned ap, capacity, impact, latency;
    unsigned page, rows, selected, disabled, mark, range;
    unsigned friend_page, friend_pages;
    float u, v; /* HUD fractions, sampled at presentation, not a menu layout */
    bool compact, connected, pad, warning, down, hidden;
    bool bearing, pages, pointer, host, small, rear, casualty;
    uint64_t wait_ticket; /* exact local wait for the visible control */
    uint64_t skip_ticket, local_epoch, peer_epoch;
    StoryOffer offer;
    StoryDecision decision, checkpoint;
    PointID points[CO_ROWS]; /* identify the rendered row, not its ordinal */
    int mx, my;
    int angle, altitude, edge_angle; /* fine angle at presentation; art is quantized */
    char head[64], summary[144], hint[168], foot[144], label[CO_ROWS][96], detail[CO_ROWS][60];
    char compass[80], callsign[64];
} WingPanel;

/* Presentation never owns a connection. The coordinator processes local
   intent; a peer message cannot select a friend, a story choice or a save. */
unsigned cockpit_tick(WingLink *link, const Campaign *campaign, const char *story,
                      const char *status);
void cockpit_note(const char *text, unsigned ms);
bool cockpit_friends(void);
void cockpit_native(unsigned available);
bool cockpit_copy(WingPanel *out);
void cockpit_presented(const WingPanel *panel, unsigned surface_w, unsigned surface_h, unsigned x,
                       unsigned y, unsigned w, unsigned h);
bool cockpit_install(uintptr_t image, TandemRead read);
bool cockpit_editing(void);
bool display_install(uintptr_t image, TandemRead read);
void display_detach(void);
unsigned display_count(void);
unsigned display_error(void);

typedef struct {
    unsigned intervals, peak_us, over_25_ms;
} DisplayPace;

DisplayPace display_pace(void);
#endif
