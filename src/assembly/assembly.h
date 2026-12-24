#ifndef TANDEM_CAMPAIGN_ASSEMBLY_H
#define TANDEM_CAMPAIGN_ASSEMBLY_H
#include "runtime/context.h"

/* Serialized by the campaign coordinator. No game calls from receive.
   Equip only between template preparation and publication, on the verified
   game step. A carried profile must have no live actor in any player slot. */
void assembly_tick(const Campaign *campaign);
bool assembly_receive(const Campaign *campaign, uint16_t type, const void *data, size_t n);
bool assembly_ready(const Campaign *campaign);
/* Coordinator only. Snapshot the five offensive ranks of the assembly
   actually fitted to this seat. Not an authority to apply a bonus: the
   collision must independently verify the active local module. */
bool assembly_attack_levels(const Campaign *campaign, uint8_t levels[5]);
bool assembly_equip(const Campaign *campaign, const GuestSeat *pin);
/* Only for an existing, identified guest. A same-room remote restart
   changed the fully acknowledged design under an unchanged local world.
   Retire that guest normally; never modify the live profile in place. */
bool assembly_reseat(const Campaign *campaign);
/* After seat_update, on the serialized game step. Uses verified actor
   equipment, not a reported "swap" command. side 0 left, 1 right. */
void assembly_sync(const Campaign *campaign);
bool assembly_active(const Campaign *campaign, bool remote, unsigned side, uint32_t *mount);
/* Passive, safe in the existing contact callback without the frame lock.
   True means leave this hit entirely to AC6 (also on unreadable evidence). */
bool assembly_protected(uintptr_t image, TandemRead read, uintptr_t actor);

/* Initial assembly, not proof of firing or of which weapon is currently
   deployed. Mounts 0/1/2/3 = left/right arms, left/right back. A known
   empty mount returns true with id=-1. False means unknown. */
bool assembly_weapon(const Campaign *campaign, bool remote, unsigned mount, int32_t *id);
/* For a bay pair an arm request follows the active weapon; a back
   request must be the actual deployed bay or a fixed shoulder part. */
bool assembly_behavior(const Campaign *campaign, bool remote, unsigned mount, int32_t behavior);
bool assembly_expansion(const Campaign *campaign, bool remote, int32_t behavior);
/* A display-only local callsign. Never a platform name, account or stable ID.
   The receiver does not run the game's online name lookup or filtering task. */
bool assembly_callsign(const Campaign *campaign, bool remote, char *dest, size_t size);

#endif
