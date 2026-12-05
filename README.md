<p align="center">
  <img src="docs/images/cover.png" width="100%" alt="Dosteer: use the whole PC with a game controller. The radial command menu and the window sizing hint over a dark background.">
</p>

<p align="center">
  Control a Windows PC from the couch with an Xbox-style controller: pointer, scrolling, a typing keyboard, a command menu and a window switcher. One small program in plain C, with no libraries.
</p>

<p align="center">
  <a href="LICENSE"><img alt="License: GPL-3.0" src="https://img.shields.io/badge/license-GPL--3.0-blue.svg"></a>
  <a href="https://github.com/dogukansahil/Dosteer/actions/workflows/build.yml"><img alt="Build status" src="https://github.com/dogukansahil/Dosteer/actions/workflows/build.yml/badge.svg?branch=main"></a>
  <img alt="Platform: Windows 10 and 11" src="https://img.shields.io/badge/Windows-10%20%7C%2011-0a7bbb">
  <img alt="Linux: planned" src="https://img.shields.io/badge/Linux-planned-lightgrey">
  <img alt="macOS: planned" src="https://img.shields.io/badge/macOS-planned-lightgrey">
  <img alt="Language: C" src="https://img.shields.io/badge/language-C11-555555">
  <img alt="Dependencies: none" src="https://img.shields.io/badge/dependencies-none-brightgreen">
</p>

