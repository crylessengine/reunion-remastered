# The PS Vita build

The same game as everywhere else, on a PS Vita with custom firmware
(HENkaku/Ensō): touch as on the iPad ([ios.md](ios.md)), and every button.
Fan port, not affiliated with the makers of Reunion.

**No game data is included.** You need your own copy of the DOS game. Unlike
many Vita ports this one needs no `libshacccg.suprx`.

## Installing

1. Install `reunion.vpk` with VitaShell.
2. Copy your game to the Vita, one of:
   - the CD's ISO, or a ZIP of the floppy release, into `ux0:data/reunion/`.
     Start the game and choose *Import the ZIP or ISO*; the copy is checked
     and unpacked, and the ZIP or ISO can be deleted afterwards;
   - the contents of the game's folder (`GRAFIKA`, `GRWAR`, `PICS`, ...) into
     `ux0:data/reunion/game/`. Nothing to import.
3. Start **Reunion** from the LiveArea.

Saves (`save/`), settings (`reunion.ini`) and the log of the last run
(`log.txt`, for bug reports) are in `ux0:data/reunion/` too.

## Controls

| Vita | In the game | In a window or the port menu |
|---|---|---|
| Left stick | the pointer (right stick: slowly) | |
| Cross | click | choose, tick |
| Circle | right click | leave |
| Square | back | |
| Triangle | the clock: held, the hours run | approve (weekly council) |
| D-pad | to the next target that way | up, down, left, right |
| L, R | previous, next target | previous, next page |
| Start, Select | skip a cut-scene, else the port menu | close the port menu |

Touch: a tap clicks, a finger held or moved holds the button, a two-finger tap
is a right click, a three-finger tap opens the port menu. Naming something
opens the Vita's keyboard, whose text replaces the old name.

## The objectives

The screen is wider than the game's picture, so the objectives stand beside
it instead of in a drawer over it. A tap on the step to do opens its hint. A
swipe to the left or a tap on the title puts the column away and centres the
picture; a tap beside the picture brings it back. *Council* counts down to the
next weekly council. The port menu's Improvements switch them, and the
weekly council, off for good.

## Building

Needs [VitaSDK](https://vitasdk.org), CMake and Ninja:

```sh
export VITASDK=/usr/local/vitasdk PATH=$VITASDK/bin:$PATH
cmake --preset vita
cmake --build --preset vita     # build/vita/reunion.vpk
```

The bubble's pictures in `vita/sce_sys` are drawn by `tools/vita/livearea.py`.
For a build of your own with another picture, have the script write to a folder
and pass it with `-DREUNION_VITA_SYS=FOLDER` (copy `template.xml` there too).
Never publish a VPK with the original's art or data.

## Tested

In the Vita3K emulator: the import, the intro, a loaded game, buttons, touch,
the objectives and the port menu. **Not yet on a real Vita**: speed (the AdLib
music's synthesis is the most work), the on-screen keyboard, sleep and wake.
