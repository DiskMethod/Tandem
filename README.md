# Tandem

Tandem is a campaign co-op mod for **Armored Core VI: Fires of Rubicon**.
It supports **exactly two players**, with future plans to extend this to more players.

Some features include:

- Full campaign co-op, starting from the first mission (Illegal Entry).
- **Separate campaigns.** Switch between playthroughs with different friends
  without losing your place.
- **Shared save recovery.** If either player’s save gets corrupted, you can both
  roll back to the same recovery point.
- **Experimental overhaul support.** Play Original, AC6 Armoury or Rubicon’s
  Inferno. Each campaign remembers its own gameplay. Both overhauls can
  start fresh or use a separate copy of your shared Original campaign.

**Tandem is very experimental.** You’ll almost certainly run into bugs, including
issues with mission progress.

## Requirements

- Both players need **Ver. 1.09.1**.
- You and your co-op partner must be friends on Steam.
- **Steam must be online for both of you.**
- For **AC6 Armoury 1.58.1** or **Rubicon’s Inferno 2.0.2**, each player drops
  the original RAR or ZIP, or its complete extracted folder, into `Mods`.
  Folder names don’t matter. Keep each overhaul separate and choose one
  under **New Campaign → Gameplay**.

Tandem syncs your campaign using its own protocol over Steam’s peer-to-peer
messaging API. It doesn’t use AC6’s official matchmaking or send data to FromSoftware’s servers.

## Contributing

I’m not accepting contributions at this time, but I encourage you to fork
Tandem and make it your own under the [MIT License](LICENSE).

Bug reports are welcome. There’s no fixed release schedule, and I can’t
promise to respond to or fix every issue.

## Disclosure

**AI usage:** I used AI coding agents extensively to write and test Tandem.
