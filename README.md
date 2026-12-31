# glosfiles

A gamepad-controlled text-mode file explorer for the **R36S running goodluckOS**.
Written in C++17, with no ncurses/SDL, reading `/dev/input/event*` directly. The armhf binary is
static: **install `glosfiles.zip` through the goodluckOS App Installer, with no system rebuild**.
The interface ships **Portuguese and English in the same binary**; there is no second app version
to download and no second copy of the executable.

- Repository: <https://github.com/Walrusbane524/glosfiles>
- Current version: **1.5.0**
- Documentation in Portuguese: [README.pt-BR.md](README.pt-BR.md)
- Changelog: [CHANGELOG.md](CHANGELOG.md) (English) / [CHANGELOG.pt-BR.md](CHANGELOG.pt-BR.md) (Portuguese)
- Alternative installation methods: [INSTALL-ALTERNATIVE.md](INSTALL-ALTERNATIVE.md) (English) /
  [INSTALL-ALTERNATIVE.pt-BR.md](INSTALL-ALTERNATIVE.pt-BR.md) (Portuguese)
- Code review and known risks: [REVISAO.md](REVISAO.md) (Portuguese)
- License: **GPL-2.0-only** ([LICENSE](LICENSE))
- Guide for developers (invariants, commands and review gate): [AGENTS.md](AGENTS.md) (Portuguese)

## Installation: App Installer (goodluckOS main)

