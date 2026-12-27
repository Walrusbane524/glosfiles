# glosfiles

A gamepad-controlled text-mode file explorer for the **R36S running goodluckOS**.
Written in C++17, with no ncurses/SDL, reading `/dev/input/event*` directly. The armhf binary is
static: **the default method is to install `glosfiles.zip` through the goodluckOS App Installer,
with no system rebuild**; the classic installer (`glosfiles-r36s.zip`) remains available as an
alternative for builds without the App Installer. The interface ships **Portuguese and English in
the same binary**; there is no second app version to download and no second copy of the executable.

- Repository: <https://github.com/Walrusbane524/glosfiles>
- Current version: **1.4.0**
- Documentation in Portuguese: [README.pt-BR.md](README.pt-BR.md)
- Code review and known risks: [REVISAO.md](REVISAO.md) (Portuguese)
- License: **GPL-2.0-only** ([LICENSE](LICENSE))
- Guide for developers (invariants, commands and review gate): [AGENTS.md](AGENTS.md) (Portuguese)

## Default installation: App Installer (goodluckOS main)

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
   **glosfiles**, with the 192x128 folder icon. Press **A** to open it.
5. To close it: **Start > Exit** menu, or **START + SELECT** (closes any app through `appctl`;
   glosfiles handles `SIGTERM` by restoring the terminal).

To update: copy the new zip to `HOME/apps` and install it again; the installer replaces the app
folder and preserves an existing `data/` folder, where glosfiles stores the chosen language
(`data/language`). Uninstalling removes the entire app folder. To uninstall: in the App Installer,
on the installed apps tab, choose **glosfiles**. If you already use the classic
installation in `/home/player/glosfiles`, uninstall it first with
`sh instalar-no-console.sh --uninstall` so you do not end up with two launcher entries.

What the launcher does with this package: `COMMAND=./glosfiles` runs with the
`/home/player/apps/glosfiles` folder as the working directory, through `appctl`, and `TERMINAL=1`
hands `/dev/tty1` to the app. The zip's `app.puppy` is (the source file has comments at the top):

```ini
[ENTRY]
NAME=glosfiles
DESCRIPTION=Browse and manage files with the gamepad
COMMAND=./glosfiles
ICON=icon.png
VERSION=1.4.0
TERMINAL=1
```

The zip contains 4 files (`app.puppy`, a 192x128 `icon.png`, the static ARM binary and
`LICENSE`). It was
validated against the same rules as the zip reader in the App Installer's `app-installer.cpp`
(no zip64, password, links or paths outside the folder; CRC for each file; PNG icon), and the
`app.puppy` command was executed from the extracted folder under ARM emulation. The installer's
version anchor is goodluckOS `main` commit `078c829924f59c08a37246c48005c432fcc035b1` (PR #103
merge; the file is identical to the reviewed PR head `a7c9b18`).
`tests/app_installer_real_test.py` compiles the real C++ reader from that commit and checks
`glosfiles.zip` (and rejects a corrupted zip).

## Alternative method: classic installer (goodluckOS without App Installer)

