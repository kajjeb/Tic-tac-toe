# NeuroEvo on the Steam Deck (desktop mode)

How to set up the Claude desktop app, VS Code and PlatformIO on a Steam Deck, then test that it all works before you continue with the project.

## The idea in one paragraph

SteamOS has a read-only system, and anything you install with `pacman` is wiped by the next SteamOS update. So we leave SteamOS alone and put the tools in a **Distrobox** container running Ubuntu 24.04. Distrobox comes with SteamOS 3.5 and later, survives updates, shares your home folder, screen and USB devices with SteamOS, and lets the apps show up in the normal start menu. Ubuntu is needed anyway, because the official Claude desktop app for Linux (beta) only ships for Ubuntu/Debian. We also skip the Flatpak VS Code from the Discover store: its sandbox hides the compilers and the serial ports from PlatformIO.

Only **one** step touches SteamOS itself: a USB rule so the ESP32 boards can be opened without root.

Type each block in **Konsole** (start menu, System, Konsole). Lines starting with `#` are comments.

---

## Part 1: SteamOS (the host)

### 1.1 Give the `deck` user a password (once)

```bash
passwd
```

You will need this password for `sudo`. If you already set one, skip this.

### 1.2 USB rule for the ESP32 boards

This is PlatformIO's official udev rule file. It lets any user open ESP32 serial ports (the Cardputer and the S3 boards show up as Espressif `303a:1001`).

```bash
sudo curl -fsSL https://raw.githubusercontent.com/platformio/platformio-core/develop/platformio/assets/system/99-platformio-udev.rules -o /etc/udev/rules.d/99-platformio-udev.rules
sudo udevadm control --reload-rules
sudo udevadm trigger
```

Unplug and replug any board afterwards. If a future SteamOS update ever removes the file, run these three lines again.

---

## Part 2: the Ubuntu box

### 2.1 Create and enter it

```bash
distrobox create --name dev --image ubuntu:24.04
distrobox enter dev
```

