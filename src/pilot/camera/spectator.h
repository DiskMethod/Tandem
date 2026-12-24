#ifndef TANDEM_COOP_CAMERA_H
#define TANDEM_COOP_CAMERA_H
#include "runtime/context.h"
#include "network/flow.h"
bool camera_install(uintptr_t image, TandemRead read);
bool camera_available(void);
bool camera_following(void);
/* Thread-safe, view-only evidence for the native HUD. */
bool camera_presented(void);
/* Display-only identity of the survivor shown to this particular KO.
   Neither output is an actor lease. Revalidate both before use. */
bool camera_subject(uint64_t life, uintptr_t *actor, uint64_t *handle);

enum { MARK_ABSENT, MARK_OFFSCREEN, MARK_VISIBLE };

/* Visible: viewport fractions. Offscreen: signed degrees clockwise from
   screen up, plus the actual camera hemisphere. Never a body yaw. */
typedef struct {
    float u, v;
    int angle;
    bool rear;
} ContactMark;

unsigned camera_marker(ContactMark *out);
void camera_step(const Campaign *campaign);
void camera_view(Campaign *campaign);
bool camera_receive(const Campaign *campaign, const TcHead *header, const void *data, uint64_t due);
#endif
