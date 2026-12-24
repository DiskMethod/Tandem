#ifndef TANDEM_AC6_COMMANDS_H
#define TANDEM_AC6_COMMANDS_H
/* Small in-process API. No Windows, transport, campaign or game objects.
   An extension supplies one entry and its pages. The game owns navigation.
   A page is a value; keys are local, not pointers or network identities. */
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

enum AcScreen { AC_SCREEN_NONE, AC_TITLE, AC_GARAGE, AC_PAUSE, AC_SCREENS };

enum AcGesture { AC_OPEN = 1, AC_SELECT, AC_BACK, AC_SAVE_REVIEW };

enum { AC_ROWS = 9, AC_LABEL = 36, AC_HELP = 128, AC_LINE = 80 };

typedef struct {
    uint16_t label[AC_LABEL], help[AC_HELP];
    unsigned key;    /* zero: informational row */
    bool expandable; /* opens a page, rather than performing an action */
} AcCommand;

typedef struct {
    uint64_t owner, revision, layout; /* same layout: only the help strip changed */
    unsigned count, focus;
    /* Optional focus transfer on refresh. Map old visible rows to new
       rows (1-based); the native view never receives Steam identities. */
    uint64_t prior_layout;
    uint8_t follow[AC_ROWS];
    AcCommand items[AC_ROWS];
} AcPage;

/* Pilot data is much slower than the camera. Callers supply a short-lived
   description. The view receives no world coordinates or remote UI objects. */
typedef struct {
    uint64_t until;
    uint16_t name[AC_LABEL], behind[AC_LABEL];
    unsigned meters;
    bool shorten;
} AcAlly;

/* Profile changes run on the owner of the title list. Only a local
   launcher slot reaches this interface. A network ID is not a slot. */
enum { AC_CHECK = 1, AC_CREATE, AC_PROCEED, AC_RESTART };

enum {
    AC_PREPARING = 1,
    AC_VACANT,
    AC_OCCUPIED,
    AC_SENT,
    AC_NO_PROFILE,
    AC_INVALID_PROFILE,
    AC_UNAVAILABLE,
    AC_REFUSE_NEW,
    AC_BAD_ROW,
    AC_BUSY
};

typedef struct {
    uint64_t ticket;
    uint32_t slot, action;
} AcActivation;

static inline uint64_t ac_result(uint64_t ticket, unsigned status) {
    return ticket << 8 | (status & 255u);
}

typedef struct {
    uint64_t context, ack, until;
    unsigned screens;
    AcCommand entry;
    AcPage page;
    AcPage library;  /* replaces only the two stock play commands */
    unsigned reopen; /* resume a local selection after an approved restart */
    AcActivation profile;
    uint64_t departed; /* ticket of a played slot after world teardown */
    uint16_t notice[AC_LINE];
    uint64_t notice_key;  /* local receipt requested; zero for ordinary toasts */
    uint64_t prompt;      /* optional, unique local review. Never a remote action. */
    uint64_t save_review; /* Open a read-only review on an idle garage list. */
    AcAlly ally;
    bool suspended;
} AcFrame;

typedef struct {
    uint64_t context, owner, revision, serial, when;
    unsigned screen, gesture, key;
} AcRequest;

typedef struct {
    uint64_t owner, menu_at, toast_at, contact_at, accepted_notice;
    uint64_t title_at, garage_at, activation;
    unsigned foyers;
    unsigned mounted[AC_SCREENS], opened, submitted, back, pages, dropped, refused;
    unsigned toasts, yielded, seen;
    unsigned contacts, directions, occupied, watching, contact_slot;
} AcFeedback;

/* Each call copies its inputs. Markup, line breaks and bidi controls from
   player-supplied text cannot become UI commands. All lengths include NUL. */
void ac_text(uint16_t *dst, size_t capacity, const char *utf8);
bool ac_add(AcPage *page, unsigned key, const char *label, const char *help);
bool ac_group(AcPage *page, unsigned key, const char *label, const char *help);
bool ac_register(AcFrame *frame, unsigned screens, const char *label, const char *help);
void ac_notify(AcFrame *frame, const char *line);
bool ac_ally(AcFrame *frame, const char *name, unsigned meters, unsigned ap, unsigned maximum,
             bool automatic, uint64_t until);
/* Coordinator side. receive drains at most one intent. An ack is published
   with the replacement page. A busy reader retries on the next frame. */
bool ac_publish(const AcFrame *frame);
bool ac_receive(AcRequest *request, AcFeedback *feedback);
#endif
