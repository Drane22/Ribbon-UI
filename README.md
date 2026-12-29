# Ribbon UI for Sonix Player

Ribbon UI is a fork of [Sonix Player](https://github.com/Tartarus6/sonix-player). It uses LVGL for its touchscreen interface on the HiBy R1 and R3 Pro II. You can run the same interface in the Linux simulator with a folder of your own music.

<p align="center">
  <img src="previews/atelier/ribbon/startup-mark.gif" width="300" alt="Start-up: a ribbon of colourful dots fills with the boot progress, the dot-matrix word RIBBON blinks in under it, then Home appears">
</p>

<table>
<tr>
<td align="center" valign="top" width="33%"><img src="previews/atelier/ribbon/home-dark-r1.png" width="260" alt="R1 Home with the Midnight wallpaper and dark dock"><br><sub><b>Home · R1</b></sub></td>
<td align="center" valign="top" width="33%"><img src="previews/atelier/ribbon/now-playing-r1.png" width="260" alt="Glass Harbour playing over a dithered sunset-coloured background"><br><sub><b>Now Playing · R1</b></sub></td>
<td align="center" valign="top" width="33%"><img src="previews/atelier/ribbon/home-light-r3pii.png" width="260" alt="R3 Pro II Home with the Porcelain wallpaper and light dock"><br><sub><b>Home · R3 Pro II</b></sub></td>
</tr>
</table>

## What's new in v1.4.8

- **Power menu.** Hold the power button to choose Power off or Restart, with a new goodbye animation. Holding for five seconds still turns the player off.
- **Damaged songs are skipped.** A broken or cut-off file on the card no longer stops the queue; the player says which one it skipped and goes on.
- **Playlists from folders.** In the file manager, turn a folder into one playlist, or one playlist for each subfolder.
- **Quicker themes.** Switch between dark and light from the control centre, or choose Auto to follow the time of day.
- **Battery and sound.** The player wakes less often with the screen off, and the ReplayGain, fade and Bluetooth volume fixes make playback steadier.
- **Over 30 screen fixes.** Clearer icons and hints in the light theme, long names that fit in every language, a favourites list that updates correctly, and 2048 games that resume.

## What's new in v1.4.7

- **Edge-to-edge player card.** Swipe down to see the track's artwork fill the card behind a centred cover, title and artist. A white play button sits in the middle, with previous and next beside it, the shuffle and repeat button on the left and favourite on the right.
- **Seek from the card.** Drag the knob on the progress bar to jump through the track. The elapsed and total times update as you drag.
- **Volume by the buttons.** The volume slider is now a tall capsule on the right edge, next to the volume keys.
- **Album and playlist pages.** Albums open over a soft blur of their cover, with the cover, title, artist, genre, year and track count at the top. Playlists get the same header.
- **Smoother wake.** On the R1 the backlight now goes off before the screen blanks and comes back after it redraws, to stop the flicker when you lock and unlock.
- **Clearer light theme.** Accents and status colours in Porcelain are darker and easier to read. The firmware is smaller and does less work in the background.

## What's new in v1.4.6

- **Artist from Now Playing.** Tap the artist's name to open their page. Back returns to the player.
- **Swipe back.** Swipe right anywhere below the cover to return to Home.
- **Cleaner player.** The Up Next line under the controls is gone. Swipe the cover to see the next track.
- **Faster lock.** The power key turns the screen off at once, and quick presses no longer queue up.
- **Bigger artwork.** The cover on the lockscreen and the desk clock is 20% larger.
- **Settings in one place.** Settings now opens every option, grouped as Personal, Audio (**Sound** and **Music & library**), Connections, Controls and Device. Last.fm and ListenBrainz share a **Scrobbling** page, and a dot on **System** shows when an update is available.
- **Readable updates.** The update screen shows a short summary of each release.

## What's new in v1.4.5

<table>
<tr>
<td align="center" valign="top" width="33%"><img src="previews/atelier/ribbon/level-meter-bars-r1.png" width="260" alt="Now Playing with level bars along the bottom of the album sleeve"><br><sub><b>Level meter · Bars</b></sub></td>
<td align="center" valign="top" width="33%"><img src="previews/atelier/ribbon/level-meter-dials-r1.png" width="260" alt="Now Playing with twin VU needles over the sleeve"><br><sub><b>Level meter · Dials</b></sub></td>
<td align="center" valign="top" width="33%"><img src="previews/atelier/ribbon/level-meter-spectrum-r3pii.png" width="260" alt="R3 Pro II Now Playing with a 10-band spectrum over the sleeve"><br><sub><b>Spectrum · R3 Pro II</b></sub></td>
</tr>
</table>

- **Level meter.** Turn on **Level meter** in Settings → Music → Now Playing to show levels along the bottom of the sleeve. Tap the meter to switch between **Bars**, **Dials** and a **10-band spectrum**. It follows what you hear, including Bluetooth delay, and it stays inside wide and tall covers. It hides over lyrics and while the screen is off.
- **Library.** Tap the artist's name on Now Playing to open their music. [Most played](previews/atelier/ribbon/most-played-r1.png) shows how many times each track has played.
- **Bluetooth sound.** When the headphones and the track use different sample rates (44.1 and 48 kHz), the player now converts the rate itself, with a higher-quality filter than ALSA's. Gapless albums stay gapless over Bluetooth.
- **SD card.** Settings → System → **SD card** shows used and free space, the filesystem and whether the card was removed safely. **Check card** finds and frees space lost to unsafe removal on FAT32 and exFAT without touching your files. **Speed test** measures write and read speed with a 16 MB file. **Format card** formats the card as FAT32.
- **Last.fm returns.** Last.fm scrobbling (Settings → Music → Last.fm) works alongside ListenBrainz. Sign in by scanning a QR code with your phone. Scrobbles made offline are sent later. Last.fm needs API keys: put a `streaming-keys.ini` with them at the root of the card.
- **Wi-Fi.** **Add network** in Wi-Fi settings joins a hidden network.
- **Safer updates.** An update waits until the battery has at least 30% or the player is charging. Internet radio now follows the volume over USB-C, and stations from `radio.txt` with long, similar addresses no longer share one favourite.

## What's new in v1.4.4

<table>
<tr>
<td align="center" valign="top" width="33%"><img src="previews/atelier/ribbon/lockscreen-album-r1.png" width="260" alt="Lockscreen with the clock over a blurred, darkened copy of the album artwork"><br><sub><b>Album lockscreen · R1</b></sub></td>
<td align="center" valign="top" width="33%"><img src="previews/atelier/ribbon/lockscreen-album-r3pii.png" width="260" alt="R3 Pro II lockscreen over a blurred pink album background"><br><sub><b>Album lockscreen · R3 Pro II</b></sub></td>
<td align="center" valign="top" width="33%"><img src="previews/atelier/ribbon/power-saver-r1.png" width="260" alt="Settings → Power with Power saver, Standby and Charge limit"><br><sub><b>Power saver</b></sub></td>
</tr>
</table>

- **Lockscreen.** The lockscreen and desk clock show a darkened, blurred copy of the playing album's artwork, in the dark and the light theme alike. Home's mini player gains a **Next** button.
- **Battery life.** **Power saver** (Settings → Power) turns the status LED off while the screen is dark, parks unused Wi-Fi and Bluetooth after 20 seconds, and makes no new waveforms. With the screen off the player wakes less often and page timers pause, and DLNA and SonixLink no longer poll while they're switched off.
- **Battery health.** The charge limit now goes down to 60% on the R3 Pro II, and the R1 adds a ~70% step next to ~80%. The lower settings suit a player that lives on the cable. The player now switches itself off at 3% instead of 1%, after a warning at 7%.
- **Games.** Relic Grid and Orbit have been removed.
- **Updates.** From v1.4.3 on, updates come from this repository. A player on an earlier Ribbon UI build checks upstream Sonix instead, so flash this release by hand once; after that, updates arrive over Wi-Fi.

## What's new in v1.4.3

<table>
<tr>
<td align="center" valign="top" width="33%"><img src="previews/atelier/ribbon/now-playing-r1.png" width="260" alt="Now Playing with a smooth album-coloured background and glow behind the sleeve"><br><sub><b>Smooth adaptive background</b></sub></td>
<td align="center" valign="top" width="33%"><img src="previews/atelier/ribbon/lyrics-fullscreen-r1.png" width="260" alt="Full-screen lyrics on the same album-coloured background"><br><sub><b>Full-screen lyrics</b></sub></td>
<td align="center" valign="top" width="33%"><img src="previews/atelier/ribbon/library-tracks-r1.png" width="260" alt="All tracks list with each track's length"><br><sub><b>Track lengths in the library</b></sub></td>
</tr>
<tr>
<td align="center" valign="top" width="33%"><img src="previews/atelier/ribbon/startup-mark.gif" width="260" alt="Dotted start-up animation"><br><sub><b>Dotted start-up</b></sub></td>
<td align="center" valign="top" width="33%"><img src="previews/atelier/ribbon/listenbrainz-r1.png" width="260" alt="ListenBrainz settings page"><br><sub><b>ListenBrainz scrobbling</b></sub></td>
<td align="center" valign="top" width="33%"><img src="previews/atelier/ribbon/desk-clock-r1.png" width="260" alt="Desk clock on a smooth album-coloured background"><br><sub><b>Smoother desk clock and screensaver</b></sub></td>
</tr>
</table>

- **Smoother backgrounds.** The adaptive Now Playing background is drawn and dithered by the player, so the 16-bit screen no longer shows it as lines. A soft glow of the album's colours sits behind the sleeve, and new colours fade in when the track changes. Full-screen lyrics, the screensaver and the desk clock use the same background, and the Control centre cards are now flat. Sleeves are dithered too, so skies and gradient artwork no longer show stripes.
- **Dotted start-up.** A broad ribbon of dots in the Ribbon spectrum fills with the player's real start-up progress. The dot-matrix word RIBBON lights under it and the finished mark blinks twice before Home appears. The ʀɪʙʙᴏɴ ᴜɪ tag and the model name sit underneath. With reduced motion, it doesn't blink.
- **From Sonix v1.3.3.** **ListenBrainz** scrobbling replaces Last.fm (Settings → Music → ListenBrainz, with your user token). Track lengths show in the library lists, WAV and AIFF included. An existing library fills them in on its next scan. This release adds **Norsk** and **Українська**, and titles in Hebrew now display. A firmware update now waits for the card to be ready. Settings → Developer options can boot a `sonix_player` from the card root.
- **Open fonts.** Every bundled typeface is now under the SIL Open Font License: Inter, Noto Sans SC, JP, Arabic, Thai and Hebrew, Pretendard for Hangul, and Literata for e-books.
- **Updates.** The update page now checks this fork's releases. Earlier Ribbon UI builds checked upstream Sonix.

## What's new in v1.4.0

<table>
<tr>
<td align="center" valign="top" width="33%"><img src="previews/atelier/ribbon/ribbon-drop-r1.png" width="260" alt="Ribbon Drop: glossy jellies with faces in a ribbon-tied glass jar"><br><sub><b>Ribbon Drop</b></sub></td>
<td align="center" valign="top" width="33%"><img src="previews/atelier/ribbon/games-hub-r1.png" width="260" alt="Games hub with Ribbon Word and arcade cards"><br><sub><b>Games hub</b></sub></td>
<td align="center" valign="top" width="33%"><img src="previews/atelier/ribbon/arcade-r1.png" width="260" alt="Arcade game running on the R1"><br><sub><b>Arcade</b></sub></td>
</tr>
<tr>
<td align="center" valign="top" width="33%"><img src="previews/atelier/ribbon/smart-mixes-r1.png" width="260" alt="Music → Playlists with the Smart Mixes section"><br><sub><b>Smart Mixes</b></sub></td>
<td align="center" valign="top" width="33%"><img src="previews/atelier/ribbon/control-centre-r3pii.png" width="260" alt="Control centre with playback, brightness and quick tiles on the R3 Pro II"><br><sub><b>Control centre</b></sub></td>
<td align="center" valign="top" width="33%"><img src="previews/atelier/ribbon/screensaver-r1.png" width="260" alt="Album screensaver with the clock and sleeve"><br><sub><b>Album screensaver</b></sub></td>
</tr>
</table>

- **Ribbon Drop.** Slide the jelly along the ribbon rail and release it into the jar. Two jellies of the same flavour squish into the next one, from cherry up to the pearl. Quick merges chain into a multiplier and fill the Nudge meter under the jar. Tap the meter when it is full to shake a stuck stack loose. Play Classic or the Daily drop.
- **Arcade.** A game you left mid-run opens on **Resume** and **New Game**. Tower Blast and Breakwater also save runs now. Flappy Bird and Gearboy pause when the screen turns off, and game sound effects no longer make the DAC click.
- **Smart Mixes.** Music → Playlists starts with **Recently Added**, **Rediscover**, **Hi-Res & Lossless** and **Instant Mix**, each up to 30 tracks from your library. Music → **Listening stats** shows your listening by month and year.
- **Sound.** Add the **Bit-perfect** tile from the Control centre settings. Turn on **Remember sound per output** in Settings → Music to keep Bit-perfect, EQ, PEQ, MSEB and Crossfeed separately for 3.5 mm, 4.4 mm, USB-C and Bluetooth.
- **Sleep and charging.** **Gentle fade-out** lowers the music over the sleep timer's last eight seconds. **Finish current track** lets the playing track end first. **Desk clock while charging** (Settings → Screen) shows the time, charge level, artwork and playback controls while the player is on power.

## Using the player

- **Appearance.** In Settings → Appearance, choose **Dark** for Midnight or **Light** for Porcelain. Choose Ice Blue, orange, yellow, green, purple or pink as the system accent. The boot logo follows the theme. Under **Now Playing accent**, choose **Adaptive** to take colours from the sleeve or **Fixed** to keep the selected accent across tracks.
- **Now Playing.** Drag the sleeve sideways to peek at the neighbouring track. In Adaptive mode its colours fade in behind it. Release a short drag to return, or swipe farther to change tracks. The transport stays on a dark surface in either Home appearance. Tracks without artwork show the Ribbon record sleeve.
- **Playback, lyrics and queue.** Seek along the waveform or progress slider. Tap **Lyrics** to read along in the player or in full screen. A matching `.lrc` file supplies timed lyrics and a `.txt` file supplies plain text. Open the queue from the bottom of the player to see what comes next.
- **Controls and wake.** Pull down from the status bar for brightness, playback and wireless controls. Enable the Album screensaver in Settings → Screen to see the sleeve and clock on wake. Swipe up to dismiss it. Tap the power button to toggle the display. Hold it for a moment for the power menu, with **Power off** and **Restart**; keep holding for five seconds to shut down without the menu.
- **Arcade.** Games include Ribbon Drop, Ribbon Word, Tower Blast, Block Mosaic, 2048, Breakwater, Prism, Flappy Bird and Gearboy. Ribbon Word resumes daily, practice and series games. Tap a letter to remove it from the current guess, or use Backspace to remove the last one.

More previews show the [pull-down controls](previews/atelier/ribbon/controls-r1.png), [lyrics in the player](previews/atelier/ribbon/lyrics-r1.png) and the [R3 Pro II Now Playing](previews/atelier/ribbon/now-playing-r3pii.png). For library organisation, audio formats, streaming, audiobooks and device-specific controls, see the [feature guide](FEATURES.md).

## Using a phone

| What you want to do | How |
| --- | --- |
| Control music stored on the player | Enable **SonixLink** on the player. Open the SonixLink phone app on the same Wi-Fi network or use a paired Bluetooth connection. Browse the library and queue, play or pause, seek, skip tracks, or change favourites. The phone receives the player's system accent. |
| Copy music to the microSD card | Enable **Wi-Fi Transfer** and open the address shown on the player in your phone browser on the same network. Upload files, browse folders, or use a row's actions to rename, move, download or delete an item. Playback stops during transfer. |
| Listen to audio from the phone | Open **Bluetooth receiver** and connect from the phone. AirPlay and DLNA are also available for compatible network sources. |

## Install

Download the file for your model from the [latest release](https://github.com/Drane22/Ribbon-UI/releases/latest): `r1.upt` for the HiBy R1, `r3proii.upt` for the R3 Pro II. **Match the file to your exact model**, because recovery accepts a mismatched image. Charge above 30%, copy the file to the root of the microSD card and start the SD update from the device. On Ribbon UI or Sonix, use Settings → System → Update firmware → From SD card. Leave the player powered until it reports success and reboots. To restore stock firmware, use HiBy's original image for that model.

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

The launcher uses `.sim-data/sd/` as the card and `.sim-data/sonix.conf` for settings. Put audio and sidecar artwork in the card folder, then browse to a track or scan it in Settings → Music & library. To use an existing library, run `SONIX_SD_ROOT=/path/to/music ./run-simulator.sh r1`. The mouse acts as a finger. The keyboard maps `p` to power, `n` to play/pause and `u` / `i` to volume.

The launcher selects the **panel size**. Model-specific behaviour such as button mappings comes from `usr/resource/sonix/components/system-info.json`. For a model-specific resource tree, copy `usr/resource/` from its packer overlay into `sonix-player/usr/resource/`. The launcher points to the bundled translations automatically.

## Run the checks

```sh
make -C sonix-player check
make -C sonix-player test-ribbon            # simulator screens on both panels, a few minutes
```

| Target | Covers |
| --- | --- |
| `check` | Fast C unit suites, language key/placeholder parity across all 28 `.ini` files, firmware packer tests, and the SD card checker on real FAT32 and exFAT images (needs `dosfstools` and `exfatprogs`, skipped without them) |
| `test-nowplaying` | Palette contrast, lyrics timing, queue lookahead |
| `test-arcade-contacts` | Arcade collisions and saved runs, including Ribbon Drop's physics and redraws |
| `test-listening-stats` · `test-smart-mix` | Listening stats and recaps, and the four Smart Mixes |
| `test-os-features` | Sound per output, sleep timer countdown, fade and finish-track |
| `test-bootmark` | The start-up mark against the boot logo, and the progress pacing |
| `test-ribbon` | Appearance, accents, carousel, the level meter and Ribbon Word in the simulator at 480 × 800 and 480 × 720 |

Radio pairing, DAC output, battery life and device frame timing require hardware.

## Build firmware

| Model | Packer overlay | Base input | Install file |
| --- | --- | --- | --- |
| HiBy R1 | `sonix-packer/assets/R1/` | `r1_original.upt` (stock) or Sonix v1.3.1 `r1.upt` | `r1.upt` |
| HiBy R3 Pro II | `sonix-packer/assets/R3PII/` | `r3proii_original.upt` (stock) or Sonix v1.3.1 `r3proii.upt` | `r3proii.upt` |

1. Install the host dependencies above and the target build and packaging tools. On Debian or Ubuntu these include `wget texinfo bison flex autoconf automake libtool libtool-bin patch p7zip-full squashfs-tools genisoimage perl`.
2. If using Tidal, Qobuz or Podcast Index, copy `sonix-player/streaming-keys.ini.example` to `sonix-player/streaming-keys.ini`, fill in your application keys, then run `python3 tools/seal_streamkeys.py seal` from `sonix-player/` before building. Keep the generated key for subsequent builds.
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
