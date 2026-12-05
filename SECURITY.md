# Security policy

Dosteer injects keyboard and mouse input into other programs, the same way a physical keyboard and mouse do, and it reads a game controller. It is meant to be run by the person sitting at the PC.

## What the program does to stay safe

- It has **no network code**: it does not go online, does not check for updates and sends no telemetry.
- It only reads the controller and your settings file, and sends ordinary input through the operating system. It does not read the screen contents or what other programs type; the one exception is the word suggestions, which are learned only from text typed with its own on-screen keyboard, and never while a password field has focus.
- It does not run other programs. Bindings can only press keys, move or click the mouse and open its own overlays.
- It cannot send input to the secure desktop (UAC prompts, Ctrl+Alt+Del, the sign-in screen) and does not try to; windows of programs running as administrator ignore it unless it is run as administrator too.
- The settings file is parsed with fixed limits; a malformed file only produces skipped lines.

Anyone who can edit your settings file can make the program press keys on your behalf, so keep `%APPDATA%\Dosteer` as protected as the rest of your user profile.

## Reporting a vulnerability

Please do not open a public issue. Use GitHub's private vulnerability reporting on this repository (*Security > Report a vulnerability*) and include the steps or a sample settings file that shows the problem. You can expect a first answer within a week.
