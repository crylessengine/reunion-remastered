# The iPad build

The same game as everywhere else, on the iPad: the port rewritten for
iOS, with the game data carried inside the app bundle as `data/`. The
data is never committed; you bring your own copy (see below).

## What you need

- a Mac with Xcode and the iOS SDK
- Homebrew's `llvm`, `ninja` and `cmake` (`brew install llvm ninja
  cmake`; the code needs Clang 19+ for C23, and Apple's clang may be
  older)

## Building

```sh
tools/ios/build-ipa.sh PATH/TO/data
```

Builds the app (`build/ios/reunion.app`), stages it and zips
`build/ios/reunion-ios.ipa`. DATA_DIR is the port's imported data
folder: the `data` folder in the player folder of a desktop build, e.g.
`%APPDATA%\Reunion\Reunion\data` on Windows or
`~/Library/Application Support/Reunion/Reunion/data` on macOS. It must
hold `GRAFIKA` and `import.ini`. Without DATA_DIR the script warns and
builds an app with no game data. The optional GitHub workflow
`.github/workflows/ios.yml` (a manual run) does the same without data.

The data folder comes from a desktop build: import your copy of the DOS
game with it once (the first start asks for it), or run
`reunion --import=PATH`.

## Installing

The IPA is unsigned. Sign and install it with [Sideloadly](https://sideloadly.io)
(or AltStore) and an Apple ID. A free Apple ID's install lasts 7 days:
re-sign it after that. The bundle id (`org.reunionport.reunion`) can be
changed in Sideloadly, or at build time with
`-DREUNION_IOS_BUNDLE_ID=...`.

## Playing

Touch controls (one finger stands for the left button):

- one finger: the left button. A tap clicks, holding or dragging holds
  it down.
- two-finger tap: right click; Escape while typing a name or in a cut-scene
  (a one-finger tap skips one scene).
- three-finger tap: the port menu (F1).
- four-finger tap: the on-screen keyboard. It opens by itself while the game
  asks for a name, and a tap brings it back. While iOS knows of a hardware
  keyboard it shows none; the game then shows one of its own.

Leaving the app presses the quick-save key (F11): with the Autosave
improvement on, the game is saved wherever a quick save works.

The app has no icon of its own: configure with `-DREUNION_ICON=PICTURE` to
make one from a picture file (`tools/ios_icon.sh`), such as a frame of the
game's title.

An app without bundled data asks for a copy of the game: "Choose ZIP or
ISO..." and "Choose folder..." open the Files picker. The port menu (System)
can import another copy the same way.

A hardware keyboard and a mouse or trackpad work too. The app does not
quit: leaving the game (Exit to DOS, the menu's Quit) goes back to the
start. Saves and settings stay in the app's own folder (Application
Support) and survive re-signing, as long as the app isn't deleted.