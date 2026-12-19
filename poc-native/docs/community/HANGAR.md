# Line of Contact – Hangar

The Hangar manages your pilots' **weapon sets** and **VT colors**. Open it in the launcher under
**Line of Contact › Tools › Hangar › Open Hangar…**. It is a separate window; you can resize it freely.

Nothing is written to your save until you press **Apply** in a preview. Every apply makes a backup first and can be
undone step by step with **Undo last apply** (bottom right). While Line of Contact is running, the Hangar only reads –
your pilot files are never changed during a game.

## How it fits together

1. **Your game** – the pilots in your save (current gamertag). Each VT has weapon sets TYPE A/B/C and four color
   patterns: STANDARD, URBAN CAMO, WOODLAND CAMO, DESERT CAMO.
2. **Collection** – kept by the launcher, any number of items: weapon sets, color schemes (one pattern) and liveries
   (all four patterns). Every item shows where it came from: *Saved from game*, *Made in Hangar*, *Imported*, *Mod*
   (GameBanana) or *Included*.
3. **Share** – bundle collection items into a pack, export it and upload it on GameBanana yourself.

## Pilots

Pick a pilot, then a VT. The table shows the weapon sets and the four patterns of every VT. Dashed fields are factory
colors, a dot shows the origin. Click a cell to see the details on the right: save it to your collection, apply
something from the collection, open it in the Paint shop or reset it to factory.

**New pilots** (last row of the pilot list) sets what a newly created pilot gets – also after KIA in the campaign:

- *Weapon sets* – a weapon-set item from your collection, or factory.
- *VT colors* – *Choose a livery…* or *Choose one scheme…*, or *Factory*. Pilots you already have keep their colors;
  use Apply on them.

## Collection

Search, filter by kind and origin, and select an item to see its preview, description and where it is used.
*Apply to pilots…* opens the apply dialog: choose the pilots (and *New pilots*), the VTs (this one, all, or a pick),
for color schemes the target pattern, and check the preview before you apply. Patterns you changed yourself are only
overwritten if you tick the box.

*Rename / edit details…* works for your own and imported items. Mods and included items keep their name – use
*Edit a copy in Paint shop…*. Included items can only be hidden.

## Paint shop

Build a livery or a color scheme part by part:

- *Start from* the factory colors of a VT, the current colors of one of your pilots, or a collection item.
- Four pattern tabs, *Set all parts like selected*, *Reset pattern to factory*, *Copy <pattern> to …*.
- Eleven parts with the names of the game. Click a color field to pick a color: a palette of named military colors,
  recently used colors, any color or a hex value. The launcher converts it with the game's own formula and shows
  **Menu** (exactly the small color field in EDIT VT COLOR) and **On the model (approx.)**. *Closest possible* means the
  game cannot show that color – its colors stay in a darker range.
- Sliders for Hue, Lightness and Saturation (0–100, like EDIT VT COLOR) and Copy / Paste / Reset per part.
- The preview on the right is a simple drawing, not the game model: parts the chosen VT does not have are grey and
  dashed. Check the exact look in the game (EDIT VT COLOR › PREVIEW).

*Save pattern as scheme*, *Save livery* or *Save & apply…* – saved items appear in your collection as *Made in Hangar*.

### Colors on screen

Top right: **Model look** (default) shows color fields about as the paint looks on the VT model in the game.
**Menu colors** shows exactly the small color field of EDIT VT COLOR, which is much darker. Only the display changes –
all values and the color matching always use the game menu values.

## Weapon shop

Build weapon sets TYPE A/B/C slot by slot – Main 1–3, Sub 1–3 and the subtank:

- Pick a VT on the left. Every slot only offers what the game allows on that VT – the same rule the game client checks.
  Slots the game fixes on a VT show **Fixed on this VT** and cannot be changed; Main 1 and Sub 1 are **Required** and
  never empty. Below the table you see which weapons are **not allowed** on the VT at all.
- *Start from* the factory equipment, the current sets of one of your pilots or any weapon-set item of your collection
  (also mods and the included community loadouts). Sets from a source that do not follow the rules are marked and
  not taken over.
- *Compare with* shows another source next to yours; *Use TYPE A/B/C* takes over a single type.
- Only changed sets go into your pack; factory sets stay out. *Save weapon sets…* saves them to your collection as
  *Made in Hangar*, *Save & apply…* opens the apply dialog with a preview. An invalid set can neither be saved nor
  applied.
- The game adds up a total weight in WEAPON SETTING. Heavy sets are allowed; the game marks them STD OVER or MAX OVER
  there.

## Share packs

1. Pick items from your collection.
2. Give the pack a name, your name as author and a short description. The GameBanana category is chosen
   automatically: weapon sets go to **Loadouts**, colors to **Color Pattern**. Weapon sets and colors are in different
   categories, so they go into two packs. If you include items by other authors (mods, included items), they are
   credited automatically – only share them with their permission.
3. *Export pack file…* saves a `.zip` with the pack file and a README for GameBanana (or only the pack file).
4. *Upload on GameBanana…* opens the right category in your browser. Submit there and attach the exported file. The
   launcher never uploads anything.

**Import** – *Import file…* takes a `.zip`, `.sbcolors.json` or `.sbloadout.json` from a friend or a forum. It lands in
your collection as *Imported*; nothing is applied.

## Mods

**Mods › Browse** lists GameBanana packs for Line of Contact, including the kinds **VT configs** and
**Colors**. Installing one puts it into **Mods › Library** – nothing is applied. *Use in Hangar…* opens it in
your collection, where you apply it with a preview like any other item.

## Files

- Collection: in your packs folder under `mods/` (one folder per item with `entry.json` and the content file).
- Backups for Undo: in your Line of Contact data folder under `_backup/`.
- Colors for new pilots: `newpilots_colors.txt` next to the weapon-set defaults; the game client reads it when it
  creates a pilot.

Formats: `.sbcolors.json` (colors) and `.sbloadout.json` (weapon sets) are plain JSON with names of VTs, parts,
weapons and color values – no game data, nothing executable.
