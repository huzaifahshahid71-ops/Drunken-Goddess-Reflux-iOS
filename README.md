# Reflux iOS

An **unofficial** native iOS (and iPadOS) build of *Drunken Goddess Reflux*, made from your own copy of the Windows game.
It runs natively on ARM: there is no Wine and no x86 emulation, so it needs no JIT.

Based on [Reflux Player](https://github.com/Hector6729/reflux-player) (Apache-2.0), which reimplements the game in Unreal 5.8
for Mac and Android and plays a data pack that its importer makes from your game files. This repository adds an iOS target.
Upstream's own README is in [UPSTREAM-README.md](UPSTREAM-README.md). To bring in upstream's newer commits, run `tools/sync_upstream.sh` (upstream uses SHA-256 object IDs, so it applies them as patches; `UPSTREAM_COMMIT` holds the last one brought in).

> [!IMPORTANT]
> This repository contains nothing of the game: no pictures, sounds, models, films, text or data. All of them belong to their
> owners. The data pack is made from your own copy, for your own use. Never commit, upload or share a pack or anything taken from
> the game; `Player/Tools/check_clean.py` must pass.

## Status
Plays on iPhone (tested on an iPhone 17 Pro at 60 and 120 fps). It has its own launcher (quality, resolution, frame rate, the
controls' layout and size, haptics, game controllers) and touch controls drawn in the game's style.

## Install
Download `RefluxIOS-<version>-ios.ipa` from [Releases](../../releases) and install it like any other IPA: with
[LiveContainer](https://github.com/LiveContainer/LiveContainer), SideStore, AltStore or your own signing. The IPA has **no game data**:
you give it your own copy of the game once, and it makes its pack on the device.

## Importing your game (on the iPhone or iPad)
1. Copy your Windows game folder (the one with `PUKEY_GODDESS_SHOT_TRICK.exe` in it), or a .zip of it, into the **Files** app,
   for example **On My iPhone**. AirDrop, iCloud Drive or Finder all work.
2. Open the app and press **Choose game**, then pick that folder or zip.
3. Keep the app open until it is done (pictures become ASTC, films are re-encoded with the phone's own encoder). It needs a few GB of
   free space while it works. After that the copy in Files can be deleted.

Or make the pack on a Mac with Reflux Importer (`Importer/`), from your own copy of the Windows game:
```
dotnet RefluxImporter.dll --game <your game folder> --ios            # iPhones and iPads with 6 GB or more
dotnet RefluxImporter.dll --game <your game folder> --ios --small    # older devices (2 to 4 GB): 8x8 ASTC, about half the picture memory
```
then connect the device, open it in Finder, open the **Files** tab and drag `Pack` onto the app.

Pictures in a phone pack are ASTC (4x4 for normal maps, 6x6 for the rest; 8x8 with `--small`). Every Apple GPU since the A8 reads ASTC,
so it is the right format for all devices Unreal 5.8 runs on. On devices with less than about 4.7 GB the app also turns on its
low-memory mode by itself (as on Android).

## Mods
Drop mod folders into `Documents/Mods/` (beside `Pack`): each mirrors the pack layout with only the files it changes, and wins over the pack at the same path. Restart the app after changing mods. Priority, turning a mod off, and how to make one from a PC mod are in [MODS.md](MODS.md).

## Building the app
Needs Unreal 5.8 from the Epic Games Launcher **with its iOS option** (Options -> Target platforms -> iOS), and Xcode.
```
cd Player
IOS_TEAM=<your Apple team ID> Tools/package_ios.sh      # -> Build/IOS/RefluxIOS-<version>-ios.ipa (with the importer inside; needs the .NET 10 SDK)
```
See [Player/README.md](Player/README.md) for the Mac and Android builds, which still work as upstream's.

## What this repository changes
- `Player/Source/DrunkenGoddess/DGPlatform.h`: `DG_PHONE` (Android or iOS). The phone paths that were Android-only now use it: ASTC packs,
  the smaller films, the low-memory mode, the phone settings, the touch button, the lighter shadows and depth of field.
- iOS pack and script folders (`Documents/Pack`, `Documents/Scripts`), shared with Finder and the Files app.
- `Player/Config/IOS/IOSEngine.ini` and the iOS settings in `Player/Config/DefaultEngine.ini` (landscape, mobile renderer on Metal, file sharing).
- `Player/Tools/package_ios.sh`.
- Reflux Importer: `--ios` and `--small` (8x8 ASTC).

## Licence
Apache License 2.0 (see [LICENSE](LICENSE) and [NOTICE](NOTICE)). It covers this project's own code only, not the game or its assets.
Not made, endorsed or supported by the makers of *Drunken Goddess Reflux* or by the authors of Reflux Player.