> **Ready to use on Windows 10 and 11.** [Download the latest Dosteer.exe](https://github.com/dogukansahil/Dosteer/releases/latest): one file, install it or just run it.

## What it is and why

Dosteer turns a game controller into a complete input device for the desktop. It is meant for the sofa: a PC connected to a TV, a media PC, a laptop on your knees. You can click, scroll, type, switch windows and run common commands without a keyboard or a mouse within reach.

- **One small program.** `Dosteer.exe` is a single native file that sits in the notification area. There is no runtime, framework, driver or service to install.
- **Works in any app.** It sends ordinary keyboard and mouse input, so it needs no support from the programs you control. Text from its keyboard goes to the app you were using, because the keyboard never takes focus.
- **No network, no telemetry.** The program contains no network code at all.
- **Written from scratch.** Every line and every asset in this repository is original, including the banner at the top, which `tools/mkcover.c` draws with the program's own overlay code and the logo geometry. The program uses only the operating system and the C standard library; text is drawn with the Segoe UI font that ships with Windows, which is not included here.
- **Portable core.** The controller logic (stick shaping, button mapping, the keyboard layout, word prediction, settings) is portable C99 in `src/core/`, tested on Windows, Linux and macOS in CI, so other systems only need a thin platform layer.

## Features

- **Pointer and smooth scrolling.** The left stick moves the pointer with a dead zone, a response curve, gentle acceleration and an optional precision button for fine work. A pointer magnet draws it onto buttons and links when you aim slowly and stays out of the way when you move fast. The right stick scrolls vertically and horizontally, in fractions of a notch if you like.
- **Flower keyboard.** An on-screen keyboard you type on with the stick and the four face buttons: the stick picks one of eight petals, a face button types one of its four characters. Common letters sit in the easiest positions. It types into the current app as Unicode text, has English and Turkish layouts, a symbols layer and optional word suggestions.
- **Radial command menu.** Hold `west`, aim a stick at a slice, release to run it: copy, paste, undo, redo, close window, screenshot, task view, show desktop. Eight slots, all editable.
- **Window switcher.** A grid of your open windows with live thumbnails; move, switch or close from the controller.
- **Shows you the buttons.** On first start a controls guide draws the controller with what every button does; `back` + `start` brings it back.
- **Tabs and windows first.** The shoulder buttons click like a mouse, the triggers switch tabs, the d-pad is the arrow keys, and `lb` with the d-pad sizes the window: full, half, quarter or back to normal. The window in front gets a thin outline for two seconds after every switch and the new title appears briefly, so you always know where you are.
- **Jump to clickable elements.** Optionally (`nav` binding), a button moves the pointer to the nearest button, link or field in a direction, using Windows UI Automation on a separate thread so a slow app never freezes the controller.
- **Per-app profiles.** Rebind any button, tap and hold, with layers (hold a button, then press another). A profile can apply to chosen programs, for example a browser profile with Back and an address bar shortcut.
- **Pauses itself in games.** It steps aside while a full-screen game is in front, and for any program you list. Full-screen video in a browser or player stays controllable. Hold `start` for one second to pause or resume by hand.
- **Feedback.** Short rumble and a small on-screen message when you pause or resume.
- **Settings window.** A dark settings window that works with the controller as well as the mouse and keyboard: pointer and scrolling, every button of every profile, the command menu, pausing and the keyboard. Changes apply at once and are saved by themselves.
- **Plain text settings** behind it, for advanced use, that reload when you save the file.

## Default controls

Buttons are named by position: south, east, west and north are the four face buttons (on an Xbox-style controller, south is the bottom one and north the top one).

| Input | Does |
|---|---|
| Left stick | Move the pointer |
| Right stick | Scroll |
| `lb` / `rb` | Left click (hold to drag) / right click, like a mouse |
| `lt` / `rt` | Previous / next tab |
| `south` | Left click too |
| `east` | Escape (Back in a browser) |
| `west` (hold) | Command menu: copy, paste, undo... |
| `north` | Flower keyboard |
| `back` | Window switcher |
| `start` | Start menu (hold 1 second: pause / resume) |
| d-pad | Arrow keys: lists, menus, files, video seeking |
| Hold `lb`, then the d-pad | Window size: up full, down normal, left / right half, two directions a quarter |
| Hold `back`, then another button | Windows: `lb` / `rb` switch windows, full screen, close, move to another monitor |
| Hold `rt`, then another button | Tabs and pages: new, close, reopen tab, reload, back, forward, Page Up / Down |
| Hold `lt`, then another button | Media: volume, play / pause, mute, previous / next track (in a browser also video full screen) |

Hold any of these layer buttons for a moment and a panel shows what every button does with it.

Everything else, including the keyboard, the radial menu, the switcher, the full settings file and the binding syntax, is in [docs/CONTROLS.md](docs/CONTROLS.md).

## Supported controllers

Version 1 supports **Xbox-compatible controllers through Windows' XInput interface**: Xbox 360, Xbox One and Xbox Series controllers and compatible pads in XInput mode, wired, wireless adapter or Bluetooth. PlayStation and Nintendo Switch controllers are planned through HID.

## Install and run

1. Download `Dosteer.exe` from the [latest release](https://github.com/dogukansahil/Dosteer/releases/latest). Check it against `Dosteer.exe.sha256` if you like.
2. Run it. The first time, it asks whether to **install** it or to **run it without installing**:
   - *Install* copies it to `Program Files`, adds a Start menu entry and an entry in Installed apps (Windows asks for permission). Later downloads offer *Update the installed copy* instead.
   - *Run without installing* just runs the file where it is. Tick *Don't ask me again* to keep it that way. A copy with a `config.ini` next to it is portable: it does not ask, and keeps its settings in that file.
3. An icon appears in the notification area. Double-click it, or choose **Settings...** in its menu, to open the settings window. The menu also has Enabled (pause / resume), the current profile, Pointer magnet, Reload settings, Start with Windows, Show controls, About and Quit, and can be used with the controller too.
4. Connect a controller and use it.

The About page of the settings window installs, updates or uninstalls the program; uninstalling is also in Installed apps. Settings are kept either way. A copy that runs without installing is updated by replacing the file and removed by deleting it and the `Dosteer` folder in `%APPDATA%`.

## Build from source

You need the Microsoft C++ Build Tools (MSVC) and nothing else.

```bat
build.bat          rem optimised build: build\windows\Dosteer.exe
build.bat debug    rem the same with debug information
build.bat test     rem run the portable core tests
build.bat cover    rem redraw docs\images\cover.png (tools\mkcover.c)
```

The portable core and its tests also build on Linux and macOS:

```sh
gcc -std=c99 -Wall -Wextra -pedantic -Werror tests/test_core.c src/core/*.c -Isrc -lm -o test_core && ./test_core
```

## Settings file

The settings window is the everyday way to change settings; the file behind it is for advanced use. The settings are in `%APPDATA%\Dosteer\config.ini`, or in a `config.ini` next to the program for a portable copy. A commented file with every default is written the first time the program starts. The program reloads it automatically whenever you save it, so you can edit while it runs. Sections cover the pointer, sticks, timing, keyboard, the radial menu and profiles; a `[profile name]` section with a `match =` line applies to the listed programs and starts as a copy of the default profile. See [docs/CONTROLS.md](docs/CONTROLS.md#settings-file).

## Limitations

- **Secure desktop.** Windows does not let any program send input to the UAC prompt, the Ctrl+Alt+Del screen or the sign-in screen.
- **Administrator windows.** Windows of programs running as administrator (Task Manager, for example) ignore input from a normal program.
- **Steam Input.** When Steam is running it may take the controller for itself. Turn off Steam Input for desktop use if the buttons do nothing.
- Games that read the controller directly will also see it; that is why the program pauses itself in full-screen games.

## Privacy

Dosteer has no network code and sends nothing anywhere. The word suggestions of the on-screen keyboard are learned only from what you type with that keyboard, are stored locally in `words.txt` next to the settings file, are never learned or shown while a password field has focus, and can be turned off with `learn_words = no`. There is no bundled word list.

## Trademarks

Xbox, PlayStation, Nintendo Switch, Steam and Windows are trademarks of their respective owners. This project is not affiliated with, endorsed by or sponsored by any of them. Buttons are named by position, not by any maker's letters or symbols.

## Contributing and security

See [CONTRIBUTING.md](CONTRIBUTING.md), [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) and [SECURITY.md](SECURITY.md). Changes are listed in [CHANGELOG.md](CHANGELOG.md).

## License

[GNU General Public License v3.0 only](LICENSE) (`GPL-3.0-only`).
