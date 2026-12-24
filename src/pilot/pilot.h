#ifndef TANDEM_CAMPAIGN_PLAYER_H
#define TANDEM_CAMPAIGN_PLAYER_H
#include "runtime/context.h"
#include "network/flow.h"
#include "pilot/combat/contact.h"
bool player_receive(const Campaign *campaign, const TcHead *header, const void *data);
void player_tick(Campaign *campaign);
void player_check(const Campaign *campaign);
void player_forget(void);
void player_room(Campaign *campaign);
void player_mark(const Campaign *campaign, uint32_t marker);
bool player_target(Campaign *campaign);
bool player_inputs(uintptr_t actor, const ControlIdentity *ctrl, uintptr_t motion_owner,
                   uintptr_t action_owner);
bool player_linked(void);
bool player_stranded(const Campaign *campaign);
bool recovery_install(uintptr_t image, TandemRead read);
bool recovery_gauge(uint64_t now, unsigned *ap, unsigned *maximum, unsigned *acs);
bool recovery_contact(uintptr_t damage, uintptr_t source, uintptr_t result);
void recovery_tick(Campaign *campaign);
/* Diagnostic only; run once after this tick's physical shot survey. */
void recovery_evidence(const Campaign *campaign);
bool recovery_receive(const Campaign *campaign, uint16_t kind, const void *data, size_t len);
bool recovery_down(void);
int recovery_settle(const Campaign *campaign, bool apply);
int recovery_finish_down(const Campaign *campaign, uint64_t held_life);
void recovery_map_presentation(uintptr_t world, uintptr_t pilot);
uint32_t recovery_spectator_id(const Campaign *campaign);
/* The KO episode actually being watched by this disabled pilot, with
   current life, control and lens evidence. Zero is not a spectator. */
uint32_t recovery_watching(const Campaign *campaign);
unsigned recovery_simulation(void);
void player_ascent(const Campaign *campaign);
void player_spectator(const Campaign *campaign);
bool recovery_landing(const Campaign *campaign, uint32_t knockout, uint16_t marker, uint64_t since);
void recovery_peer(const CPose *pose, uint64_t now);
void recovery_vitals(const Campaign *campaign, CPose *pose);
#endif
