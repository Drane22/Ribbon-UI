# Ribbon UI for Sonix Player

Ribbon UI is a fork of [Sonix Player](https://github.com/Tartarus6/sonix-player). It uses LVGL for its touchscreen interface on the HiBy R1 and R3 Pro II. You can run the same interface in the Linux simulator with a folder of your own music.

| | HiBy R1 · 480 × 800 | HiBy R3 Pro II · 480 × 720 |
| --- | --- | --- |
| Home | <img src="previews/atelier/ribbon/home-dark-r1.png" width="180" alt="R1 Home with the Midnight wallpaper and dark dock"> | <img src="previews/atelier/ribbon/home-light-r3pii.png" width="180" alt="R3 Pro II Home with the Porcelain wallpaper and light dock"> |
| Now Playing | <img src="previews/atelier/ribbon/now-playing-r1.png" width="180" alt="Glass Harbour playing with a sunset sleeve and artwork-derived controls"> | <img src="previews/atelier/ribbon/now-playing-r3pii.png" width="180" alt="Porcelain Sleeve artwork with a fixed purple transport accent"> |

## Using the player

- **Appearance.** In Settings → Appearance, choose **Dark** for Midnight or **Light** for Porcelain. Choose Ice Blue, orange, yellow, green, purple or pink as the system accent. Under **Now Playing accent**, choose **Adaptive** to pick colors from the sleeve or **Fixed** to keep the selected accent across tracks.
- **Now Playing.** Drag the sleeve sideways to peek at the neighboring track. In Adaptive mode its color appears along the entering edge. Release a short drag to return, or swipe farther to change tracks. The transport stays on a dark surface in either Home appearance. Tracks without artwork show the Ribbon record sleeve.
- **Playback, lyrics and queue.** Seek along the waveform or progress slider. Tap **Lyrics** to read along in the player or in full screen. A matching `.lrc` file supplies timed lyrics and a `.txt` file supplies plain text. Open the queue from the bottom of the player to see what comes next.
- **Controls and wake.** Pull down from the status bar for brightness, playback and wireless controls. Enable the Album screensaver in Settings → Screen to see the sleeve and clock on wake. Swipe up to dismiss it. Tap the power button to toggle the display, hold it for five seconds to shut down, or use Settings → System to restart.
- **Arcade.** Games include Ribbon Word, Tower Blast, Block Mosaic, 2048, Breakwater, Orbit, Prism, Flappy Bird and Gearboy. Ribbon Word resumes daily, practice and series games. Tap a letter to remove it from the current guess, or use Backspace to remove the last one.

The gallery above shows the two simulator panel sizes. Additional previews show the [startup animation](previews/atelier/ribbon/startup.gif), [pull-down controls](previews/atelier/ribbon/controls-r1.png) and [Album screensaver](previews/atelier/ribbon/screensaver-r1.png). For library organization, audio formats, streaming, audiobooks and device-specific controls, see the [feature guide](FEATURES.md).

## Using a phone

| What you want to do | How |
| --- | --- |
| Control music stored on the player | Enable **SonixLink** on the player. Open the SonixLink phone app on the same Wi-Fi network or use a paired Bluetooth connection. Browse the library and queue, play or pause, seek, skip tracks, or change favourites. The phone receives the player's system accent. |
| Copy music to the microSD card | Enable **Wi-Fi Transfer** and open the address shown on the player in your phone browser on the same network. Upload files, browse folders, or use a row's actions to rename, move, download or delete an item. Playback stops during transfer. |
| Listen to audio from the phone | Open **Bluetooth receiver** and connect from the phone. AirPlay and DLNA are also available for compatible network sources. |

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

The launcher selects the **panel size**. Model-specific behavior such as button mappings comes from `usr/resource/sonix/components/system-info.json`. For a model-specific resource tree, copy `usr/resource/` from its packer overlay into `sonix-player/usr/resource/`. The launcher points to the bundled translations automatically.

## Run the checks

```sh
make -C sonix-player test-nowplaying test-arcade-contacts
python3 -m unittest discover -s sonix-packer/tests
```

The C tests cover palette contrast, lyrics timing, queue lookahead and arcade collisions. The packer tests exercise recovery-package validation. Radio pairing, DAC output, battery life and device frame timing require hardware.

## Build and install firmware

| Model | Packer overlay | Stock input | Install file |
| --- | --- | --- | --- |
| HiBy R1 | `sonix-packer/assets/R1/` | `r1_original.upt` | `r1.upt` |
| HiBy R3 Pro II | `sonix-packer/assets/R3PII/` | `r3proii_original.upt` | `r3proii.upt` |

1. Install the host dependencies above and the target build and packaging tools. On Debian or Ubuntu these include `wget texinfo bison flex autoconf automake libtool libtool-bin patch p7zip-full squashfs-tools genisoimage perl`.
2. If using Tidal, Qobuz, Podcast Index or Last.fm, copy `sonix-player/streaming-keys.ini.example` to `sonix-player/streaming-keys.ini`, fill in your application keys, then run `python3 tools/seal_streamkeys.py seal` from `sonix-player/` before building. Keep the generated key for subsequent builds.
3. From the repository root, build the MIPS player and copy it and the launcher next to the packer. The first build bootstraps the toolchain and target libraries. The link checks compatibility with the device's glibc 2.22.

   ```sh
   make -C sonix-player -j4 target
   cp sonix-player/sonix_player sonix-player/sonix_launch sonix-packer/
   ```

4. For an R1 running Sonix v1.3.1, keep the published base image in a separate directory and run the command below. The packer checks the base digest and preserves the kernel and radio drivers. [Sonix v1.3.1 base image](https://github.com/Tartarus6/sonix-player/releases/tag/v1.3.1)

   ```sh
   ./sonix-packer/sonix_firmware_packer.sh --r1-base /path/to/v1.3.1/r1.upt
   ```

   For a supported stock base, place the stock input named in the table in `sonix-packer/` and run `./sonix-packer/sonix_firmware_packer.sh`. The R1 stock path supports the Broadcom overlay and stops on firmware with the Broadcom/AIC selector.

5. **Match the output to your exact model.** Recovery accepts a mismatched image. Charge above 30%, copy the matching install file to the root of the microSD card and start the SD update from the device. On Ribbon UI or Sonix, use Settings → System → Update firmware → From SD card. Leave the player powered until it reports success and reboots. To restore stock firmware, use HiBy's original image for that model.

## Source and credits

The player code is under [sonix-player/src](sonix-player/src/). The [Wi-Fi Transfer template](sonix-player/web/index.html) is embedded by `python3 sonix-player/tools/web_to_c.py`. The [firmware packer](sonix-packer/sonix_firmware_packer.sh) installs the model overlays. Driver notes are in [PATCHES.md](PATCHES.md).

Ribbon UI builds on the original work of Jepl4r/M4ttia and the Sonix community. Thanks to [Tartarus6](https://github.com/Tartarus6), [noisetta](https://github.com/noisetta), [endgame47](https://github.com/endgame47) and [hkhrithik007](https://github.com/hkhrithik007). See the [project license](LICENSE).
