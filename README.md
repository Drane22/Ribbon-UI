# Ribbon UI for Sonix Player

Ribbon UI is a fork of [Sonix Player](https://github.com/Tartarus6/sonix-player). It uses LVGL for its touchscreen interface on the HiBy R1 and R3 Pro II. You can run the same interface in the Linux simulator with a folder of your own music.

<p align="center">
  <img src="previews/atelier/ribbon/startup.gif" width="240" alt="Start-up: a satin ribbon writes HiBy over a faint guide, then dissolves into Home">
</p>

| | HiBy R1 · 480 × 800 | HiBy R3 Pro II · 480 × 720 |
| --- | --- | --- |
| Home | <img src="previews/atelier/ribbon/home-dark-r1.png" width="180" alt="R1 Home with the Midnight wallpaper and dark dock"> | <img src="previews/atelier/ribbon/home-light-r3pii.png" width="180" alt="R3 Pro II Home with the Porcelain wallpaper and light dock"> |
| Now Playing | <img src="previews/atelier/ribbon/now-playing-r1.png" width="180" alt="Glass Harbour playing with a sunset sleeve and artwork-derived controls"> | <img src="previews/atelier/ribbon/now-playing-r3pii.png" width="180" alt="Porcelain Sleeve artwork with a fixed purple transport accent"> |

## What's new in v1.4.0

| | |
| --- | --- |
| <img src="previews/atelier/ribbon/ribbon-drop-r1.png" width="180" alt="Ribbon Drop: glossy jellies with faces in a ribbon-tied glass jar"> | **Ribbon Drop.** Slide the jelly along the ribbon rail and release it into the jar. Two jellies of the same flavour squish into the next one, from cherry up to the pearl. Jellies bounce, wobble when they land and push their neighbours aside when they merge. Quick merges chain into a multiplier and fill the Nudge meter under the jar. Tap the meter when it is full to shake a stuck stack loose. Play Classic or the Daily drop. |
| <img src="previews/atelier/ribbon/relic-grid-r3pii.png" width="180" alt="Relic Grid: a 4 × 4 board of monster, shield, potion and treasure cards on the R3 Pro II"> | **Relic Grid.** A turn-based dungeon on a 4 × 4 board of cards. Tap an adjacent card or swipe to step onto monsters, weapons, shields, potions, gold, traps and shrines. A floor boss appears every 12 turns, and beating it lets you choose one of six stacking relics. Play Endless Descent or the Daily dungeon. |
| <img src="previews/atelier/ribbon/games-hub-r1.png" width="180" alt="Games hub with Ribbon Drop and Relic Grid cards and medal pips"> | **Arcade.** A game you left mid-run opens on **Resume** and **New Game**, and its mode switch stays available. Tower Blast and Breakwater also save runs now. Flappy Bird shows its best score and medals in the Games hub. Flappy Bird and Gearboy pause when the screen turns off. Game sound effects keep the output open between taps, so the DAC no longer clicks on each effect. |
| <img src="previews/atelier/ribbon/smart-mixes-r1.png" width="180" alt="Music → Playlists with the Smart Mixes section"> | **Smart Mixes.** Music → Playlists starts with four mixes built from your library: **Recently Added**, **Rediscover** for unplayed and seldom-played tracks, **Hi-Res & Lossless**, and **Instant Mix**, a varied shuffle weighted toward your favourites. Each one queues up to 30 tracks. Music → **Listening stats** shows your listening by month and year. |
| <img src="previews/atelier/ribbon/control-centre-r3pii.png" width="180" alt="Control centre with the Bit-perfect tile switched on"> | **Sound.** The Control centre has a **Bit-perfect** tile. Add it from the Control centre settings. Turn on **Remember sound per output** in Settings → Music to keep Bit-perfect, EQ, PEQ, MSEB and Crossfeed separately for 3.5 mm, 4.4 mm, USB-C and Bluetooth. |
| <img src="previews/atelier/ribbon/desk-clock-r1.png" width="180" alt="Desk clock while charging: time, charge level, artwork and transport"> | **Sleep and charging.** With **Gentle fade-out**, the sleep timer lowers the music over its last eight seconds without changing your volume. **Finish current track** lets the playing track end before the music stops. Turn on **Desk clock while charging** in Settings → Screen to wake to the time, charge level, artwork and playback controls while the player is on power. |

**Start-up.** While the player starts, a satin ribbon writes "HiBy" over a faint guide. The model name sits underneath. The writing follows the player's real start-up progress, so the boot logo no longer sits still for several seconds. The ribbon uses your theme and accent colour. Turn it off in Settings → Appearance → **Startup animation**.

## Using the player

- **Appearance.** In Settings → Appearance, choose **Dark** for Midnight or **Light** for Porcelain. Choose Ice Blue, orange, yellow, green, purple or pink as the system accent. The boot logo follows both choices. Under **Now Playing accent**, choose **Adaptive** to take colours from the sleeve or **Fixed** to keep the selected accent across tracks.
- **Now Playing.** Drag the sleeve sideways to peek at the neighbouring track. In Adaptive mode its colour appears along the entering edge. Release a short drag to return, or swipe farther to change tracks. The transport stays on a dark surface in either Home appearance. Tracks without artwork show the Ribbon record sleeve.
- **Playback, lyrics and queue.** Seek along the waveform or progress slider. Tap **Lyrics** to read along in the player or in full screen. A matching `.lrc` file supplies timed lyrics and a `.txt` file supplies plain text. Open the queue from the bottom of the player to see what comes next.
- **Controls and wake.** Pull down from the status bar for brightness, playback and wireless controls. Enable the Album screensaver in Settings → Screen to see the sleeve and clock on wake. Swipe up to dismiss it. Tap the power button to toggle the display, hold it for five seconds to shut down, or use Settings → System to restart.
- **Arcade.** Games include Ribbon Drop, Relic Grid, Ribbon Word, Tower Blast, Block Mosaic, 2048, Breakwater, Orbit, Prism, Flappy Bird and Gearboy. Ribbon Word resumes daily, practice and series games. Tap a letter to remove it from the current guess, or use Backspace to remove the last one.

More previews show the [pull-down controls](previews/atelier/ribbon/controls-r1.png) and the [Album screensaver](previews/atelier/ribbon/screensaver-r1.png). For library organisation, audio formats, streaming, audiobooks and device-specific controls, see the [feature guide](FEATURES.md).

## Using a phone

| What you want to do | How |
| --- | --- |
| Control music stored on the player | Enable **SonixLink** on the player. Open the SonixLink phone app on the same Wi-Fi network or use a paired Bluetooth connection. Browse the library and queue, play or pause, seek, skip tracks, or change favourites. The phone receives the player's system accent. |
| Copy music to the microSD card | Enable **Wi-Fi Transfer** and open the address shown on the player in your phone browser on the same network. Upload files, browse folders, or use a row's actions to rename, move, download or delete an item. Playback stops during transfer. |
| Listen to audio from the phone | Open **Bluetooth receiver** and connect from the phone. AirPlay and DLNA are also available for compatible network sources. |

## Install

Download the file for your model from the [latest release](https://github.com/Drane22/sonix-atelier/releases/latest): `r1.upt` for the HiBy R1, `r3proii.upt` for the R3 Pro II. **Match the file to your exact model**, because recovery accepts a mismatched image. Charge above 30%, copy the file to the root of the microSD card and start the SD update from the device. On Ribbon UI or Sonix, use Settings → System → Update firmware → From SD card. Leave the player powered until it reports success and reboots. To restore stock firmware, use HiBy's original image for that model.

## Run the simulator

On Debian or Ubuntu, install the host build dependencies.

```sh
sudo apt install build-essential git pkg-config libsdl2-dev libfreetype-dev \
    libopusfile-dev libwavpack-dev libasound2-dev python3
```

Run these commands from the repository root. The first build fetches LVGL 9.6.0.

```sh
./run-simulator.sh r1 build
./run-simulator.sh r3
```

The launcher uses `.sim-data/sd/` as the card and `.sim-data/sonix.conf` for settings. Put audio and sidecar artwork in the card folder, then browse to a track or scan it in Settings → Music. To use an existing library, run `SONIX_SD_ROOT=/path/to/music ./run-simulator.sh r1`. The mouse acts as a finger. The keyboard maps `p` to power, `n` to play/pause and `u` / `i` to volume.

The launcher selects the **panel size**. Model-specific behaviour such as button mappings comes from `usr/resource/sonix/components/system-info.json`. For a model-specific resource tree, copy `usr/resource/` from its packer overlay into `sonix-player/usr/resource/`. The launcher points to the bundled translations automatically.

## Run the checks

```sh
make -C sonix-player test-nowplaying test-arcade-contacts test-listening-stats \
    test-smart-mix test-os-features test-bootmark
make -C sonix-player test-ribbon            # simulator screens on both panels, a few minutes
python3 -m unittest discover -s sonix-packer/tests
```

| Target | Covers |
| --- | --- |
| `test-nowplaying` | Palette contrast, lyrics timing, queue lookahead |
| `test-arcade-contacts` | Arcade collisions and saved runs, including Ribbon Drop's physics and redraws and Relic Grid's rules |
| `test-listening-stats` · `test-smart-mix` | Listening stats and recaps, and the four Smart Mixes |
| `test-os-features` | Sound per output, sleep timer countdown, fade and finish-track |
| `test-bootmark` | The start-up mark against the boot logo, and the progress pacing |
| `test-ribbon` | Appearance, accents, carousel and Ribbon Word in the simulator at 480 × 800 and 480 × 720 |

Radio pairing, DAC output, battery life and device frame timing require hardware.

## Build firmware

| Model | Packer overlay | Base input | Install file |
| --- | --- | --- | --- |
| HiBy R1 | `sonix-packer/assets/R1/` | `r1_original.upt` (stock) or Sonix v1.3.1 `r1.upt` | `r1.upt` |
| HiBy R3 Pro II | `sonix-packer/assets/R3PII/` | `r3proii_original.upt` (stock) or Sonix v1.3.1 `r3proii.upt` | `r3proii.upt` |

1. Install the host dependencies above and the target build and packaging tools. On Debian or Ubuntu these include `wget texinfo bison flex autoconf automake libtool libtool-bin patch p7zip-full squashfs-tools genisoimage perl`.
2. If using Tidal, Qobuz, Podcast Index or Last.fm, copy `sonix-player/streaming-keys.ini.example` to `sonix-player/streaming-keys.ini`, fill in your application keys, then run `python3 tools/seal_streamkeys.py seal` from `sonix-player/` before building. Keep the generated key for subsequent builds.
3. From the repository root, build the MIPS player and copy it and the launcher next to the packer. The first build bootstraps the toolchain (`sonix-player/rockboxdev/rockboxdev.sh`) and target libraries. The link checks compatibility with the device's glibc 2.22.

   ```sh
   make -C sonix-player -j4 target
   cp sonix-player/sonix_player sonix-player/sonix_launch sonix-packer/
   ```

4. Build from a stock base by placing the stock input named in the table in `sonix-packer/` and running `./sonix-packer/sonix_firmware_packer.sh`. Or build on top of the published [Sonix v1.3.1 images](https://github.com/Tartarus6/sonix-player/releases/tag/v1.3.1), kept in a separate directory. The packer checks the base digest and preserves the kernel and radio drivers.

   ```sh
   ./sonix-packer/sonix_firmware_packer.sh --r1-base /path/to/v1.3.1/r1.upt
   ./sonix-packer/sonix_firmware_packer.sh --r3proii-base /path/to/v1.3.1/r3proii.upt
   ```

   The R1 stock path supports the Broadcom overlay and stops on firmware with the Broadcom/AIC selector.

5. After changing the start-up mark in `sonix-player/src/gui/shell/bootmark.c`, run `make -C sonix-player boot-logos` to regenerate the boot-logo JPEGs for every model, theme and accent.

## Source and credits

The player code is under [sonix-player/src](sonix-player/src/). The [Wi-Fi Transfer template](sonix-player/web/index.html) is embedded by `python3 sonix-player/tools/web_to_c.py`. The [firmware packer](sonix-packer/sonix_firmware_packer.sh) installs the model overlays. Driver notes are in [PATCHES.md](PATCHES.md).

Ribbon UI builds on the original work of Jepl4r/M4ttia and the Sonix community. Thanks to [Tartarus6](https://github.com/Tartarus6), [noisetta](https://github.com/noisetta), [endgame47](https://github.com/endgame47) and [hkhrithik007](https://github.com/hkhrithik007). See the [project license](LICENSE).
