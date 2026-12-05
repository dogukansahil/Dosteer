# Controls and settings

Buttons are named by **position**, not by any controller maker's letters or
symbols:

```
          north
    west         east
          south
```

On an Xbox-style controller, south is the bottom face button and north the
top one. `lb`/`rb` are the shoulder buttons, `lt`/`rt` the triggers, `back`
and `start` the two small centre buttons, `lstick`/`rstick` the stick clicks
and `up`/`down`/`left`/`right` the d-pad.

## Settings window

Everything below can be changed in the settings window, without editing a
file. Open it with **Settings...** in the notification area menu (the bold
item) or by double-clicking the notification area icon. Opening it again
brings the open window to the front.

Every change applies at once and is saved by itself a moment later; the
footer shows *Saved* when it is on disk. There is no OK or Apply button.

| Page | What it holds |
|---|---|
| General | Enabled when it starts, start with Windows, pause in full-screen games, the pause hold time, the apps that never pause and the apps that always pause, the keyboard layout, learning words for suggestions, rumble and the hold time for buttons |
| Pointer | Pointer speed, acceleration time and boost, precision speed, pointer magnet, scroll speed, smooth scrolling, and the dead zone and curve of each stick |
| Buttons | The profile to edit (Default or an app profile), what each stick does, and for every button its press and hold action and its two-button combinations |
| Command menu | The label and action of each of the eight slots of the radial menu |
| About | Version and licence, install, update or uninstall, *Open settings folder*, *Open settings file* and *Reset everything* |

On the **Buttons** page each action box opens the action picker: actions
grouped as Mouse, Windows, Tabs and pages, Media, Keys and Program, plus
**Key combination...** (choose Ctrl, Alt, Shift, Win and a key, or press
them on a keyboard) and **Nothing**. **+ Combo** adds a two-button
combination: hold the button of that row, then press the one you choose.
**+ App profile** makes a profile for an open app; it starts as a copy of
Default, and **Reset to default** makes it one again. A face button or
d-pad button of the Default profile set to type a plain letter, digit or
space is marked *This types a letter in every app*.

### With the controller

While the settings window is in front the controller works it, not the
desktop:

| Button | In the settings window |
|---|---|
| d-pad | Move between controls (hold to repeat) |
| d-pad left / right on a slider or a choice | Change it (hold to go faster) |
| `south` | Select, switch, open; on a text field, type with the keyboard |
| `east` | Back: close a dialog, then go to the page list, then close the window |
| `lb` / `rb` | Previous / next page; in the action picker, previous / next group |
| `lt` / `rt` | Previous / next page |
| `north` | Open the flower keyboard |
| `start` | Close the window |
| sticks | Move the pointer and scroll as usual |

The footer of the window shows which buttons do what at the moment. A button
that is held when the window comes to the front, or when it closes, does
nothing until it is released.

## Controls guide

The first time the program starts it shows the controls guide: a drawing
of a controller with what every button does in the profile in use. Press
any button to close it. Open it again at any time with `back` + `start`
(hold `back`, press `start`) or with **Show controls** in the notification
area menu. It closes by itself after a minute and a half.

## Desktop mode (default profile)

It works like a mouse: the left stick moves the pointer, the right stick
scrolls, the left shoulder button is the left mouse button and the right
shoulder button the right one. The triggers move between tabs (left:
previous, right: next) and the d-pad is the arrow keys, for lists, menus,
files and video seeking. Holding `lb` turns the d-pad into window sizing. Every switch is shown: the window in front gets a
thin accent outline for two seconds, and a tab or window switch shows the
new tab's or window's title near the bottom of the screen.

| Input | Tap | Hold |
|---|---|---|
| Left stick | Move the pointer | |
| Right stick | Scroll (vertical and horizontal) | |
| `lb` | Left click (hold and move the pointer to drag) | Window size layer: hold, then the d-pad |
| `rb` | Right click | |
| `lt` | Previous tab (Ctrl+Shift+Tab) | Media layer, see below |
| `rt` | Next tab (Ctrl+Tab) | Tabs and pages layer, see below |
| `south` | Left click too (hold to drag) | |
| `east` | Escape | |
| `west` | Command menu: hold, aim with a stick, release to run | |
| `north` | Open the flower keyboard | |
| d-pad | Arrow keys (repeat while held) | |
| `back` | Window switcher | Window layer, see below |
| `start` | Start menu (Windows key) | **Pause / resume** (1 second) |
| `lstick` | Middle click | |
| `rstick` | Voice typing (Win+H) | |

The everyday things are one press away. Everything else is two buttons:
hold a layer button and press a second one. Hold a layer button for a
moment and a panel shows what each button does with it, so nothing has to
be remembered.

**Window size layer** (hold `lb`, then the d-pad):

