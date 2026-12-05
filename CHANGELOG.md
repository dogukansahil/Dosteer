# Changelog

All notable changes to Dosteer are documented in this file. The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/).

## Versioning

Dosteer uses [Semantic Versioning](https://semver.org/) in the form `MAJOR.MINOR.PATCH`:

- **PATCH** (`1.0.0` to `1.0.1`): bug fixes only, no new behaviour.
- **MINOR** (`1.0.1` to `1.1.0`): new features that keep existing settings and bindings working.
- **MAJOR** (`1.4.2` to `2.0.0`): changes that break something users rely on, such as the settings format.

Every change to the program after 1.0.0 bumps the number according to the rules above; changes to documentation only (README, docs) go to `main` without a new version. Changes are listed under *Unreleased* first; a release moves those entries under a new version heading, updates the numbers in `src/version.h` and the resource script, and is tagged `vMAJOR.MINOR.PATCH`. The CI then publishes `Dosteer.exe` and its SHA-256 checksum for that tag, with this file's section for that version as the release notes.

## [Unreleased]

## [1.0.0] - 2026-12-05

First release.

### Added

- **One file, install or not.** `Dosteer.exe` asks on first start whether to install it (Program Files, a Start menu entry and an entry in Installed apps, with uninstall) or to run without installing. A `config.ini` beside the exe keeps it portable.
- **Settings window.** A dark, resizable window with General, Pointer, Buttons, Command menu and About pages, usable with the controller (d-pad to move, `south` to select, `east` to go back, `lb` / `rb` for pages), the mouse or the keyboard. Every change applies at once and is saved by itself. Open it by double-clicking the notification area icon.
- **Full button editor.** Press, hold and two-button combination actions for every button, picked from a grouped list or built as a key combination, per profile; app profiles made from an open app.
- **Mouse-like controls.** `lb` left click (hold and move to drag), `rb` right click, left stick pointer, right stick scrolling (smooth, both directions), `south` click, `east` back / escape.
- **Pointer magnet.** Slow aiming is drawn onto buttons and links, the pointer slows over them and settles on one just missed, with a thin ring on the target. It stays out of the way while moving fast, while a mouse button is held, in text fields and over large areas.
- **Tabs and windows.** `lt` / `rt` switch tabs; `lb` + d-pad sizes the window in front (full, normal, left or right half, a quarter for two directions); `back` + `lb` / `rb` switch windows, `back` + `lt` / `rt` move it to another monitor; a window switcher with live thumbnails; a thin frame shows which window is in front after a change.
- **Media and pages layers** on held `lt` and `rt`, with an on-screen panel that shows what each button does while a layer button is held.
- **D-pad as arrow keys** for lists, menus, files and video seeking.
- **Flower keyboard** for typing into any app with the left stick and the face buttons, English and Turkish layouts, symbols, cursor keys, voice typing, and word suggestions learned only from what you type (never in password fields).
- **Command menu** (radial) with eight configurable slots.
- **Controls guide**, an original controller drawing with what every button does, shown on first start and with `back` + `start`.
- **Automatic pause** in full-screen games and listed programs (browsers and video players stay controllable in full screen); manual pause by holding `start`.
- Per-app profiles, rumble feedback, optional start with Windows, no network code and no telemetry.
- Portable C99 core with a test suite that builds with MSVC, gcc and clang.
