# Tandem

Tandem is a **two-player co-op mod** for **Armored Core VI: Fires of Rubicon**.
Play the campaign with a Steam friend from the first mission, *Illegal Entry*.

> **Tandem is very experimental.** You’ll almost certainly run into bugs,
> including some that can block progress. Keep your own backups.

Some features include:

- **Separate campaigns.** Keep a different playthrough with each friend.
  You can visit the garage alone, but advancing the story takes both of you.
- **Shared save recovery.** Tandem keeps up to five recovery points per
  campaign. If either save gets corrupted, you can roll back together.
  You’ll both lose any progress and purchases made after that point.
- **Experimental overhaul support.** Start fresh or play an overhaul on a
  copy of your shared Original campaign. Your original saves stay intact.

## Requirements

- AC6 on Steam: **App Ver. 90, Regulation Ver. 1.09.1**.
- Windows or SteamOS (Proton), with the same Tandem build on both computers.
- You and your partner must be friends on Steam.

**Keep Steam online. AC6 itself should say OFFLINE.** Tandem uses its own
protocol over Steam’s peer-to-peer messaging API. It doesn’t use AC6’s
official matchmaking or send co-op data to FromSoftware’s servers.

## Playing together

Use the packaged build. GitHub’s **Download ZIP** only contains source code.

1. On both computers, extract Tandem outside the AC6 folder and run
   **Start Tandem**.
2. One player chooses **New Campaign**. The other chooses **Join Campaign**
   (or **Join New Campaign**) and selects their friend.
3. Next time, load the same campaign on both computers to reconnect.

For **AC6 Armoury 1.58.1** or **Rubicon’s Inferno 2.0.2** (full release),
both players put the original archive or complete extracted folder in
`Mods` before launching. Install either or both, then pick one per campaign
under **New Campaign → Gameplay**. Switching may require a restart.

## Contributing

I’m not accepting contributions at this time, but I encourage you to fork
Tandem and make it your own under the [MIT License](LICENSE).

Bug reports are welcome. Please include the mission, your Tandem version,
which overhaul you used (if any), and what each pilot saw. There’s no fixed
release schedule, and I can’t promise to respond to or fix every issue.

## Disclosure

**AI usage:** I used AI coding agents extensively to write and test Tandem.
