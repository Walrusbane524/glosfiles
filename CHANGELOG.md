# Changelog

See also the Portuguese version: [CHANGELOG.pt-BR.md](CHANGELOG.pt-BR.md).

## 1.5.0 (2026-12-31)

- **ZIP extraction in the Start menu:** **Extract ZIP** extracts the selected `.zip` into the
  current folder with progress, cancellation, PT/EN labels, CRC checking and cleanup on failure.
  The built-in `zipops` module handles stored and Deflate (fixed and dynamic blocks) without
  external libraries; it refuses absolute paths, `..`, backslashes, duplicate names, symlinks,
  passwords, ZIP64 and other compression methods, and never overwrites existing items.
  **Compress to ZIP was removed from the menu**; ZIP creation is no longer an app feature.
- **Faster file scrolling:** holding D-pad or the analog stick now repeats promptly (the input
  loop wakes every 10 ms while a direction is held), starting after 350 ms at 60 ms per step and
  accelerating to 25 ms after six steps; L1/R1 still page a screen at a time.
- **App icon:** regenerated as a 48x48 RGBA folder with a 4 px `#D2D2D2` outline, matching the
  goodluckOS system icons instead of filling a 192x128 canvas.
- **Release packages:** `glosfiles.zip` is the fresh-install App Installer package, and
  `update.zip` uses the same layout for updating an existing installation while preserving
  `data/` (including the saved language).
- **Documentation reorganization:** the changelog moved out of `README.md` and `README.pt-BR.md`
  into `CHANGELOG.md` and `CHANGELOG.pt-BR.md`; the READMEs now document only the default App
  Installer installation, and the alternative classic installation methods moved to
  `INSTALL-ALTERNATIVE.md` and `INSTALL-ALTERNATIVE.pt-BR.md`.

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
