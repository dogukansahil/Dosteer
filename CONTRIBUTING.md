# Contributing to Dosteer

Thanks for your interest! Bug reports, ideas and pull requests are all welcome.

## Before you start

- For anything larger than a small fix, please open an issue first so we can agree on the approach.
- Read [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) and [docs/CONTROLS.md](docs/CONTROLS.md). The most important rules are:
  - **Plain C, operating system APIs only.** No third-party libraries. Do not copy code from other projects, even small snippets.
  - **No third-party assets.** Do not add icons, fonts, images or sounds you did not create yourself.
  - **`src/core/` is portable C99** with no OS headers and no I/O. Anything that is not about talking to the operating system belongs there.
  - **Name buttons by position** (south, east, west, north, lb, rb, lt, rt, back, start), never by a controller maker's letters, colours or symbols, in code, settings, documents and the interface.
  - **Every source file starts with** `/* SPDX-License-Identifier: GPL-3.0-only */`.
  - **English** for code, comments, documents and the interface text of the default settings.

## Building and testing

On Windows, with the MSVC Build Tools, run `build.bat` to build and `build.bat test` to run the tests. Every change to the core should come with a test case in `tests/test_core.c`. The core must also build on gcc and clang:

```sh
gcc -std=c99 -Wall -Wextra -pedantic -Werror tests/test_core.c src/core/*.c -Isrc -lm -o test_core && ./test_core
```

## Code style

- C99 in `src/core/`, C11 is fine in platform code.
- 4 spaces, no tabs, braces on the same line except for function bodies.
- Keep functions small and names descriptive; comment *why*, not *what*.
- The build must stay warning-free (`/W4` on MSVC, `-Wall -Wextra -pedantic` on gcc and clang).
- The program's name, folder and executable name come from `src/version.h`; do not write them as literals elsewhere.

## Pull requests

- One topic per pull request, with a clear description of what changes for the user.
- Update `CHANGELOG.md` under *Unreleased*.
- Say which controller and Windows version you tried it with when the change touches input or the overlays.

## Versions and releases

The rules are at the top of [CHANGELOG.md](CHANGELOG.md). To release:

1. Move the *Unreleased* entries in `CHANGELOG.md` under the new version and date.
2. Update the numbers in `src/version.h` and the resource script.
3. Commit, then tag `vX.Y.Z` and push the tag. The CI builds `Dosteer.exe` and attaches it, with a SHA-256 checksum, to the GitHub release.

## License of contributions

By submitting a contribution you agree that it is your own original work and that it is licensed under the [GNU GPL version 3](LICENSE) (`GPL-3.0-only`), the same license as the rest of the project.