The default method on current goodluckOS is to install the `glosfiles.zip` package through the
**App Installer**. The package follows the goodluckOS app format
([PR #103](https://github.com/CodeZombie/goodluckOS/pull/103), merged into `main` on 2026-12-27 in
commit `078c829924f59c08a37246c48005c432fcc035b1`). It works on builds that include the App
Installer and the launcher **Apps** row (`main` since that merge).

1. Download `glosfiles.zip` from the Releases page and copy it to the HOME `apps` folder
   (`/home/player/apps`; without OTG, copy it through the TF-1 HOME partition in a card reader,
   without extracting the zip).
2. On the console, open **System > App Installer**.
3. Select `glosfiles.zip` on the zips tab and confirm with **A** (the dialog asks for
   confirmation). The installer checks the whole package (each file's CRC, names, free space),
   extracts it to `HOME/apps/glosfiles` and deletes the zip.
4. Go back to the launcher: the app appears in the **Apps** row (right below System) as
   **glosfiles**, with the 48x48 folder icon matching the system icons. Press **A** to open it.
5. To close it: **Start > Exit** menu, or **START + SELECT** (closes any app through `appctl`;
   glosfiles handles `SIGTERM` by restoring the terminal).

To update without uninstalling or reinstalling everything, use `update.zip` (or `glosfiles.zip`):
copy it to `HOME/apps` and select it in the App Installer; the installer replaces the app files
and preserves the existing `data/` folder, where glosfiles stores the chosen language
(`data/language`). `update.zip` has the same App Installer layout and can also be extracted over
an existing `glosfiles/` folder for an in-place file update that leaves `data/` untouched.
Uninstalling removes the entire app folder. To uninstall: in the App Installer, on the installed
apps tab, choose **glosfiles**. For goodluckOS builds without the App Installer, see
[INSTALL-ALTERNATIVE.md](INSTALL-ALTERNATIVE.md).

What the launcher does with this package: `COMMAND=./glosfiles` runs with the
`/home/player/apps/glosfiles` folder as the working directory, through `appctl`, and `TERMINAL=1`
hands `/dev/tty1` to the app. The zip's `app.puppy` is (the source file has comments at the top):

```ini
[ENTRY]
NAME=glosfiles
DESCRIPTION=Browse and manage files with the gamepad
COMMAND=./glosfiles
ICON=icon.png
VERSION=1.5.0
TERMINAL=1
```

The zip contains 4 files (`app.puppy`, a 48x48 `icon.png`, the static ARM binary and
`LICENSE`). It was
validated against the same rules as the zip reader in the App Installer's `app-installer.cpp`
(no zip64, password, links or paths outside the folder; CRC for each file; PNG icon), and the
`app.puppy` command was executed from the extracted folder under ARM emulation. The installer's
version anchor is goodluckOS `main` commit `078c829924f59c08a37246c48005c432fcc035b1` (PR #103
merge; the file is identical to the reviewed PR head `a7c9b18`).
`tests/app_installer_real_test.py` compiles the real C++ reader from that commit and checks
`glosfiles.zip` (and rejects a corrupted zip).

## Controls

| Action | Gamepad | Keyboard (PC testing) |
| :--- | :--- | :--- |
| Move selection (hold to accelerate) | D-pad / left stick | Arrow keys |
| Open folder / read text file / confirm | A (physical) | Enter |
| Back / close viewer / cancel | B (physical) | Esc |
| Copy selected item to the other panel | X | X |
| Move selected item to the other panel | Y | Y |
| Previous / next page; scroll the viewer; move the text cursor while typing | L1 / R1 (L / R) | Page Up / Page Down |
| Places menu | Select | Tab |
| Actions menu / exit | Start | M |

The official goodluckOS gamepad profile maps the **physical A button** to `BTN_B` in evdev and B
to `BTN_A`; the app follows that profile. If A and B are swapped on your device, use `--swap-ab`
in the shortcut's command or `GLOSFILES_SWAP_AB=1`.

### Start menu

Copy to the other panel, move to the other panel, rename, new folder, delete, **Extract ZIP**,
show hidden files, places, **language / idioma**, help and exit.

### Language (Portuguese and English)

- A single binary contains both interfaces (a few KB of extra text, instead of a second static
  executable of ~680 KB and another launcher entry).
- In the **Start** menu, **Idioma / Language** switches between Portuguese and English on the fly;
  the choice is saved in `data/language` inside the app folder
  (`/home/player/apps/glosfiles/data/language`); the App Installer preserves that file when
  updating.
- You can also force it on the command line: `--lang pt`, `--lang en` or `GLOSFILES_LANG=en`.
  Precedence is `--lang` > `GLOSFILES_LANG` > saved `data/language` > `LC_ALL`/`LC_MESSAGES`/`LANG`
  (prefix `en` or `pt`) > Portuguese. `--help` also respects `--lang`.
- Filesystem error messages, the virtual keyboard, confirmations, help and metadata are
  translated along with the rest of the screen.

### Virtual keyboard

- Numbers, letters, `- _ . /`, space, delete, clear, `<` / `>` or L1 / R1 (L / R buttons; Page Up /
  Page Down on a PC keyboard) to move the cursor inside the text, OK and cancel.
- The text cursor blinks while editing, so it is easy to distinguish from letters.
- **SHIFT** toggles upper/lower case; **123 / ABC** switches to the symbols page.
- Invalid names are refused with a warning: empty, `.`, `..`, `/`, control characters and, on
  FAT/exFAT, `<>:"/\|?*`, trailing dots and leading/trailing spaces.

### File viewer

Press **A** on a file to open the built-in read-only text viewer. It does not change the file.

- Reads text that Notepad could display: UTF-8 (with or without BOM), UTF-16 LE/BE (with BOM,
  plus plain ASCII UTF-16 without BOM) and ANSI/Windows-1252. Invalid UTF-8 bytes after a UTF-8
  BOM become `?`; control characters are neutralised for the terminal.
- Binary files (NUL bytes or too many control characters) are refused with an error message.
- CRLF and lone CR become LF; TAB expands to four spaces; long lines wrap to the terminal width
  (80 or 60 columns), preserving paragraphs and breaking long words.
- **Up/Down** scroll one line; **L1/R1** (Page Up / Page Down) scroll one page; **B** closes the
  viewer and returns to the same panel selection. The title shows the file name and line range;
  empty files show `(empty file)`.
- Files up to **16 MB** and **100,000 visual lines** are supported; larger files are refused
  instead of loading too much into memory. The viewer is read-only: there is no editing or saving.

## What the app does

- Two panels (A and B) with name, type (`D` folder, `F` file, `L` link, `?` other), size, date and
  free space on the active volume.
- **Full selected name:** the `Selected:` line shows the whole name; when it does not fit in 80
  columns, the text scrolls like a marquee (pause at the start, one column every 120 ms, pause at
  the end and starts again) without taking lines away from the list. If the name fits, it stays
  still.
- **Idle line:** when there is no recent message, the line above the hints shows the selected
  item's type, size and modification date (or says the folder is empty). The green/red action
  message appears in the same place and, when you move the selection, the item data comes back.
- **Fast scrolling:** holding D-pad or the stick repeats after 350 ms, starts at one item every
  60 ms and accelerates to one every 25 ms after six steps, so long folders are quick to cross;
  **L1/R1** jump a page at a time.
- Copy, move, delete (with confirmation), rename and create folder operations.
- Built-in read-only text viewer opened with **A** on a readable text file; binary files are
  refused with a clear message.
- ZIP extraction in the **Start** menu: **Extract ZIP** extracts a selected `.zip` into the
  current folder (stored/Deflate, CRC checked, without overwriting), with progress and
  cancellation. Compressing to ZIP is not offered in the menu.
- Shortcuts to Home, ROMs, Saves and RetroArch States, the TF-2 card (when mounted) and the system
  root (read-only).
- Copy with free-space check, a hidden short-named temporary file, `fsync` and atomic replacement.
  When moving between different volumes, the destination is synced before deleting the source.
- Confirmations default to **Cancel**; FAT/exFAT has no trash bin.
- Writing is allowed only under `/home/player` and a mounted `/media/external`. The default
  writable area is fixed and does not depend on `$HOME`. For development, `--allow-write DIR`
  replaces the default roots.
- The TF-2 card is monitored: if it is removed, panels go back to Home, open confirmations and
  keyboards on the card are cancelled and the mount is revalidated before executing.

## Building and testing

Basic requirements on a PC/server: `g++` with C++17, `make`, `python3` and `sha256sum`. Tests use
system temporary folders (`TMPDIR` or `/tmp`) and remove them at the end.

For the full targets, packages and CI, in addition to the basics: `busybox` (installer with BusyBox
`sh`), `shellcheck`, `zlib1g-dev` and network access for the real App Installer reader test to
download the pinned commit's `app-installer.cpp` (or use `--source PATH`), plus `zip`, `unzip`,
`file`, Zig 0.17.1 (or `g++-arm-linux-gnueabihf`) and `qemu-arm-static` to build and run the ARM
binary.

```sh
make check-version  # checks the version matches across the documented files
make check          # unit tests + pty + installer (sh)
make test-sanitize  # unit tests + pty with AddressSanitizer and UBSan
make test-busybox   # installer with sh and BusyBox utilities
make verify-all     # all of the above + ARM/App Installer package if QEMU and ARM compiler exist
make                # builds build/glosfiles (native, for tests)
make test           # unit tests only
make e2e            # pseudo-terminal end-to-end test
make test-install   # installer in a temporary HOME
make check-app-zip  # builds the ARM package and validates dist/glosfiles.zip (App Installer)
```

`make verify-all` skips the ARM package with a warning unless it finds **both** `qemu-arm-static`
in `PATH` (or `QEMU=...`) **and** an ARM compiler (`ZIG=...` or `zig`/`arm-linux-gnueabihf-g++` in
`PATH`). To build the static ARM binary and the packages:

```sh
ZIG=/path/to/zig make package
# or: ./scripts/build-armhf.sh   and   ./scripts/package.sh
```

The script uses **Zig 0.17.1** targeting `arm-linux-musleabihf` (Cortex-A7). If Zig is not
available, it tries `arm-linux-gnueabihf-g++`. Both paths build with
`-Wall -Wextra -Wpedantic -Werror` (just like native `make`). Outputs go to `dist/` (ignored by
Git):

- `glosfiles-armhf`: ELF32 ARM, EABI5, hard-float, static, stripped.
- `glosfiles.zip` and `.sha256`: **default package**, for the App Installer (goodluckOS main,
  PR #103), with `app.puppy`, `icon.png`, the binary and `LICENSE`, to copy into `HOME/apps`.
- `update.zip` and `.sha256`: update package in the same App Installer layout (preserves
  `data/` and supports extracting over an existing `glosfiles/` folder).
- `glosfiles-r36s.zip` and `.sha256`: alternative classic installer package, for builds without
  the App Installer or script installation on the console.
- `glosfiles-r36s/SHA256SUMS`: internal hash checked by the classic installer.

`make check-app-zip` detects `qemu-arm-static` in `PATH` (or accepts `QEMU=/path`) and runs:

- `tests/app_zip_test.py`, which reproduces the App Installer's `app-installer.cpp` inspection
  rules (main anchor `078c829`) and, with QEMU, extracts the zip into a temporary HOME and runs
  `./glosfiles` from the app folder in four runs (including reopening the app to validate the
  real `data/language` persistence);
- `tests/app_installer_real_test.py`, which downloads (or reads via `--source`) the pinned
  commit's `app-installer.cpp`, checks its SHA-256, compiles the real C++ reader with zlib and
  validates `glosfiles.zip` and a corrupted zip. Without QEMU, the first test warns and validates
  the package without executing the ARM binary.

The `.github/workflows/ci.yml` workflow runs, on every push and pull request, three jobs: `check`
(version, `make check`, ASan/UBSan and BusyBox), `shellcheck` (POSIX scripts) and `arm-package`
(ARM package with Zig 0.17.1, execution under QEMU and the real App Installer reader). The
two-front review gate is in [AGENTS.md](AGENTS.md) and in the pull request template.

## License

`glosfiles` is free software licensed under the **GNU General Public License, version 2 only
(GPL-2.0-only)**. Copyright (C) 2026 Guilherme de Menezes Furtado. See [LICENSE](LICENSE) for the
full license text. It comes with no warranty, to the extent permitted by law.

The complete corresponding source code is in this repository and in the source tree inside the
classic package (`glosfiles-r36s.zip`, see [INSTALL-ALTERNATIVE.md](INSTALL-ALTERNATIVE.md)) from
the same release.

## Publishing a release

1. Update the version in `src/main.cpp`, `packaging/app.puppy`,
   `packaging/rootfs/package/glosfiles/glosfiles.mk`, `packaging/LEIA-ME.txt`,
   `packaging/README.en.txt`, `README.md`, `README.pt-BR.md` and the title of `REVISAO.md`; add
   the release entry to `CHANGELOG.md` and `CHANGELOG.pt-BR.md`; run `make check-version`.
2. Run `make verify-all` and `QEMU=/path/qemu-arm-static ZIG=... make check-app-zip` (which also
   generates `dist/glosfiles.zip`, `dist/update.zip` and `dist/glosfiles-r36s.zip`).
3. Create the commit, the tag (`git tag vX.Y.Z`) and push to GitHub.
4. Create the GitHub release and attach `dist/glosfiles.zip`, `glosfiles.zip.sha256`,
   `update.zip`, `update.zip.sha256`, `glosfiles-r36s.zip`, `glosfiles-r36s.zip.sha256` and
   `dist/glosfiles-armhf`. Make it clear in the release that `glosfiles.zip` is the default
   App Installer package, `update.zip` updates an existing install preserving `data/` and
   `glosfiles-r36s.zip` (classic installer) is the alternative.

## Optional Buildroot integration

Not required for installation. It is only for anyone who wants to include the app in a future
goodluckOS firmware build. The files are in `packaging/rootfs/package/glosfiles/`:

1. Copy `packaging/rootfs/package/glosfiles/` and `src/*.cpp`/`src/*.hpp` into
   `rootfs/package/glosfiles/` in the goodluckOS clone (the `fonte/packaging/rootfs/package/glosfiles/`
   folder inside `glosfiles-r36s.zip` already has both).
2. Register `source "../package/glosfiles/Config.in"` in `rootfs/package/Config.in` and enable
   `BR2_PACKAGE_GLOSFILES=y` in the defconfig.
3. Add the shortcut to `apps.puppy` with `CATEGORY=Apps`, `TERMINAL=1` and
   `COMMAND=/usr/bin/glosfiles`.
4. Run the rootfs build as usual. The package installs `/usr/bin/glosfiles`, declares
   `GPL-2.0-only` and installs the license notice at
   `/usr/share/licenses/glosfiles/LICENSE`; it depends only on C++ already enabled
   (`BR2_INSTALL_LIBSTDCPP`).

## Layout

```text
src/            C++17 code (app, canvas, fsops, policy, keyboard, input, pathutil, i18n,
                textview, zipops, main)
tests/          tests.cpp, pty_test.py, install_test.sh, check_version.py,
                app_zip_test.py and app_installer_real_test.py
scripts/        build-armhf.sh, package.sh and make_icon.py (generates the 48x48 icon)
packaging/      classic installer, apps.puppy.entry, LEIA-ME (PT), README.en.txt (EN),
                app.puppy + icon.png for the App Installer and optional Buildroot files
.github/        CI workflow and pull request template with the review gate
LICENSE         GNU General Public License version 2 (GPL-2.0-only)
AGENTS.md       short guide (PT): invariants, commands, App Installer anchor and review gate
REVISAO.md      review findings (PT), fixes and residual risks
README.md       this English README; README.pt-BR.md is the Portuguese version
CHANGELOG.md    changelog (EN); CHANGELOG.pt-BR.md is the Portuguese version
INSTALL-ALTERNATIVE.md
                classic installer and other alternative methods (EN);
                INSTALL-ALTERNATIVE.pt-BR.md is the Portuguese version
```

## Limitations and what still needs checking on real hardware

- The default App Installer package (`glosfiles.zip`) was validated against the rules and real C++ reader
  from `app-installer.cpp` at goodluckOS `main` commit `078c829924f59c08a37246c48005c432fcc035b1`
  (PR #103 merged) and executed extracted under emulation; it was not installed through the App
  Installer screen nor opened by the main launcher on a console. If `app-installer.cpp` or the
  launcher changes, review the anchor (commit and SHA-256 in `AGENTS.md`) before updating the
  tests.
- **Not tested on a physical R36S.** Validation was done on the server (native and with
  AddressSanitizer/UBSan) and with the armhf binary under QEMU. Still needing hardware confirmation:
  real gamepad input, font/colours on the 640x480 console, real TF-2 mounting/removal and copy
  speed on SD cards. The owner validates each version on the physical R36S and records the outcome
  in [REVISAO.md](REVISAO.md); versions 1.3.0, 1.3.1, 1.4.0 and 1.5.0 await that check.
- The classic installer (see [INSTALL-ALTERNATIVE.md](INSTALL-ALTERNATIVE.md)) was tested in
  temporary folders with `sh`, `dash` and BusyBox `sh` (the latter automated in `make test-busybox`
  and CI), not on a real FAT32 console partition. On FAT32, `chmod`/`chown` may have no effect;
  permissions come from how HOME is mounted.
- Folder read errors (`EIO` from `readdir`) are injected in unit tests for listing, size, copy,
  move, delete and rename; a real kernel or SD-card I/O error was not triggered.
- The interface counts UTF-8 characters, not the display column width of CJK/emoji. Latin accented
  names work; wide or combining characters may misalign the screen.
- I/O failures during a regular copy may leave a hidden `.glosfiles-*` temporary file in the
  destination folder. A copy interrupted by power loss may also leave one; it does not replace the
  final file.
- There is no trash bin, multi-selection, persistent clipboard, content editor or progress
  while deleting folders.
- ZIP support is extraction-only in the app menu and covers stored and Deflate entries up to
  4 GB / 65535 entries; encrypted ZIPs, ZIP64, other compression methods (LZMA, Deflate64, etc.)
  and symlinks inside ZIPs are refused. Extracting never overwrites existing items and writes
  only to the current writable folder.
- The file viewer is read-only and limited to 16 MB and 100,000 visual lines. Binary detection
  is heuristic (NUL bytes or more than 10% control characters, including C1); UTF-16 without a
  BOM is recognised for ASCII-like text only, and display width counts UTF-8 characters, not
  CJK/emoji columns.
- Windows/FAT reserved names (`CON`, `NUL`, `COM1` etc.) are not blocked.
- Symlink protection uses `realpath` and no-follow operations; there is no isolation against a
  local attacker changing folders between the check and the operation.
- Mount identity (TF-2) is revalidated during copy/move and before destructive steps, but a card
  swap exactly between the check and the system call (or in the middle of a recursive removal)
  is still a small residual window; see [REVISAO.md](REVISAO.md).
- The depth limit for copying/deleting is 64 levels. Deleting a deeper tree is refused before
  removing any file.
