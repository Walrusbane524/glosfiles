# Alternative installation methods

The default installation on current goodluckOS is through the App Installer (`glosfiles.zip`); see [README.md](README.md). This document covers the classic installer for goodluckOS builds without the App Installer and the other alternative installation options. Portuguese version: [INSTALL-ALTERNATIVE.pt-BR.md](INSTALL-ALTERNATIVE.pt-BR.md).

## Classic installer (goodluckOS without App Installer)

Use the classic installer on goodluckOS builds older than the App Installer (without PR #103) or
if you prefer installing through a script into `apps.puppy`; on current `main`, prefer the App
Installer above.
The ready-made package is on [Releases](https://github.com/Walrusbane524/glosfiles/releases/latest):
`glosfiles-r36s.zip`. It contains the ARM binary, the installer, `SHA256SUMS`, English and
Portuguese documentation, and the source code. The installer does not compile anything and does
not change the system rootfs; it only writes under `/home/player/` (the `glosfiles/` folder, the
menu file `apps.puppy` and its `apps.puppy.bak.*` backup).

If you later switch to the App Installer, uninstall the classic installation first with
`sh instalar-no-console.sh --uninstall` so you do not end up with two launcher entries.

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

The classic installer also copies `icon.png` (a light folder in a thin outline on a transparent
background, 48x48, matching the goodluckOS system icons) and sets
`ICON=/home/player/glosfiles/icon.png` in `apps.puppy`. The launcher draws icons up to 192x128
at their original size; the old square goodluckOS logo icon was larger and had its top and
bottom cropped.

## Launcher group order (classic installer)

The classic installer writes `CATEGORY=Apps` to `HOME/apps.puppy`. On the current goodluckOS
`main` (which includes the App Installer from PR #103), the launcher places the **Apps** row right
below **System**, so the classic installation also appears there, next to apps installed through
the App Installer; goodluckOS decides that order and glosfiles only writes its menu block in HOME.
On older goodluckOS builds without the Apps row rotation, the same entry appears as an **Apps**
group at the end of the list. The old optional `goodluckos-applications-row.patch` was removed in
1.3.1 because the main launcher now includes the rotation and the patch no longer applies; the
installation through the App Installer (`glosfiles.zip`) is the default method on current `main`.