The first `enter` takes a few minutes. Your prompt may still say `deck@<your deck's name>` (the box keeps the Deck's hostname). To check you are inside, run `echo $CONTAINER_ID` (prints `dev`) or `grep PRETTY /etc/os-release` (prints Ubuntu). **Every command from here on runs inside the box**, so open Konsole and type `distrobox enter dev` first whenever you come back, or use the shortcut below.

### 2.1b Shortcut: a Konsole that opens straight in the box

Run this once (in or out of the box, both see the same home folder). It adds "Konsole (dev box)" to the start menu and an icon on the desktop. The terminal starts in the NeuroEvo folder (or your home folder until you have cloned it).

```bash
mkdir -p ~/.local/share/applications
cat > ~/.local/share/applications/dev-konsole.desktop <<'EOF'
[Desktop Entry]
Type=Application
Name=Konsole (dev box)
Comment=Terminal inside the dev Distrobox
Exec=konsole --workdir /home/deck/dev/Tic-tac-toe/NeuroEvo -e distrobox enter dev
Icon=utilities-terminal
Terminal=false
Categories=Development;System;
EOF
chmod +x ~/.local/share/applications/dev-konsole.desktop
cp ~/.local/share/applications/dev-konsole.desktop ~/Desktop/
```

The first time you double-click the desktop icon, KDE may ask whether to trust it: choose **Execute** (or right-click, Properties, Permissions, tick "Is executable"). To pin it, right-click the start menu entry and choose **Pin to Task Manager**.

### 2.2 Base tools

```bash
sudo apt update
sudo apt install -y git build-essential python3 python3-venv curl wget gpg gh
```

`build-essential` gives `g++` for the native tests, `python3-venv` is needed by PlatformIO, `gh` is the GitHub command line tool.

Then give the box its own font cache. Ubuntu and SteamOS both write the font list to `~/.cache/fontconfig` in the shared home, in formats the other cannot read, and apps then show squares instead of letters:

```bash
sudo sed -i 's|prefix="xdg">fontconfig|>~/.cache/fontconfig-dev|' /etc/fonts/fonts.conf
grep cachedir /etc/fonts/fonts.conf    # must show ~/.cache/fontconfig-dev
fc-cache -r
```

### 2.3 VS Code

```bash
curl -fL "https://code.visualstudio.com/sha/download?build=stable&os=linux-deb-x64" -o /tmp/code.deb
sudo apt install -y /tmp/code.deb
distrobox-export --app code
```

If the installer asks whether to add the Microsoft repository, say **Yes** (that is how VS Code gets updates). `distrobox-export` puts "Visual Studio Code (on dev)" in the SteamOS start menu.

### 2.4 Claude desktop app (official Linux beta)

```bash
sudo curl -fsSLo /usr/share/keyrings/claude-desktop-archive-keyring.asc https://downloads.claude.ai/claude-desktop/key.asc
echo "deb [signed-by=/usr/share/keyrings/claude-desktop-archive-keyring.asc] https://downloads.claude.ai/claude-desktop/apt/stable stable main" | sudo tee /etc/apt/sources.list.d/claude-desktop.list
sudo apt update
sudo apt install -y claude-desktop
distrobox-export --app claude-desktop
```

If the export says it cannot find the app, run `ls /usr/share/applications | grep -i claude` and use the name it shows (without `.desktop`). Start it from the start menu and sign in. It is a beta: Computer Use and dictation are not on Linux yet, and the tray's Quick Entry may not work.

### 2.5 Git and GitHub sign-in

```bash
git config --global user.name "Karl"
git config --global user.email "you@example.com"   # the email you use on GitHub
gh auth login       # GitHub.com, HTTPS, Yes, Login with a web browser
gh auth setup-git
```

`gh auth login` shows an 8-character code. Open https://github.com/login/device in any browser, type the code, approve.

### 2.6 Get the project

```bash
mkdir -p ~/dev && cd ~/dev
git clone https://github.com/kajjeb/Tic-tac-toe.git
code ~/dev/Tic-tac-toe/NeuroEvo
```

Open the **NeuroEvo** subfolder, not the repository root, just like on the PC.

### 2.7 PlatformIO

1. In VS Code, open Extensions (Ctrl+Shift+X), search **PlatformIO IDE**, install. It downloads PlatformIO Core into `~/.platformio` (a few minutes). Restart VS Code when it asks.
2. Make `pio` work in Konsole too:

```bash
echo 'export PATH="$PATH:$HOME/.platformio/penv/bin"' >> ~/.bashrc
source ~/.bashrc
pio --version
```

---

## Part 3: test checklist

`-e` (short for `--environment`) picks one `[env:...]` section of `platformio.ini`: `native` = tests on the Deck itself, `cardputer_ttt` = the Cardputer trainer, `gateway` = the N16R8 gateway. Without `-e`, pio uses `default_envs` (= `native`); the environment picker in VS Code's status bar does the same thing.

Do these in order. Run commands in the VS Code terminal (Ctrl+`), which is already inside the box and in the NeuroEvo folder.

Results on Karl's Deck, 2026-12-05: T1 to T6 passed (flash and serial monitor work from the box).

- [ ] **T1 Native tests.** `pio test -e native`. Expect 5 suites (engine, gateway, link, reference_match, tictactoe) and **45/45 passed**, the same as on the PC.
- [ ] **T2 Cardputer build.** `pio run -e cardputer_ttt`. The first build downloads the ESP32 toolchain (about 1 GB, can take 10+ minutes). Expect `SUCCESS` with RAM about 110 KB and flash about 535 KB.
- [ ] **T3 Gateway build.** `pio run -e gateway`. Expect `SUCCESS`.
- [ ] **T4 See the Cardputer.** Plug it into the hub, then `pio device list`. The Deck's own controller is `/dev/ttyACM0`, so the Cardputer is usually `/dev/ttyACM1` (Espressif `303A:1001`). Numbers can change, so use its fixed name from `ls /dev/serial/by-id/` (the `usb-Espressif...` entry). Call that PORT below. On Karl's Deck the Cardputer is `/dev/serial/by-id/usb-Espressif_USB_JTAG_serial_debug_unit_B8:1F:3F:6F:E1:70-if00` (the hex part is the board's own ID, so another board gets another name). Shortcut: write PORT as `/dev/serial/by-id/usb-Espressif*` and the shell fills in the full name (works while only one Espressif board is plugged in; Tab completion stumbles on the colons).
- [ ] **T5 Flash it.** `pio run -e cardputer_ttt -t upload --upload-port PORT` (always name the port, so the controller is never flashed). Expect `Hard resetting` and the trainer starts on its screen. The champion in NVS is kept.
- [ ] **T6 Serial monitor.** `pio device monitor -p PORT` (exit with Ctrl+C). Expect the usual training lines; generation speed should be the same as on the PC (about 7.4 gen/s phase 1, 2.5 phase 2), since that is measured on the board.
- [ ] **T7 Git round trip.** `git pull` says up to date, and `gh auth status` says logged in.
- [ ] **T8 Claude desktop.** Sign in, open the NeuroEvo project, and when a thread asks for a folder on this computer, allow `~/dev/Tic-tac-toe/NeuroEvo`.

Tell Claude in the thread which ones passed and paste any error.

## If something fails

| Symptom | Fix |
|---|---|
| `Permission denied: '/dev/ttyACM0'` | Part 1.2 was skipped or the board was not replugged. Check with `ls -l /dev/ttyACM0` on SteamOS. |
| No `/dev/ttyACM*` at all | Try another hub port or a data cable. Hold **G0** while plugging in the Cardputer to force download mode, then upload again. |
| `pio: command not found` | Part 2.7 step 2, or you are outside the box (`echo $CONTAINER_ID` prints nothing). |
| VS Code from the menu cannot find `pio` or `g++` | Open the exported "(on dev)" entry, not a Flatpak VS Code. Remove any Flatpak VS Code to avoid mixing settings. |
| Squares instead of letters (SteamOS apps or box apps) | The two systems shared one font cache. Do the font step at the end of 2.2, then in a **SteamOS** Konsole: `rm -rf ~/.cache/fontconfig && fc-cache -r && distrobox enter dev -- fc-cache -r`, and log out of desktop mode and back in. |
| Disk full | The ESP32 toolchains need about 3 GB in `~/.platformio`. `pio system prune` clears old ones. |

| `Please specify upload_port` | The port was missing or wrong. A `*` only works with the full folder: `/dev/serial/by-id/usb-Espressif*`. |
| Warning `Please install 99-platformio-udev.rules` | Harmless: pio checks the box's `/etc`, but the rule that counts is on SteamOS (1.2). To silence it, in the box: `sudo mkdir -p /etc/udev/rules.d && sudo cp /run/host/etc/udev/rules.d/99-platformio-udev.rules /etc/udev/rules.d/`. |
| Not sure which port is the Cardputer | The Deck's controller is always one of the `/dev/ttyACM*` ports. Run `ls /dev/serial/by-id/` and use the `usb-Espressif...` entry. |

## Port names: PC vs Deck

| | Windows PC | Steam Deck |
|---|---|---|
| Cardputer | COM22 | `/dev/serial/by-id/usb-Espressif_USB_JTAG_serial_debug_unit_B8:1F:3F:6F:E1:70-if00` (now `/dev/ttyACM1`) |
| Deck controller | n/a | `/dev/ttyACM0`, never flash it |

The port is not in `platformio.ini`, because the PC needs COM22 there. On the Deck, always pass `--upload-port` and `-p`.

## Working on two computers

The Windows PC and the Deck now both have a copy. Always `git pull` before you start and commit and push when you stop, so the two never edit the same branch blindly.
