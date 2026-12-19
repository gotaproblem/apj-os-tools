# PSGAMES - the APJ-OS games launcher

A wheel of box art. The selected game sits big in the middle with an
accent frame; its neighbours shrink away on an arc either side (up to
three each side, as many as the window has room for). Turn the wheel,
press Return, and the game boots in the ST Box.

```
 Games  12 / 340                                      [folder] [rescan]
        _      ___     _____     _______     _____     ___      _
       | |    |   |   |     |   |       |   |     |   |   |    | |
       |_|    |___|   |_____|   |  sel  |   |_____|   |___|    |_|
                                |_______|
                            Turrican II
                 (1991)(Rainbow Arts)[cr Replicants]
                       1M  |  2 disks  |  ST
                              [ Play ]
 Left/Right turn the wheel   Return play   A-Z jump ...       art 5/7
```

## Using it

| | |
|---|---|
| Left / Right, Up / Down, mouse wheel | turn the wheel one game |
| Shift + those | ten games |
| Clr/Home, Shift+Clr/Home | first, last game |
| A-Z, 0-9 | the next game starting with that letter |
| click a side card | turn the wheel to it |
| the arrows either side of the wheel | turn it one game; hold to keep turning |
| Return, Enter, Play, double-click any card | play (that game) |
| ^O, folder button | pick the games folder (choose any game in it); saved to psctrl.cfg |
| ^R, rescan button | look for games again |
| Help | where pictures go |
| ^Q, closer | quit |

The games folder is an APJ-OS setting: **APJ-OS Settings -> ST Box ->
Games folder (PSGAMES)**, kept in `psctrl.cfg` as `games_path <host
folder>` (needs the emulator with hostpatch 0053). The first time PSGAMES
runs with none set it takes games-share (`Z:\`) and writes that there.
^O points it anywhere else - another folder, or another share on its own
hostfs drive (games-list, say) - and the selector opens at the current
games folder. A change made in APJ-OS Settings is
picked up at the next start or ^R. The folder has to be on a
hostfs drive (Z: = games-share). On an emulator without `games_path` the
folder goes in `PSGAMES.INF` instead. Every file in the games folder
itself (not in folders under it) that ends in `.ST` or `.MSA` is a game;
its `ART` folder is the one folder looked in, for pictures - that and
every `ART` folder above it up to the root of its drive, so the share's
`games-share\ART` serves `Z:\Extra\Games` too. Disk
2 onwards of a set (`(Disk 2 of 3)`, `Disk2`) is left off the wheel, and
the title is the file name up to its first `(` or `[` (TOSEC style), with
the rest shown under it. A name with `(STe)` / `[STE]` in it is started
as an STE box.

## Pictures

For `GAME.ST` PSGAMES looks for, in this order:

1. `GAME.PNG`, `.JPG`, `.JPEG`, `.PI1`, `.NEO` beside the game
2. the same names in an `ART` folder anywhere in the games folder
3. `ART\<title>.png` etc. - the cleaned title, e.g. `ART\Turrican II.png`

PNG beats JPEG beats DEGAS beats NEOchrome when there is more than one.
A DEGAS `.PI1` or NEOchrome `.NEO` (low resolution) is shown at 4:3, as
it looked on the monitor. A game with no picture gets a card with its
title on it.

PNG and JPEG pictures are decoded on the Pi: the PSIMG NatFeat decodes
and scales each one straight into screen format, tens of milliseconds of
ARM per card. `.PI1` / `.NEO` (and any picture on an emulator without
PSIMG) are decoded on the 68k. Either way it is one game at a time, once
the wheel has stopped for a moment - centre card first, then outwards,
then two beyond each end. The badge at the bottom right (`art 3/7`)
counts the ones still to come on screen. Each game is kept as four
ready-made cards in screen format, so turning the wheel is seven blits
and nothing flickers. `cache=` sets how many games are kept (16 by
default, about 1.6 MB each at 1920x1080).

## The games list is kept

A scan's result goes to `PSGAMES.IDX` in the games folder itself (so it
stays with the games, and any machine using the share uses it), with
every folder it opened and that folder's modification time. If the
games folder is read-only to the Atari it goes to
`<boot drive>:\PSGAMES.IDX` instead. At start PSGAMES checks
those times (one stat per folder) and, if none has changed, uses the
list as it is - no scan. A folder's time changes when anything in it is
added, removed or renamed (a game, a picture in `ART`, a subfolder), so
a change on the share is noticed by itself. ^R or the rescan button
always scans; so does picking a new folder.

## Starting a game

PSGAMES runs `STBOX.PRG <image> [ste] [args=...]` - the same as giving
the image to STBOX.PRG on the desktop. STBOX.PRG is looked for beside
PSGAMES, then in `S:\APJ-OS\STBOX\`, `S:\APJ-OS\NATFEATS\`, `S:\APJ-OS\`,
`C:\STBOX\` and `C:\`; if it is in none of them you are asked once and
the answer is kept.

* No spaces anywhere: `shel_write`, the usual way.
* A long name with spaces (`Turrican II (1991)(Rainbow Arts).st`):
  `Pexec(100)` with an ARGV environment. XaAES's own ARGV builder splits
  the tail on spaces and its quote handling loses a quoted argument
  (`xa_shel.c parse_tail`), so these cannot go through `shel_write`.
* A box already running: the image goes straight into its drive A:
  through the STBOX NatFeat and the box is reset - a second box is never
  started over the first. (Its ST/STE choice stays as it was started.)

## Settings - `<boot drive>:\PSGAMES.INF`

The tools live on the read-only share, so the file goes to the root of
the boot drive, as MP3GEM's and PDFGEM's do.

```
folder=Z:\GAMES          the games folder - only without games_path
stbox=                   STBOX.PRG, if it is not found by itself
args=                    more STBOX.PRG arguments, e.g. 1280x800
cache=16                 games kept decoded (7-64)
onlaunch=stay            stay | quit
scale=0                  skin sheet: 0 = by screen, 100 / 125 / 175
win=x,y,w,h              the window
last=...                 the selected game, so it comes back there
```

## Building and testing

```
make                      # PSGAMES.PRG, m68k-atari-mint-gcc, -m68020-60
../tests/psgames/run.sh   # host harness, FLTD175
../tests/psgames/run.sh all
```

`gameui.c` (layout and drawing) and `gamelib.c` (scan, titles, art
lookup, PNG/JPEG/PI1/NEO decoding, scaling, card building) have no GEM
calls and build on the host against `tests/stubvdi.h`. The harness checks
every blit, text extents per card / info panel / status strip, that the
stage is fully painted and nothing outside the window is written, that a
step of the wheel over pictures is exactly one blit per card, and the
library's scan, title cleaning, art lookup and picture decoding.

`stb_image.h` is stb_image 2.34 (public domain / MIT), PNG and JPEG only.
