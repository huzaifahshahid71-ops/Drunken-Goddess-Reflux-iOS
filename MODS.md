# Mods

Mods are folders you drop beside the pack. The app checks them before the pack, so a mod
file replaces the pack's file at the same path. No re-import, and removing the folder
brings the original back.

## Installing a mod

Put the mod folder in the `Mods` folder beside `Pack`:

- iPhone/iPad: `Documents/Mods/` (Files app or Finder, same place as `Pack` and `Scripts`)
- Mac: `~/Library/Application Support/Reflux Player/Mods/`
- Android: beside `Pack` in the app's files folder

Then restart the app. Mods are scanned once at start, so adding, removing or reordering
them needs a restart.

```
Documents/
  Pack/                 your imported game, untouched
  Mods/
    Malfoid/            one mod: only the files it changes
      Game/...          pictures (.dgt), sounds (.binka or .wav), models (.glb)
      Data/...          tables and texts (.json and friends)
      Movies/...        films (.mp4)
    order.txt           optional, see below
```

## Priority, and turning a mod off

When two mods change the same file, one wins:

1. `Mods/order.txt`, if it exists: one mod folder name per line, **first line wins**.
   Lines starting with `#` are comments. Mods it does not name come after, in folder-name order.
2. Otherwise folder-name order: `01_Malfoid` beats `02_LemonChan`.

Rename a mod folder to start with `_` (for example `_Malfoid`) to turn it off without
deleting it.

Two character mods replace the same pictures and voice lines, so only the winning one
shows. That is expected: keep both installed and use `order.txt` (or the `_` rename) to
switch. Mods that change different files stack.

## Making a mod

A mod is laid out exactly like a pack, with only the changed files. The easy way to make
one from an existing PC mod:

1. Import your unmodified game and keep that `Pack` as the reference.
2. Apply the PC mod to your Windows copy (for example a character mod through its
   installer), then import the modded copy as a second pack.
3. Copy every file that differs between the two packs, at the same relative path, into
   `Mods/<YourMod>/`. That folder is the mod; share the folder, not the pack.

Notes:

- Pictures are `.dgt` (ASTC on phones), sounds `.binka` (a mod may give a `.wav`
  instead), models `.glb`, films `.mp4`, data files as in `Pack/Data`.
- A mod made from a phone pack only fits phone packs (ASTC); a Mac pack's pictures are
  BC. Say which one your mod is for.
- PC `.pak` / IoStore patch files and UE4SS scripts do not drop in as-is: this app is a
  reimplementation and reads the pack layout above. Convert them through the import
  route in "Making a mod" instead.
- Only share files you made or have the right to share. A mod folder should contain the
  mod's own changed files, never a whole pack.