| Button | Action |
|---|---|
| `up` | Window to full size |
| `down` | Window back to a normal, free size: the one it had before, or a comfortable size in the middle of the screen (never hides it) |
| `left` / `right` | Window to the left / right half of the screen |
| two d-pad directions | Window to that quarter (`down` + `left`: bottom left) |

`lb` is still the left mouse button. When it is pressed, the program waits
for what comes next: a d-pad press sizes the window and nothing is
clicked; moving the pointer presses the button at the spot where `lb` was
pressed and drags; releasing it without either is an ordinary click.

**Window layer** (hold `back`, then press):

| Button | Action |
|---|---|
| `lb` / `rb` | Previous / next window, straight away |
| `north` | Task view (Win+Tab) |
| `south` | Full screen (F11) |
| `east` | Close window (Alt+F4) |
| `west` | Show desktop (Win+D) |
| `lt` / `rt` | Move to the monitor on the left / right (Win+Shift+Left / Right) |
| `start` | Show the controls guide |

**Tabs and pages layer** (hold `rt`, then press):

| Button | Action |
|---|---|
| `up` / `down` | Page Up / Page Down |
| `left` / `right` | Back / Forward (Alt+Left / Alt+Right) |
| `south` | New tab (Ctrl+T) |
| `east` | Close tab (Ctrl+W) |
| `west` | Reopen the last closed tab (Ctrl+Shift+T) |
| `north` | Reload (F5) |

**Media layer** (hold `lt`, then press):

| Button | Action |
|---|---|
| `up` / `down` | Volume up / down |
| `left` / `right` | Previous / next track |
| `south` | Play / pause |
| `north` | Mute |
| `west` | Video full screen, in a browser only (the `f` key; elsewhere it would type an f) |

A short press of a layer button does its own action when released, so `lt`
alone still switches tabs and `back` alone still opens the window switcher.
Held long enough for the panel to appear and then let go without pressing
anything else, it does nothing: looking at the panel never changes a tab
or opens the switcher by accident. The one exception is `lb`, which still
clicks, as a mouse button would.

### Browser profile

Applies to `chrome.exe msedge.exe firefox.exe brave.exe opera.exe vivaldi.exe`
and inherits everything else from the default profile.

| Input | Tap | Hold |
|---|---|---|
| `east` | Back (Alt+Left) | |
| `north` | Flower keyboard | Address bar (Ctrl+L) |
| `lt` + `west` | Video full screen (`f`) | |

## Pointer magnet

The pointer helps with aiming at buttons and links, without anything new to
learn:

- Pushing the stick far, the pointer moves freely and sticks to nothing.
- Moving slowly toward a button or link nearby, the pointer is drawn to it.
- Over a button or link, the pointer moves at half speed, so it does not
  overshoot.
- Letting go of the stick just short of one, the pointer settles on its
  centre.
- A thin ring shows what a click would hit.

It stays out of the way where it would hurt: never while a mouse button is
held (dragging, selecting text), never in text fields, never over large
areas such as lists or page bodies, and not with the precision trigger
pulled. The targets come from Windows UI Automation; in an app that does
not report its elements the pointer simply works as before.

`magnet` in `[mouse]` sets the strength (0 off, 1 normal, 2 strong), and
**Pointer magnet** in the tray menu switches it off and on until the
program restarts.

## Radial menu (command menu)

Hold `west`, point either stick at a slice, release `west`. Releasing with the
sticks centred cancels.

| Slot | Direction | Action |
|---|---|---|
| 1 | up | Copy (Ctrl+C) |
| 2 | up-right | Paste (Ctrl+V) |
| 3 | right | Undo (Ctrl+Z) |
| 4 | down-right | Redo (Ctrl+Y) |
| 5 | down | Close window (Alt+F4) |
| 6 | down-left | Screenshot (Win+Shift+S) |
| 7 | left | Task view (Win+Tab) |
| 8 | up-left | Show desktop (Win+D) |

## Window switcher

`back` opens it. Left stick or d-pad moves the selection, `south` switches to
the selected window, `west` closes the selected window, `east` or `back`
cancels.

## Flower keyboard

The keyboard never takes focus: text goes to the app you were using.

| Input | Action |
|---|---|
| Left stick | Pick a petal (eight directions) |
| Face button, petal picked | Type the character shown at that position on the petal |
| `south`, stick centred | Space |
| `west`, stick centred | Backspace (repeats) |
| `north`, stick centred | `.` (full stop) |
| `east`, stick centred | Close the keyboard |
| `lt` (hold) | Upper case while held |
| `lstick` | Caps lock |
| `lb` | Switch letters / numbers and symbols |
| `rb` | Accept the highlighted suggestion |
| d-pad up / down | Previous / next suggestion |
| d-pad left / right | Move the text cursor (repeats) |
| `start` | Enter |
| `back` | Close the keyboard |
| `rstick` | Voice typing |
| Right stick | Scroll, as in desktop mode |

