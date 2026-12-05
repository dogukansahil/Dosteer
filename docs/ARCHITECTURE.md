# Dosteer architecture

Dosteer is split into a portable **core** and one **platform layer** per operating system. The core knows nothing about windows, files, devices or fonts; the platform layer knows nothing about button mapping, keyboard layouts or word statistics.

```text
   controller (XInput)            settings file, words.txt
          |                                |
          v                                v
 platform/<os>/pad_xinput         platform/<os>/sys  --->  core/config
          |  pad_state                     |  config, profile
          v                                v
   +--------------------------------------------------+
   | main loop, one UI thread, 250 Hz timer, per tick |
   |   core/stick -> core/mouse    (pointer, scroll)  |
   |   core/mapper                 (button -> action) |
   |   core/flower + core/predict  (keyboard mode)    |
   +--------------------------------------------------+
          |  events and actions                |  view data
          v                                    v
 platform/<os>/inject (SendInput)       platform/<os>/ui_* overlays
                                         platform/<os>/uia_nav (worker)
```

## Ground rules

1. **No third-party code or assets.** A platform layer may only use what its operating system provides plus the C standard library.
2. **The core is portable C99.** Files in `src/core/` include no platform headers and do no I/O; they take text and numbers in and give actions and numbers out. They build warning-free with `-std=c99 -Wall -Wextra -pedantic -Werror` on gcc and clang and with `/W4` on MSVC.
3. **Platform layers are thin.** Anything that could be shared belongs in the core.
4. **Buttons are named by position** (`PAD_SOUTH`, `PAD_EAST`, `PAD_WEST`, `PAD_NORTH`), never by a maker's symbols.
5. **Identity comes from `src/version.h`:** the name, folder, executable name and version.

## The core (`src/core/`)

| Module | Purpose |
|---|---|
| `pad` | `pad_state` (connected, button mask, both sticks, both triggers) and the `pad_button` enum. `pad_digitize_triggers()` turns trigger values into `PAD_LT`/`PAD_RT` bits with hysteresis; button names for the config. |
| `keys` | Portable `key_code` values and their config names (`key_name`, `key_from_name`). Each platform maps them to its own codes. Text is never sent as key presses, only as Unicode characters. |
| `stick` | `stick_shape_apply()` (radial dead zone, outer radius, response curve) and `stick_sector()` (which of N equal sectors a stick points into). |
| `mouse` | `mouse_step()` and `scroll_step()`: pointer pixels and wheel units per tick from shaped stick values, with sub-pixel carry, acceleration and precision blending. |
| `mapper` | `action` (mouse, keys, keyboard, radial, switcher, nav, precision, toggle, voice), `binding`, `profile` and the `mapper` state machine that turns button changes into `map_event` values (tap, hold, layers, auto-repeat). `action_parse()` and `action_format()` give the text form used in the settings file. |
| `flower` | The flower keyboard: the left stick picks one of eight petals, the four face buttons type its four characters. `flower_update()` turns pad state into `flower_event` values (text, key, close, accept or move through suggestions, voice); `flower_char()` tells the platform layer what to draw. English and Turkish layouts, three layers. |
| `predict` | Word prediction learned from what is typed with the keyboard, with Turkish-aware case folding and a plain text store (`predict_load`, `predict_save`). |
| `config` | `config` (all settings), `config_defaults()`, `config_parse()` for the INI text, `config_default_text()` for the commented default file, and `config_match()` to pick the profile for an executable name. |

The same structures are used everywhere: the mapper reads a `profile`, the platform layer fills a `pad_state`, and neither knows how the other works.

## The Windows layer (`src/platform/win32/`)

| Module | Purpose |
|---|---|
| `main` | Entry point and main loop. One UI thread owns every window, the message queue and all input processing. A 250 Hz high-resolution waitable timer paces the loop. |
| `pad_xinput` | Reads the controller through XInput and fills `pad_state`; sends rumble. |
| `inject` | Sends mouse movement, clicks, wheel and key events with `SendInput`, and Unicode text with `KEYEVENTF_UNICODE`. Maps `key_code` to virtual keys. |
| `tray` | Notification area icon and menu. |
| `sys` | Paths (`%APPDATA%\Dosteer` or portable next to the exe), loading and automatic reloading of the settings file, the foreground executable name, full-screen detection, start with Windows. |
| `ui_*` (declared in `ui.h`) | Overlays: flower keyboard (`osk_*`), radial menu (`radial_*`), window switcher with live DWM thumbnails (`switcher_*`), toast and element highlight (`toast_show`, `nav_flash`). All are topmost, click-through layered windows with `WS_EX_NOACTIVATE`, drawn with GDI+, so injected keys go to the app you were using. All calls come from the UI thread. |
| `uia_nav` | Nearest-element navigation with UI Automation. All UI Automation calls run on a worker thread (COM MTA) because a slow or hung app can block them for seconds; the UI thread asks with `uia_request_nav()`, is notified with a posted message, and collects the answer with `uia_take_result()`. The worker also tracks keyboard focus so `uia_focus_is_password()` is cheap to call every tick. |

## Data flow per tick

1. Read the controller into a `pad_state`; digitize the triggers.
2. If the program is paused (by hand, by a full-screen window, or by a listed app) only the pause gesture (`profile_toggle_button()`) is watched.
3. Otherwise, depending on the mode:
   - **Desktop:** shape both sticks (`stick_shape_apply`), turn them into pointer and scroll movement (`mouse_step`, `scroll_step`) according to the profile's stick roles, feed the buttons to `mapper_update()` and carry out the resulting `map_event` values through `inject`. Precision comes from `mapper_precision()`.
   - **Keyboard:** `flower_update()` consumes the pad state and returns `flower_event` values, typed through `inject`; `predict` supplies suggestions and is fed completed words unless the focused field is a password; `osk_show()` redraws only when something visible changed.
   - **Radial:** the sticks pick a slot with `stick_sector()`; releasing the trigger runs the chosen `action`.
   - **Switcher:** stick or d-pad moves the selection, buttons activate, close or cancel.
4. On a config file change, parse the new text, switch profiles with `mapper_set_profile()` (which releases anything held first) and keep the old settings if parsing fails badly.
5. When the foreground executable changes, pick the matching profile with `config_match()`.

## Modes

| Mode | Entered by | Left by |
|---|---|---|
| Desktop | default | an action that opens another mode |
| Keyboard | `ACT_KEYBOARD` | close petal action, `back`, or toggling again |
| Radial | `ACT_RADIAL` held | release of the button |
| Switcher | `ACT_SWITCHER` | activate or cancel |
| Paused | `ACT_TOGGLE` hold, full-screen window, listed app | the same gesture, or leaving the full-screen window |

## Adding a platform

A new platform provides the same small set of services and reuses `src/core/` unchanged:

- **Controller input:** fill a `pad_state` every tick (Linux: evdev; macOS: IOKit HID or the game controller API). Map the device's buttons to the positional `pad_button` values.
- **Input injection:** mouse motion, buttons and wheel, `key_code` key events, and Unicode text (Linux: uinput; macOS: CGEvent).
- **System services:** settings and data paths, config reload, the foreground application name, full-screen detection, start at login.
- **Overlays:** draw the keyboard from `flower_char()`, the radial menu, the switcher and toasts without taking focus.
- **Element navigation (optional):** the platform's accessibility API (AT-SPI on Linux, the Accessibility API on macOS).

Put the code in `src/platform/<os>/`, add the build to the CI, and keep the core tests green on every system.
