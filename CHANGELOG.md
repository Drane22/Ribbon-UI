# Ribbon UI v1.4.5 — New Changes & Features

Summary of all audio, safety, UI, wireless, storage, and scrobbling improvements added across Phases 1–3 for **HiBy R1** (`480×800`) and **HiBy R3 Pro II** (`480×720`). All additions preserve Ribbon UI's 16-bit dithered visual pipeline, glibc 2.22 ABI compatibility, and full 28-language parity without removing any arcade games.

---

## Audio & Playback Improvements

- **In-Player Kaiser-Windowed Sinc Resampler (Bluetooth)**
  - Added a 64-bit integer polyphase FIR resampler (`44.1 ↔ 48 kHz`, Kaiser $\beta = 9$, 32/48 taps per phase) with lazily allocated 20–28 KB Q30 tables freed on stream close.
  - Bypasses `alsa-lib`'s built-in linear `plug` interpolator when Bluetooth sink and track sample-rate families differ, eliminating the −6 dB 20 kHz roll-off and −30 dB aliasing ghosts.
  - Files: `sonix-player/src/system/audio/resample.h`, `sonix-player/src/system/audio/resample.c`, `sonix-player/src/system/audio/audio.c`

- **MSEB Headroom Calibration & Asymptotic Soft Clipper**
  - Added analytic DC/Nyquist peak measurement (`mseb_level_measure()`), stock-calibrated positive net gain scaling (`0.73×`, capped at `+10.3 dB`), and a branch-only asymptotic soft clipper above 95% full scale (`soft_clip_sample()`).
  - Eliminates hard-clipping distortion on high Extended Bass / Air boosts while staying bit-transparent when flat or cutting.
  - File: `sonix-player/src/system/audio/eq.c`

- **Internet Radio USB-C Software Volume & Parser Hardening**
  - Applied `swvolume` to both 16-bit and 32-bit stereo internet radio paths so USB-C output volume controls radio playback.
  - Added `is_hex4()` bounds checks on `\u` JSON escape sequences and FNV-1a URL hashing for long custom `radio.txt` station UUIDs to prevent collisions in Favorites and Recent lists.
  - Files: `sonix-player/src/system/streaming/radio_volume.h`, `sonix-player/src/system/streaming/radio.c`

---

## Now Playing & Library UX

- **Output-Latency-Synced VU & 10-Band Spectrum Meter**
  - Lock-free single-producer/single-consumer ring buffer stamped with actual ALSA output delay so meters move with what you *hear* (compensating for card and Bluetooth buffering) without touching samples (bit-perfect safe) and with zero CPU cost when hidden.
  - Placed along the bottom of the Now Playing hero cover sleeve, synced to Ribbon UI's Adaptive/Fixed `pal_cur.accent` palette, and automatically hidden over lyrics or when the screen is off.
  - Tap the meter to cycle between **Bars** (peak-hold), **Dials** (twin VU needles via `LV_USE_LINE 1`), and **10-Band Spectrum** (31 Hz – 16 kHz).
  - Enable via **Settings → Music → Now Playing → Level meter**.
  - Files: `sonix-player/src/system/audio/levelmeter.h`, `sonix-player/src/system/audio/levelmeter.c`, `sonix-player/src/gui/nowplaying/vumeter.h`, `sonix-player/src/gui/nowplaying/vumeter.c`, `sonix-player/src/gui/nowplaying/player.h`, `sonix-player/src/gui/nowplaying/player.c`, `sonix-player/src/gui/settings/musicsettings.c`, `sonix-player/lv_conf.h`

- **Tap Artist Name on Now Playing**
  - Tapping the artist name on Now Playing (for local library tracks) jumps directly to that artist's albums/tracks via `medialist_open_artist()`, with an expanded 10 px touch target (`lv_obj_set_ext_click_area`).
  - File: `sonix-player/src/gui/nowplaying/player.c`

- **Play Counts in Most Played**
  - Added `library_track_plays()` querying `PLAY_COUNTS` and displays localized play counts (`1 play` / `%s plays`) alongside artist details on **Most Played** rows.
  - Files: `sonix-player/src/system/library/library.h`, `sonix-player/src/system/library/library.c`, `sonix-player/src/gui/library/medialist.c`

---

## Storage, Safety & System

- **On-Device SD Card Health, Repair & Speed Test Page**
  - Added **Settings → System → SD card** showing used/free capacity, filesystem type, and dirty/unsafe-removal state.
  - **Check card (`fatcheck`):** Low-RAM (1 bit per cluster) FAT32/exFAT checker that detects unsafe removal and safely frees orphaned/lost clusters without touching user files.
  - **Speed test (`cardtest`):** 16 MiB write/sync/read-back benchmark that measures real write and read speed and catches a card that hands back different data than it was given. It does not fill the card, so it cannot expose a fake-capacity card (that needs a whole-card test such as H2testw or F3 on a computer).
  - **Format card:** Safe unmount, FAT32 format (`mkdosfs -F 32`), and automatic remount/database reattach.
  - Files: `sonix-player/src/system/device/fatcheck.h`, `sonix-player/src/system/device/fatcheck.c`, `sonix-player/src/system/device/cardtest.h`, `sonix-player/src/system/device/cardtest.c`, `sonix-player/src/gui/settings/cardpage.h`, `sonix-player/src/gui/settings/cardpage.c`, `sonix-player/src/system/device/system.h`, `sonix-player/src/system/device/system.c`, `sonix-player/src/system/device/usb.c`, `sonix-player/src/gui/settings/systempage.c`, `sonix-player/src/gui/shell/gui.c`