A petal is picked when the stick is pushed past half way and stays picked
until the stick comes back near the centre (below 0.35).

### Layout

Letters are placed by how often they are used: the easiest positions get the
most common letters. Positions are ranked by face first, then petal:

- face order: `south`, `east`, `west`, `north`
- petal order: up (0), right (2), down (4), left (6), then up-right (1),
  down-right (3), down-left (5), up-left (7)

Filling goes face by face: the first eight characters land on the `south`
position of petals 0, 2, 4, 6, 1, 3, 5, 7, the next eight on `east`, and so
on. Lower case character order:

- English (`en`): `e t a o i n s h r d l c u m w f g y p b v k j x q z . , ? ! ' -`
- Turkish (`tr`): `a e i n r l ı d k m u y t s b o ü ş z g ç h ğ v c ö p f j q w x`

Upper case is the same layout in capitals (Turkish: `i` becomes `İ` and `ı`
becomes `I`; punctuation stays). The symbols layer, filled the same way:

`1 2 3 4 5 6 7 8 9 0 . , ? ! @ - ' " : ; / ( ) _ + = * & # % $ €`

(Turkish puts `₺` in place of `€`.) `layout = auto` picks `tr` when the
Windows display language is Turkish, otherwise `en`.

### Suggestions

Up to three completions of the word being typed, learned only from words you
type with this keyboard, stored in `words.txt` next to the settings file.
Nothing is learned or suggested while a password field has focus. Set
`learn_words = no` to turn learning off.

## Pausing

Hold `start` for one second to pause or resume. The controller rumbles and a
short message appears. While paused only this gesture is watched. The
program also pauses itself while a full-screen game is in front
(`pause_in_fullscreen`) and while any app listed in `pause_apps` is in front.
Full screen does not pause the browsers and video players listed in
`fullscreen_apps`, so a full-screen video can still be paused, sought and
left with the controller.

## Settings file

The settings window covers everyday use; this section describes the file
behind it, for advanced use and for sharing a setup. *Open settings file* on
the About page of the settings window opens it.

`%APPDATA%\Dosteer\config.ini`, or `config.ini` next to the program
(portable mode). It is written with every default and a comment the first
time the program starts, and reloaded automatically when saved. The
settings window saves to the same file: it rewrites the whole file, so
comments added by hand are not kept, and app profiles list only what
differs from the default profile.

