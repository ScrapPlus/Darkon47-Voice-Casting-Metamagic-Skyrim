# Voice Casting - Metamagic changelog

## 1.4.0
- **Dupla: a dual cast by voice.** Say "dupla" with a spell for the game's dual-cast strength and
  duration (2.2x) at its dual-cast cost (2.8x). It needs the Dual Casting perk of the spell's
  school; without it the word is ignored (or, with "unmet skill cancels", the cast stops). Any word
  can be made a dual cast on the settings page ("Dual cast"). A character whose Metamagic settings
  were changed in game keeps them: add the word there, or use "Back to the mod's settings".
- With Voice Casting 0.14.0's spell runes, a cast that breaks is measured with your words in it:
  each costlier word raises the magicka that went wrong and the spell's difficulty, so a
  broken "magna tria" spell goes wrong worse than a plain one.

## 1.3.0
A cleaner settings page (Voice Casting's MCM, Add-ons, or its Magelight / Prisma UI page).
- Your words come first; select one to edit it on the right, where it is marked "editing".
- Clearer names: "Words may come after the incantation", "Words said alone wait for a spell",
  "Strengthened casts per fight", "Lettering", "Text size", and "1x = unchanged" over the
  multipliers. Every option explains itself.
- "Who can use it" says who can use the word right now, and each limit reads as what it does
  ("Usable only while wearing...", "To every cast while carrying..."); what is set is listed
  under it with Remove.
- Deleting a word and going back to the mod's settings ask first.

## 1.2.0
Needs Voice Casting 0.10.0 or later for the on-screen words before the cast and for words said
on their own. On older versions everything else still works.
- **See the words before the spell goes off.** The words now show on the subtitle line by default,
  as you say them ("MAGNA ..."), then the final words when the spell is cast.
- **Say the words on their own.** Say "magna", pause, then cast: the words wait for your next
  spell for 5 seconds (MCM: "Words said alone wait", 0 to 30 seconds; 0 turns it off).
- **Your settings stay in your save.** Changes made in the MCM are kept for that character only.
  The mod's file is never rewritten, so its notes stay and an update can't lose your changes. A
  new character starts from the mod's settings. "Back to the mod's settings" undoes this
  character's changes.
- **Other mods can add words** by dropping a .json into the VoiceCastingMetamagic folder, with no
  need to edit this mod's file.
- **More ways to get a word:** learned for good from a perk, or usable only while an item is
  carried or worn or a perk is held.
- A word that is switched off is no longer taught by picking up its item.

## 1.1.0
Needs Voice Casting 0.9.6 or later.
- **A settings page in the MCM** (Voice Casting, Add-ons, Metamagic): add, edit and remove words
  and change every setting in game.
- **See the words you used.** Shown as a notification by default, or on the subtitle line, with a
  choice of nine fonts, colour and size.
- **Words can be earned.** A word can be taught by picking up an item, need a perk, or apply by
  itself while an item is worn or carried or a perk is held.
- Words you don't have yet are ignored, with a notice. Automatic words apply once per cast and
  don't count toward the per-cast or per-fight limits.

## 1.0.0
First release. Needs Voice Casting 0.9.4 or later (0.9.5 or later for stronger and longer
casts to take effect).
- Say Latin words before an incantation or spell name to shape the cast:
  - **magna**: stronger (magnitude x1.5, cost x1.6)
  - **longa**: effects last twice as long (cost x1.4)
  - **vasta**: wider area of effect (x1.75, cost x1.5)
  - **procul**: projectiles fly twice as far (cost x1.25)
  - **gemini**: the spell is cast twice, each paid for
  - **tria**: one much stronger cast (magnitude x2.2, cost x2.5; needs 50 in the spell's school)
  - **parva**: weaker but half the cost (magnitude x0.75)
  - **eterna**: a concentration spell's burst runs twice as long
  - **docta**: twice the skill experience (cost x1.5)
- Words stack ("magna magna" applies twice) unless turned off.
- Optional limits: words per cast, shaped casts per fight, and a skill each word needs.
- Optional: words said after the incantation count too, at the cost of every cast waiting about a
  quarter second.