- **Firmware Update Battery Safety Guard**
  - Enforces battery ≥ 30% (or charging) via `fwupdate_battery_ok()` before OTA downloads, SD image verification, and recovery flashing, preventing mid-flash bricks.
  - Files: `sonix-player/src/gui/settings/fwupdate.h`, `sonix-player/src/gui/settings/fwupdate.c`

---

## Wireless & Streaming

- **Last.fm QR-Code Scrobbling (alongside ListenBrainz)**
  - Restored Last.fm scrobbling via `auth.getToken` / `auth.getSession` with an on-screen QR code (no password typing on-device), screen keep-awake during authorization, and offline scrobble queue persistence.
  - Works alongside ListenBrainz under **Settings → Music → Last.fm**.
  - Files: `sonix-player/src/system/lastfm/lastfm.h`, `sonix-player/src/system/lastfm/lastfm.c`, `sonix-player/src/gui/settings/lastfmsettings.h`, `sonix-player/src/gui/settings/lastfmsettings.c`, `sonix-player/src/system/streaming/streamkeys.h`, `sonix-player/src/system/streaming/streamkeys.c`, `sonix-player/src/system/library/playcount.c`, `sonix-player/src/system/device/power.c`, `sonix-player/src/main.c`, `sonix-player/src/gui/settings/musicsettings.c`

- **Bring-Your-Own `streaming-keys.ini` on SD Card (Fallback)**
  - Added `streamkeys_load_card()` so builds without a sealed firmware `streaming-keys.bin` automatically fall back to a `streaming-keys.ini` placed at the root of the microSD card (ignored whenever sealed firmware keys are present).
  - Files: `sonix-player/src/system/streaming/streamkeys.h`, `sonix-player/src/system/streaming/streamkeys.c`, `sonix-player/src/main.c`

- **Join Hidden Wi-Fi Networks (Hidden SSID)**
  - Added **Add network** in Wi-Fi settings with `scan_ssid=1` support in `wifi_connect(..., bool hidden)`.
  - Files: `sonix-player/src/system/net/wifi.h`, `sonix-player/src/system/net/wifi.c`, `sonix-player/src/gui/wireless/wifisettings.c`, `sonix-player/src/gui/shell/setupwifi.c`

---

## Fixes in this build

- **Level meter now appears.** `vumeter_create()` was never called, so the meter never showed whatever the setting said. It is now built with the Now Playing page, and it follows the hero sleeve's real size, so it stays inside wide (16:9) and tall covers instead of being clipped below them.
- **Gapless over Bluetooth with the resampler.** When a held PCM is reused for the next track, the Kaiser resampler and its delay line now carry over too. Previously the last ~0.4 ms of each track was dropped and the join could click.
- **Radio favourites kept.** `radio.txt` stations with addresses longer than 30 characters got new hashed UUIDs. Saved Favourites and Recent rows are now migrated once when the radio store opens, so they keep matching.
- **exFAT check is safer.** Entries that own clusters but are neither files nor folders (vendor allocation `0xE1`, TexFAT padding and similar) are now followed, so a repair cannot free their space as "lost".
- **After a firmware update the card is no longer reported as "not unmounted cleanly".** The update handover was never recorded or read back. It is now saved before the recovery reboot and used once at the next mount.
- **Tapping the artist name** is ignored while the sheet or the switcher is being dragged, as it already was for the buttons beside it.
- **OTA:** `OS_version` is now `1.4.5` for both models. Devices on 1.4.4 compare versions and would have reported a rebuilt 1.4.4 as up to date.

---

## Localization & Verification

- **28-Language Parity:** Propagated 48 new translation keys (`cardpage_*`, `lastfm_auth_*`, `musicsettings_vu_meter*`, `wifi_add_network`, `wifi_network_name`) across all 28 `.ini` files in `sonix-packer/assets/{R1,R3PII}/usr/resource/sonix/language/` (`1473` keys verified in parity).
- **Verified Checks & Builds:**
  - `make -C sonix-player host -j4` — passed
  - `make -C sonix-player check` — passed (C unit suites, new `test-fatcheck` FAT32/exFAT image suite checked against `fsck`, and 7 packer tests)
  - `python3 scripts/check_languages.py` — passed (`1473` keys across all 28 `.ini` files)
  - `make -C sonix-player test-nowplaying` — passed
  - `make -C sonix-player test-ribbon` — passed (dual-panel simulator tests on R1 `480×800` & R3 Pro II `480×720`, including a new test that the level meter appears and stays inside a wide cover)
  - `make -C sonix-player target && make -C sonix-player check-abi` — passed (`no symbol beyond glibc 2.22.`)
  - `sonix-packer/r1.upt` (`rootfs 43,204,608 / 47,185,920` bytes, ~3.80 MiB headroom) — `verify-upt.sh --host` passed; packed `sonix_player` matches the build, `OS_version` 1.4.5
  - `sonix-packer/r3proii.upt` (`rootfs 43,188,224 / 47,185,920` bytes, ~3.81 MiB headroom) — `verify-upt.sh --host` passed; packed `sonix_player` matches the build, `OS_version` 1.4.5