```ini
; Lines starting with ; or # are comments.
; Buttons: south east west north lb rb lt rt back start lstick rstick up down left right

[general]
enabled = yes                ; start enabled
rumble = yes                 ; short vibration on pause / resume and similar
pause_in_fullscreen = yes    ; full-screen games; not the apps below
fullscreen_apps = chrome.exe msedge.exe firefox.exe brave.exe opera.exe vivaldi.exe vlc.exe mpv.exe mpc-hc64.exe mpc-be64.exe potplayermini64.exe wmplayer.exe microsoft.media.player.exe
pause_apps =                 ; e.g. game.exe other.exe
toggle_hold_ms = 1000

[mouse]
speed = 1600                 ; pixels per second at full stick
accel_time = 0.6             ; seconds at full stick before full boost (0 = off)
accel_boost = 1.8
precision = 0.25             ; speed factor with the precision trigger fully pulled
scroll_speed = 14            ; wheel notches per second at full stick
smooth_scroll = yes
scroll_invert = no
magnet = 1.0                 ; help aiming at buttons and links: 0 = off, 1 = normal, 2 = strong

[sticks]
left_deadzone = 0.15
left_outer = 0.95
left_curve = 2.0
right_deadzone = 0.15
right_outer = 0.95
right_curve = 1.6

[timing]
hold_ms = 450
repeat_delay_ms = 400
repeat_ms = 55

[keyboard]
layout = auto                ; auto, en or tr
learn_words = yes

[radial]
; slot = Label | action      (slot 1 is up, then clockwise)
1 = Copy | keys ctrl+c
2 = Paste | keys ctrl+v
3 = Undo | keys ctrl+z
4 = Redo | keys ctrl+y
5 = Close window | keys alt+f4
6 = Screenshot | keys super+shift+s
7 = Task view | keys super+tab
8 = Show desktop | keys super+d

; Actions: none, mouse left|right|middle|x1|x2, keys a+b+c (modifiers first),
; keyboard, radial, switcher, precision, toggle, voice, guide, nav up|down|left|right,
; window prev|next|maximize|minimize|up|right|down|left
; button = tap action, button.hold = hold action,
; modifier+button = [Label |] layer action
[profile default]
left_stick = mouse           ; mouse, scroll or none
right_stick = scroll
lb = mouse left             ; left shoulder = left mouse button (hold to drag)
rb = mouse right            ; right shoulder = right mouse button
lt = keys ctrl+shift+tab    ; left trigger = previous tab
rt = keys ctrl+tab          ; right trigger = next tab
south = mouse left
east = keys escape
west = radial               ; command menu: copy, paste, undo...
north = keyboard
back = switcher
start = keys super
start.hold = toggle
lstick = mouse middle
rstick = voice
up = keys up                ; d-pad = arrow keys: lists, menus, files, video seek
down = keys down
left = keys left
right = keys right
; Layers: hold the first button, press the second. lt = media, rt = tabs and pages,
; back = windows. Optional label before | is shown on screen while the layer is held.
lt+up = Volume up | keys volume_up
lt+down = Volume down | keys volume_down
lt+left = Previous track | keys media_prev
lt+right = Next track | keys media_next
lt+south = Play / pause | keys media_play_pause
lt+north = Mute | keys volume_mute
rt+up = Page up | keys page_up
rt+down = Page down | keys page_down
rt+left = Back | keys alt+left
rt+right = Forward | keys alt+right
rt+south = New tab | keys ctrl+t
rt+east = Close tab | keys ctrl+w
rt+west = Reopen tab | keys ctrl+shift+t
rt+north = Reload | keys f5
; lb + d-pad sizes the window: up full, down normal, left / right half,
; two directions together a quarter (lb + down + left: bottom left).
; lb alone still clicks; moving the pointer with lb held drags.
lb+up = Full size | window up
lb+down = Normal size | window down
lb+left = Left half | window left
lb+right = Right half | window right
back+lb = Previous window | window prev
back+rb = Next window | window next
back+south = Full screen | keys f11
back+east = Close window | keys alt+f4
back+west = Show desktop | keys super+d
back+north = Task view | keys super+tab
back+lt = To left monitor | keys super+shift+left
back+rt = To right monitor | keys super+shift+right
back+start = Show controls | guide

; Other profiles start as a copy of the default one; list only the differences.
[profile browser]
match = chrome.exe msedge.exe firefox.exe brave.exe opera.exe vivaldi.exe
east = keys alt+left
north.hold = keys ctrl+l
lt+west = Video full screen | keys f
```

### Binding syntax

- `button = action` sets the tap action, `button.hold = action` the hold
  action, `modifier+button = action` a layer action.
- A layer action may start with a label and `|`, as in
  `back+up = Maximize | keys super+up`. The label (up to 23 bytes) is what
  the on-screen panel shows; without one the panel describes the action
  itself.
- Actions: `none`, `mouse left|right|middle|x1|x2`, `keys a+b+c` (modifiers
  first), `keyboard`, `radial`, `switcher`, `precision`, `toggle`, `voice`,
  `guide`,
  `nav up|down|left|right`, `window prev|next|maximize|minimize|up|right|down|left`.
- `window up|right|down|left` size the window by direction, as the d-pad
  does: up alone is full size, down alone the size the window had before
  it was first placed, left / right a half, and two held together (pressed
  within about 70 ms, or one added while the other is held) a quarter.
- `window prev` / `window next` switch straight to the previous / next
  window. Presses less than about two seconds apart walk one fixed list,
  so every open window can be reached; after a pause, `prev` is the window
  used just before. `nav` jumps the pointer to the nearest clickable
  element in that direction (the d-pad default of earlier versions).
- Key names: `a`-`z`, `0`-`9`, `f1`-`f12`, `enter`, `escape`, `backspace`,
  `tab`, `space`, `insert`, `delete`, `home`, `end`, `page_up`, `page_down`,
  `left`, `right`, `up`, `down`, `ctrl`, `shift`, `alt`, `super`, `caps_lock`,
  `print_screen`, `menu`, `volume_up`, `volume_down`, `volume_mute`,
  `media_play_pause`, `media_next`, `media_prev`, `media_stop`,
  `browser_back`, `browser_forward`, `browser_refresh`, `browser_home`.
- `precision` (slow pointer, analog on a trigger) is not bound by default;
  bind it to a button if you want it, e.g. `lstick = precision`.
- `[profile name]` sections other than `default` need a `match =` line with
  executable names. They start as a copy of the default profile, so only the
  differences need to be written. Up to 16 profiles.

## What cannot be controlled

Windows does not let any program send input to the secure desktop: the UAC
prompt, Ctrl+Alt+Del screen and sign-in screen. Windows of programs running
as administrator (Task Manager, for example) ignore input from a normal
program. When Steam is running, Steam Input may take the controller for
itself; turn off Steam Input for desktop use if buttons do nothing.