Use the classic installer on goodluckOS builds older than the App Installer (without PR #103) or
if you prefer installing through a script into `apps.puppy`; on current `main`, prefer the App
Installer above.
The ready-made package is on [Releases](https://github.com/Walrusbane524/glosfiles/releases/latest):
`glosfiles-r36s.zip`. It contains the ARM binary, the installer, `SHA256SUMS`, English and
Portuguese documentation, and the source code. The installer does not compile anything and does
not change the system rootfs; it only writes under `/home/player/` (the `glosfiles/` folder, the
menu file `apps.puppy` and its `apps.puppy.bak.*` backup).

### Option A: through an SD card reader (no OTG needed)

This works even when the console's USB/OTG port does not connect to a PC. The goodluckOS HOME
partition is FAT32 and lives on the **TF-1 card** (the system card); on the console it appears as
`/home/player`.

1. Power off the console and remove the TF-1 card. The TF-2 slot is for games only and is not
   used for this step.
2. Put the card into a microSD reader on the PC and open the partition labelled **HOME**. On
   Windows it appears as a normal drive letter (for example `E:`); it is not the boot partition.
3. Download `glosfiles-r36s.zip` from the Releases page and extract it on the PC.
4. Install using one of the two methods:

   **Linux or macOS (script):**

   ```sh
   # Linux: the HOME partition folder is usually /media/$USER/HOME
   # macOS: /Volumes/HOME
   sh glosfiles-r36s/instalar-no-console.sh --sd /media/$USER/HOME
   ```

   `--sd` copies the binary to `HOME/glosfiles/glosfiles` and updates `HOME/apps.puppy`, writing
   the console path `COMMAND=/home/player/glosfiles/glosfiles`. It checks the SHA-256, backs up
   the menu and refuses a folder that does not look like the HOME partition.

   **Windows (manual copy):**

   - Copy the `glosfiles-r36s\glosfiles` folder to the root of the HOME drive, so you get
     `HOME\glosfiles\glosfiles` (the `glosfiles` file inside the `glosfiles` folder).
   - If `HOME\apps.puppy` exists, back it up and append the contents of
     `glosfiles-r36s\apps.puppy.entry` to the end. Save it keeping the name `apps.puppy` (no
     `.txt`) and **without a BOM** (in Notepad, choose UTF-8 without BOM; "UTF-8 with BOM"
     makes Puppy ignore the first entry). Notepad may convert line endings to CRLF; Puppy accepts
     them, and the classic installer removes the BOM when migrating the block.
   - If `apps.puppy` does not exist, copy `glosfiles-r36s\apps.puppy.entry` to the root of the
     HOME drive and rename the copy to `apps.puppy`. This way the file has no BOM.
   - Do not replace existing entries in the menu; only append the new block.
5. Safely eject the card, put it back in the console and power it on. Open the Puppy menu again
   and go to **Apps > glosfiles** (right below System on current goodluckOS `main`; at the end of
   the list on older builds).

### Option B: through MTP or SSH (when OTG works)

1. Download `glosfiles-r36s.zip` from the Releases page.
2. Copy the zip to `/home/player/` through MTP (under `GA36MB -> HOME`) or `scp`.
3. On the console (SSH, USB TTY or terminal), run:

   ```sh
   cd /home/player
   unzip -oq glosfiles-r36s.zip -d glosfiles-install
   sh glosfiles-install/glosfiles-r36s/instalar-no-console.sh
   ```

### Option C: downloading directly on the console

With the R36S connected to the internet (Wi-Fi or USB Network), run as root over SSH:

```sh
cd /home/player
wget -O glosfiles-r36s.zip https://github.com/Walrusbane524/glosfiles/releases/latest/download/glosfiles-r36s.zip
unzip -oq glosfiles-r36s.zip -d glosfiles-install
sh glosfiles-install/glosfiles-r36s/instalar-no-console.sh
```

After any of the options, open the Puppy menu again (or restart the console) and go to
**Apps > glosfiles**. The installer checks the binary's SHA-256 before
copying.

> The repository is public, so unauthenticated `wget` (Option C) works when GitHub is reachable.

The `TERMINAL=1` field makes Puppy hand `/dev/tty1` to the app through `appctl`, like other
terminal apps on goodluckOS.

### Enabling SSH on the R36S

The R36S USB port defaults to MTP. To use SSH and `scp`, enable **System Settings > USB > Network**
on the console (or run `doas usb-mode.sh network` on the serial console). The PC gets
`192.168.36.2` and the console is at `192.168.36.1`:

```sh
scp glosfiles-r36s.zip root@192.168.36.1:/home/player/
ssh root@192.168.36.1
```

The default goodluckOS credentials are `root` / `root`; change the password if you have not done
so yet. While USB networking is active, MTP is off. `usb-mode.sh mtp` switches back to MTP.

### Updating and uninstalling (classic installer)

- **Update:** download the new zip and run the installer again (on the console, or on a PC with
  `--sd` pointing to the mounted HOME partition). The binary is replaced atomically and the app
  block in `apps.puppy` is updated without duplicating the entry.
- **Uninstall:** run `sh instalar-no-console.sh --uninstall` inside the extracted folder (or
  `--uninstall --sd /media/$USER/HOME` through the card reader). This removes the binary, the
  icon, the saved language and only the glosfiles block; all other apps are kept.

The classic installer also copies `icon.png` (a white folder in a thin outline on a transparent
background, 192x128) and sets `ICON=/home/player/glosfiles/icon.png` in `apps.puppy`. The launcher
draws icons up to 192x128 at their original size; the old square goodluckOS logo icon was larger
and had its top and bottom cropped.

## Controls

| Action | Gamepad | Keyboard (PC testing) |
| :--- | :--- | :--- |
| Move selection | D-pad / left stick | Arrow keys |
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

Copy to the other panel, move to the other panel, rename, new folder, delete, show hidden files,
places, **language / idioma**, help and exit.

### Language (Portuguese and English)

- A single binary contains both interfaces (a few KB of extra text, instead of a second static
  executable of ~680 KB and another launcher entry).
- In the **Start** menu, **Idioma / Language** switches between Portuguese and English on the fly;
  the choice is saved in `data/language` inside the app folder (with the App Installer,
  `/home/player/apps/glosfiles/data/language`; with the classic install,
  `/home/player/glosfiles/data/language`; the installer and the App Installer preserve that file
  when updating).
- You can also force it on the command line: `--lang pt`, `--lang en` or `GLOSFILES_LANG=en`.
  Precedence is `--lang` > `GLOSFILES_LANG` > saved `data/language` > `LC_ALL`/`LC_MESSAGES`/`LANG`
  (prefix `en` or `pt`) > Portuguese. `--help` also respects `--lang`.
- Filesystem error messages, the virtual keyboard, confirmations, help and metadata are
  translated along with the rest of the screen.

### Launcher group order

The classic installer writes `CATEGORY=Apps` to `HOME/apps.puppy`. On the current goodluckOS
`main` (which includes the App Installer from PR #103), the launcher places the **Apps** row right
below **System**, so the classic installation also appears there, next to apps installed through
the App Installer; goodluckOS decides that order and glosfiles only writes its menu block in HOME.
On older goodluckOS builds without the Apps row rotation, the same entry appears as an **Apps**
group at the end of the list. The old optional `goodluckos-applications-row.patch` was removed in
1.3.1 because the main launcher now includes the rotation and the patch no longer applies; the
installation through the App Installer (`glosfiles.zip`) is the default method on current `main`.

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
- Copy, move, delete (with confirmation), rename and create folder operations.
- Built-in read-only text viewer opened with **A** on a readable text file; binary files are
  refused with a clear message.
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

The complete corresponding source code is in this repository and in the source tree inside
`glosfiles-r36s.zip` from the same release.

## Publishing a release

1. Update the version in `src/main.cpp`, `packaging/app.puppy`,
   `packaging/rootfs/package/glosfiles/glosfiles.mk`, `packaging/LEIA-ME.txt`,
   `packaging/README.en.txt`, `README.md`, `README.pt-BR.md` and the title of `REVISAO.md`; run
   `make check-version`.
2. Run `make verify-all` and `QEMU=/path/qemu-arm-static ZIG=... make check-app-zip` (which also
   generates `dist/glosfiles.zip` and `dist/glosfiles-r36s.zip`).
3. Create the commit, the tag (`git tag vX.Y.Z`) and push to GitHub.
4. Create the GitHub release and attach `dist/glosfiles.zip`, `glosfiles.zip.sha256`,
   `glosfiles-r36s.zip`, `glosfiles-r36s.zip.sha256` and `dist/glosfiles-armhf`. Make it clear in
   the release that `glosfiles.zip` (App Installer) is the default method and `glosfiles-r36s.zip`
   (classic installer) is the alternative.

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
src/            C++17 code (app, canvas, fsops, policy, keyboard, input, pathutil, i18n, main)
tests/          tests.cpp, pty_test.py, install_test.sh, check_version.py,
                app_zip_test.py and app_installer_real_test.py
scripts/        build-armhf.sh, package.sh and make_icon.py (generates the icon)
packaging/      classic installer, apps.puppy.entry, LEIA-ME (PT), README.en.txt (EN),
                app.puppy + icon.png for the App Installer and optional Buildroot files
.github/        CI workflow and pull request template with the review gate
LICENSE         GNU General Public License version 2 (GPL-2.0-only)
AGENTS.md       short guide (PT): invariants, commands, App Installer anchor and review gate
REVISAO.md      review findings (PT), fixes and residual risks
README.md       this English README; README.pt-BR.md is the Portuguese version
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
  in [REVISAO.md](REVISAO.md); versions 1.3.0, 1.3.1 and 1.4.0 await that check.
- The installer was tested in temporary folders with `sh`, `dash` and BusyBox `sh` (the latter
  automated in `make test-busybox` and CI), not on a real FAT32 console partition. On FAT32,
  `chmod`/`chown` may have no effect; permissions come from how HOME is mounted.
- Folder read errors (`EIO` from `readdir`) are injected in unit tests for listing, size, copy,
  move, delete and rename; a real kernel or SD-card I/O error was not triggered.
- The interface counts UTF-8 characters, not the display column width of CJK/emoji. Latin accented
  names work; wide or combining characters may misalign the screen.
- I/O failures during a regular copy may leave a hidden `.glosfiles-*` temporary file in the
  destination folder. A copy interrupted by power loss may also leave one; it does not replace the
  final file.
- There is no trash bin, multi-selection, persistent clipboard, archive extraction, content
  editor or progress while deleting folders.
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

## Changelog

- **1.4.0 (2026-12-27):** the App Installer (`glosfiles.zip`) becomes the default installation
  method in the PT/EN documentation, package guides and `AGENTS.md`; the classic installer
  (`glosfiles-r36s.zip`) remains as the alternative for goodluckOS builds without the App
  Installer. No app binary behavior change; version updated across the 8 files/10 points.
- **1.3.1 (2026-12-27):** compatibility with goodluckOS `main` after PR #103 (App Installer and
  launcher **Apps** row merged): App Installer anchor moved to main commit `078c829` (same
  `app-installer.cpp` SHA-256); the classic installer and `apps.puppy.entry` now write
  `CATEGORY=Apps`, so the classic install appears in the Apps row right below System on current
  `main` (at the end on older builds); removed the obsolete launcher patch
  `goodluckos-applications-row.patch` and updated docs, package scripts and tests; no app binary
  behavior change.
- **1.3.0 (2026-12-23):** built-in read-only text file viewer: **A** on a text file opens it in
  full screen with UTF-8, UTF-16 (BOM) and ANSI/Windows-1252 support, binary refusal, line
  wrapping, TAB expansion, line/page scrolling, PT/EN labels, a 16 MB limit and a 100,000
  visual-line limit. Includes the
  post-1.2.0 changes: L1/R1 move the text cursor while renaming or creating a folder; the text
  cursor blinks while editing; the launcher and App Installer show the app as `glosfiles` with
  the English description `Browse and manage files with the gamepad`; the classic installer
  migrates the old `Explorador de Arquivos` entry; the project is licensed under GPL-2.0-only
  (`LICENSE` in the packages, SPDX headers and GPLv2 notice on the optional launcher patch); CI
  ARM job pinned to Ubuntu 24.04.
- **1.2.0 (2026-12-22):** feedback from real R36S use. The selected name scrolls like a marquee
  when it does not fit (without losing list lines); the idle line shows the item's type, size and
  date; Portuguese and English interface in the same binary, with a Start menu toggle, `--lang`,
  `GLOSFILES_LANG` and persistence in `data/language`; 192x128 folder icon in goodluckOS style
  (the square logo used to be cropped by the launcher), used in both the classic package and the
  App Installer; optional launcher patch to put Applications below System on the classic install.
  New tests for the marquee, idle line, English errors, language switching/persistence, icon and
  uninstall. Review fixes: safe rollback when cancelling an overwrite move between volumes, TF-2
  identity revalidation during copy/move, private installer temporaries, FIFO-safe
  `data/language`, full UTF-8 validation, translated `errno` errors and BOM/CRLF handling in
  `apps.puppy`. Documentation now has English and Portuguese versions.
- **1.1.0 (2026-12-22):** `glosfiles.zip` package in the goodluckOS App Installer format (PR #103,
  branch `appInstaller`): `app.puppy` with `TERMINAL=1` and `COMMAND=./glosfiles`, goodluckOS
  `glos-logo-sm.png` icon, static binary. `scripts/package.sh` generates both packages (ignoring
  `__pycache__`/`.pyc`); `tests/app_zip_test.py` validates the zip against the installer rules and
  runs the extracted app from the app folder; `tests/app_installer_real_test.py` compiles the real
  C++ reader from the pinned commit (`a7c9b18e14bdb46e25bd65d7373902e645c5ac12`, SHA-256 checked)
  and tests the zip and a corrupted zip. Post-delivery review: `AGENTS.md` and PR template with the
  two-front review gate; CI with `check`, `shellcheck` and `arm-package` (QEMU + real reader);
  `-Werror` in native and ARM builds; `make check-version`, `test-sanitize`, `test-busybox` and
  `verify-all`; `check-app-zip` detects `qemu-arm-static` in `PATH`; `EIO` injection point in
  `readdir` covered by tests (591 checks); `REVISAO.md` title aligned with the version. Classic
  tests keep passing. Not tested on the physical console nor with a really compiled App
  Installer/launcher.
- **1.0.2 (2026-12-22):** OTG-free installation via SD card reader on the HOME partition (TF-1),
  with `--sd` in the installer and instructions for Windows, Linux and macOS; installer accepts
  `shasum`/`openssl` when `sha256sum` is missing. Installer tests cover card mode and refusing the
  wrong folder.
- **1.0.1 (2026-12-22):** code review; security and reliability fixes in `fsops`, write policy,
  TF-2, rename, virtual keyboard and terminal; atomic installer with SHA-256, idempotent update and
  uninstall; portable tests and CI. See [REVISAO.md](REVISAO.md).
- **1.0.0 (2026-12-22):** initial version.
