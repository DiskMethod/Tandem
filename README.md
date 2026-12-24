# Tandem

Tandem is a campaign co-op mod for **Armored Core VI: Fires of Rubicon**.
It supports **exactly two players**, with future plans to extend this to more players.

Some features include:

- Full campaign co-op, starting from the first mission (Illegal Entry).
- **Separate campaigns.** Switch between playthroughs with different friends
  without losing your place.
- **Shared save recovery.** If either player’s save gets corrupted, you can both
  roll back to the same recovery point.

**Tandem is very experimental.** You’ll almost certainly run into bugs, including
issues with mission progress.

## Requirements

- Both players need **Ver. 1.09.1**.
- You and your co-op partner must be friends on Steam.
- **Steam must be online for both of you.**

Tandem syncs your campaign using its own protocol over Steam’s peer-to-peer
messaging API. It doesn’t use AC6’s official matchmaking or send data to FromSoftware’s servers.

## Installation

Download the [latest release](https://github.com/DiskMethod/Tandem/releases/latest)
for your platform. Both players must use the same version of Tandem.

1. Close AC6 and extract the archive. On SteamOS, use Desktop Mode.
2. In your Steam library, right-click **Armored Core VI** and select
   **Manage → Browse local files**.
3. Open `Game` and move the entire `Tandem` folder next to `armoredcore6.exe`.
4. Open `Tandem` and run `Start Tandem.exe` on Windows or `Start Tandem` on
   SteamOS. Run the SteamOS launcher without Proton.

![Installing Tandem in the Game folder](media/install.gif)

> **Note:** Keep Steam online. The AC6 title screen should display **OFFLINE**.

### Optional mods

Tandem has experimental support for **AC6 Armoury 1.58.1** and
**Rubicon’s Inferno 2.0.2**. You can install both, but
each campaign uses only one at a time.

1. With AC6 closed, both players place the same mod archive or its complete
   extracted folder in `Game/Tandem/Mods`. Don’t merge the mods or replace
   any game files.
2. Launch Tandem. The host selects **New Campaign → Gameplay**, chooses the
   mod, then selects **Create Campaign**. Restart the game if prompted.

![Installing Armoury and Inferno in the Mods folder](media/mods.gif)

## Building from source

On Linux, macOS, or Windows (WSL), install CMake 3.22+, Make, Python 3,
Zig 0.14.1, and Go 1.25+. From the repository root, run:

```sh
cmake --preset module && cmake --build --preset binaries
```

Copy the contents of `out/module/windows` (Windows) or `out/module/linux`
(SteamOS) into the matching release’s `Tandem` folder.

## Contributing

I’m not accepting contributions at this time, but I encourage you to fork
Tandem and make it your own under the [MIT License](LICENSE).

Bug reports are very welcome. If something goes wrong, press **F9** on either
computer to mark that moment in the logs. Once you’ve quit AC6, you’ll find
`flight.ndjson` in the dated `Campaign-…` folder under `Game/Tandem/Reports`.
To find the mark, search that file for `player.mark` if you pressed F9 or
`partner.mark` if your friend did.

A brief description of what each of you saw goes a long way, especially if
you can include the logs from both computers.

There’s no fixed release schedule, and I can’t promise to respond to or fix
every issue.

## Disclosure

**AI usage:** I used AI coding agents extensively to write and test Tandem.
