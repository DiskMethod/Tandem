#ifndef TANDEM_NATIVE_SQUAD_H
#define TANDEM_NATIVE_SQUAD_H
#include "ui/menu.h"
#include "ui/ac6/game.h"
#include "ui/ac6/commands.h"

/* Worker-side coordinator. The calls below never traverse a native view. */
typedef struct {
    uint64_t held, repeat_at;
    bool active, typing;
} CampaignKeys;

typedef struct {
    unsigned page, mode, origin, gameplay, return_page;
    TlTransition next;
    uint64_t find_host_until;
    char name[TL_NAME];
    bool suggested;
    CampaignKeys keys;
    TlCard card, source;
} CampaignUi;

enum {
    LIB_SHELF = 1,
    LIB_MANAGE,
    LIB_OPTIONS,
    LIB_DRAFT,
    LIB_WAIT,
    LIB_PUBLIC,
    LIB_POINTS,
    LIB_HELP,
    LIB_CANCEL,
    LIB_DELETE,
    LIB_UPDATING,
    LIB_GAMEPLAY,
    LIB_SOURCES,
    LIB_SWITCH,
    LIB_RESTART
};

typedef struct {
    CampaignUi campaigns;
    CoMenu menu;
    WingPanel shown;
    AcFrame frame;
    AcFeedback feedback;
    uint64_t owner, serial, ack, context, refreshed;
    uint64_t room, local, peer, friend_id, until, changed, remind, tracking;
    uint64_t label_at, label_pilot;
    uint32_t label_scene;
    unsigned label_mode;
    uint64_t notice_key, accepted, requested, review;
    uint64_t arrival_room, arrival_until;
    PointID offered_save;
    uint64_t offer_since;
    bool save_reviewed, automatic_review;
    PointID offering, announced;
    unsigned advice;
    int32_t mission;
    unsigned screen, features, rejected, context_state;
    unsigned from_page;
    PointID from_point;
    uint16_t previous[AC_LINE];
} SquadUi;

unsigned squad_tick(SquadUi *ui, CoMenu *developer, WingLink *link, const Campaign *campaign,
                    uint64_t wall, const char *story, const char *status, const char *note,
                    bool block);
bool squad_compact(const SquadUi *ui, const WingPanel *panel, uint64_t wall);
/* Also used by F2 and the compact fallback when AC6 has no toast resource. */
const char *squad_warning(const Campaign *campaign);
#endif
