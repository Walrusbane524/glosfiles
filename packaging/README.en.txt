glosfiles for goodluckOS (R36S) - version 1.5.0
===================================================

DEFAULT METHOD on current goodluckOS (main with the App Installer, PR #103):
  1. Download glosfiles.zip from the repository Releases page.
  2. Copy the zip into the HOME apps folder (/home/player/apps). Without OTG,
     use a card reader and copy it into the apps folder of the TF-1 HOME
     partition; do not extract the zip.
  3. On the console, open System > App Installer, select glosfiles.zip and
     confirm with A. The app appears in the Apps row, right below System.
  Update: copy the new zip into HOME/apps and install it again (data/language
  is preserved). Uninstall: choose glosfiles on the installed apps tab.

This package is the CLASSIC INSTALLER, an alternative for goodluckOS builds
older than the App Installer (without PR #103) or for anyone who prefers
installing by script into apps.puppy. It is not required on current main, but
still works there and writes CATEGORY=Apps.

Contents of this package:
  glosfiles/glosfiles       ARMv7 hard-float static binary (no extra libs needed)
  glosfiles/icon.png        48x48 folder icon matching goodluckOS system icons (light outline, transparent background)
  SHA256SUMS                hash checked by the installer before copying
  instalar-no-console.sh    installer/updater/uninstaller
  apps.puppy.entry          example menu shortcut for Puppy
  LEIA-ME.txt               quick guide in Portuguese
  README.en.txt             this quick guide in English
  LICENSE                   GNU General Public License version 2 (GPL-2.0-only)
  LEIA-ME-COMPLETO.md       full documentation in Portuguese
  README.md                 full documentation in English
  INSTALL-ALTERNATIVE.pt-BR.md  alternative installation methods (Portuguese)
  INSTALL-ALTERNATIVE.md    alternative installation methods (English)
  CHANGELOG.pt-BR.md        full changelog (Portuguese)
  CHANGELOG.md              full changelog (English)
  REVISAO.md                review notes and known risks (Portuguese)
  fonte/                    source code, tests and optional Buildroot files

No goodluckOS rebuild is needed. The installer only writes under /home/player/
(the glosfiles/ folder, a block in apps.puppy and an apps.puppy.bak.* backup).

Languages: the interface has Portuguese and English in the same binary. In the
Start menu choose "Idioma / Language"; it also accepts --lang pt|en or
GLOSFILES_LANG. Precedence: --lang > GLOSFILES_LANG > saved data/language >
system language. The language chosen in the menu is saved in
glosfiles/data/language.

Classic installation WITHOUT OTG through an SD card reader (TF-1):
  1. Power off the console and remove the TF-1 card (the system card; TF-2 is
     for games only).
  2. On the PC, open the partition labelled HOME (on the console it is
     /home/player).
  3. Download glosfiles-r36s.zip from the Releases page and extract it.
  4. Linux or macOS:
       sh glosfiles-r36s/instalar-no-console.sh --sd /media/$USER/HOME
     (on macOS the path is usually /Volumes/HOME). The script checks SHA-256,
     copies the binary and icon, and updates apps.puppy with the path
     /home/player/glosfiles/glosfiles.
     Windows (manual):
       - Copy the glosfiles-r36s\glosfiles folder to the root of HOME, ending
         up with HOME\glosfiles\glosfiles and HOME\glosfiles\icon.png.
       - If HOME\apps.puppy exists, back it up and append the contents of
         glosfiles-r36s\apps.puppy.entry; save as apps.puppy (no .txt) and
         WITHOUT a BOM (UTF-8 without BOM in Notepad). If it does not exist,
         copy apps.puppy.entry to the root of HOME and rename the copy to
         apps.puppy.
  5. Eject the card, put it back in the console and power it on. Open the Puppy
     menu again; the app appears under Apps > glosfiles (right below System on
     the current goodluckOS main; at the end of the list on older builds).

Classic installation through OTG (MTP/SSH) or downloading on the console:
  1. Copy the zip to /home/player/ (MTP or scp) or download it on the console:
       wget -O glosfiles-r36s.zip https://github.com/Walrusbane524/glosfiles/releases/latest/download/glosfiles-r36s.zip
  2. Unpack it and run the installer:
       cd /home/player
       unzip -oq glosfiles-r36s.zip -d glosfiles-install
       sh glosfiles-install/glosfiles-r36s/instalar-no-console.sh
  3. Open the Puppy menu again (or restart). The app appears under
     Apps as "glosfiles".

Updating (classic): run the installer again with the new package. It replaces
the binary and icon and updates the shortcut without duplicating the entry.
When using the card reader on a PC, pass --sd. The language saved in
glosfiles/data/language is preserved during updates.
Uninstalling (classic): sh instalar-no-console.sh --uninstall
              (or --uninstall --sd /media/$USER/HOME through the card)

Notes:
  - License: GPL-2.0-only. Copyright (C) 2026 Guilherme de Menezes Furtado.
    The full license text is in LICENSE.
  - The repository is public, so unauthenticated wget works when GitHub is
    reachable; if not, use the SD card method (TF-1).
  - The installer can run as player or root (over SSH). As root, it gives the
    installed files back to the player user.
  - On FAT32, chmod/chown may be ignored; permissions come from how it is
    mounted.
  - USB defaults to MTP. For SSH: System Settings > USB > Network, or
    "doas usb-mode.sh network" on the serial console. Console: 192.168.36.1.
  - To go back to MTP: "usb-mode.sh mtp". While USB networking is active, MTP
    is off.
  - Menu group order belongs to the goodluckOS launcher. The classic
    installation writes CATEGORY=Apps in apps.puppy; on the current goodluckOS
    main (with the App Installer) the Apps row sits right below System,
    together with apps installed through the App Installer. On older
    goodluckOS builds the Apps row appears at the end of the list. No launcher
    patch is needed.

File viewer: press A on a text file (UTF-8, UTF-16 with BOM or ANSI/Windows-1252).
Up/Down scroll, L1/R1 page and B closes; long lines wrap, binary files are
refused and the limits are 16 MB and 100,000 visual lines. It is read-only.

ZIP: in the Start menu, "Extract ZIP" extracts the selected .zip into the
current folder (stored/Deflate, never overwriting; no password/ZIP64/symlink).

Scrolling: holding the D-pad accelerates movement through files; L1/R1 page.

Controls:
  D-pad / analog stick ........... moves the selection
  A ............................... opens folder / reads text file / confirms
  B ............................... goes back / closes viewer / cancels
  X ............................... copies the selected item to the other panel
  Y ............................... moves the selected item to the other panel
  L1 / R1 (L / R) ................. page up / down; scrolls viewer; moves text cursor while typing
  Select .......................... places menu (Home, ROMs, Saves, TF-2, Root)
  Start ........................... actions menu (Rename, New folder, Delete, Language...)

Cautions:
  - Delete and overwrite always ask for confirmation; "Cancel" is the default.
  - FAT/exFAT has no trash bin: deleting is permanent.
  - Writing is allowed only under /home/player and the TF-2 card mounted at
    /media/external. The rest of the system can be browsed read-only.
  - If the A and B buttons are swapped on your device, add --swap-ab to the end
    of the shortcut's COMMAND line.
  - Tested on PC and on ARM under emulation; the owner validates each version
    on the physical R36S. See REVISAO.md for the status and known risks.
