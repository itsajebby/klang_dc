# KLANG!

**What if Halo: Combat Evolved was ported to Sega Dreamcast in 2001?**

## Beta v0.1 (Multiplayer-only)

- **Feature parity with Original Xbox release + online play**
- **Split screen**: 1-4 players on one Dreamcast console.
- **System Link:** up to 16 players across 4 Dreamcast consoles via local LAN.
- **Dreamcast Live:** Server Browser + Quick Join, 1-16 players; Server Browser powered by KLANG! relay server, games are hosted on console. Relay server will soon be open-sourced so that community can preserve access, and individuals can host privately.
- **Online Connectivity** via Official Broadband Adapter (BBA), W5500 DIY adapter, and Serial PPP (via Serial->USB cable)
- **Bug reports by QR code:** press Start to pause, then X to display diagnostic QR code. Scan it with your phone and enter the details of your report. If the game ever crashes, it shows a code on the screen the same way.
- **Built specifically for a standard 16 MB Dreamcast. No memory upgrade, no modchip, no changes to the console.**

## What you need

- **Your own copy of Halo: Combat Evolved for the original Xbox.**
- **Dreamcast + GDEMU** (other ODEs should work, but are untested, same with CD-R)
- **Computer:** a Mac (macOS 11 or later), or Windows 11 or Linux.
- **Dreamcast Live/System Link play (optional):** Official Broadband Adapter (BBA), W5500 DIY adapter, and Serial PPP (via Serial->USB cable) [DreamPi/Other 33/56K modem solutions are unsupported]
- **Controller Support:** USB4MAPLE/DreamPicoPort + Modern Dual-Analog Controller (recommended), Dreamcast controller (Not recommended), Dreamcast keyboard and mouse (Experimental), USB4MAPLE+USB Keyboard/Mouse

## Get started

See **[INSTALL.md](INSTALL.md)**.

## Reporting a problem

- **In-Game bug reports by QR code:** press Start to pause, then X to display diagnostic QR code. Scan it with your phone and enter the details of your report. If the game ever crashes, it shows a code on the screen the same way.
- **GitHub issue report**: please include as many details as possible and screenshots

## License

The game code, the KLANG! builder app and the tools in this repository are free software under the **GNU General
Public License, version 3** (see [LICENSE](LICENSE)). The third-party parts keep their own licenses (CC0, MIT, the KOS
License and the rest), as listed under Credits. None of this covers Halo itself: its maps, art and sound are not part of
this project, and stay with their owners.

The Dreamcast Live relay server is not in this repository yet. It will be published under the **GNU Affero General
Public License, version 3** once the game lets you choose which server to connect to, so the community can keep online
play running and anyone can host their own.

## Where the game code comes from

The game code in `game/` is not Bungie's original source code, and contains nothing from Microsoft's development kit.
It comes from a public, community-made decompilation, by way of OpenCE:

1. [punpckhdq/halo](https://github.com/punpckhdq/halo) decompiles Halo: Combat Evolved's Xbox build 2342 back into C.
2. [bnunu/halo-1](https://github.com/bnunu/halo-1) is a fork of it.
3. [OpenCE](https://github.com/OpenCommunityEdition/OpenCE) ports bnunu/halo-1 to PC, Android and the web, and adds a
   platform layer, including its own stand-ins for the Xbox's system headers.
4. KLANG! starts from OpenCE at commit
   [`8102e711`](https://github.com/OpenCommunityEdition/OpenCE/commit/8102e711c353068d22d62efe6bf67ebc8a90a22e) and
   adds the Dreamcast port.

You can check this yourself. This repository's first commit is that OpenCE commit, unchanged, in `game/`: its folder
hash, `git rev-parse <first commit>:game`, is `a46c88ee4d1ab9216abb12c588d628d218b1aa7b`, the same as OpenCE's own
(`git rev-parse 8102e711^{tree}` in OpenCE). The second commit is the port: it adds the Dreamcast code, changes
OpenCE's files where the port needs to, and leaves out the files the Dreamcast build doesn't use. Comparing the two
commits shows every change KLANG! makes to the game code.

## Credits

KLANG! could not exist without the hard work and enthusiasm of the Dreamcast and Halo homebrew communities, specifically these projects:

- **The Halo: Combat Evolved decompilation** ([punpckhdq/halo](https://github.com/punpckhdq/halo), CC0) and its fork
  [bnunu/halo-1](https://github.com/bnunu/halo-1), which rebuilt the game's C source from the Xbox build 2342 executable.
- **OpenCE** ([OpenCommunityEdition/OpenCE](https://github.com/OpenCommunityEdition/OpenCE), CC0), which ported the
  decompilation to PC, Android and the web, and whose code this port is built from.
- **KallistiOS** (Megan Potter and the KOS contributors, KOS License, a BSD-style license), the Dreamcast's open
  operating system and toolchain.
- **mkdcdisc** (the Simulant project), which writes the disc image.
- **SH4ZAM** and **vmu-profiler** (Falco Girgis and contributors, MIT), the SH-4 maths library and the VMU tools.
- **zlib** (Jean-loup Gailly and Mark Adler), **stb_vorbis** (Sean Barrett) and **musl's maths library**.
- **Flycast**, **dcload-ip** and the Dreamcast homebrew community, whose emulator and tools made testing possible.

Each project's own license applies to its part; the licenses are kept with the source.

## Legal

KLANG! is an unofficial fan project. It is not made, endorsed or supported by Microsoft, Xbox Game Studios, Bungie,
343 Industries or Sega. Halo and Xbox are trademarks of Microsoft; Dreamcast is a trademark of Sega; all other names
belong to their owners.

This project contains **no Halo game data**: no maps, textures, models, sounds or menus. The builder reads the Xbox
disc image that you provide and creates the Dreamcast disc on your own computer, for your own use. Please do not share
the discs it makes. You need to own Halo: Combat Evolved to use KLANG!.

The software is provided as is, without warranty.
