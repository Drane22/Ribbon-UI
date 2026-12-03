# Ribbon Edition

Ribbon is the firmware's fixed design identity. The existing Appearance controls continue to govern dark/light mode, accent, tint, text size, reduced motion and startup animation. Existing settings need no migration.

[Complete icon family](icon-family.png) · [Listening recap proposal](listening-stats-plan.md)

## Changes

- Home uses independently composed midnight and porcelain wallpapers. Both are static 240 × 400 RGB565 images, scaled to the panel. The current mini-player still shows the actual transport state and artwork. Dock and shortcut captions choose the larger of two Inter sizes that fits before wrapping. [Dark R1](home-dark-r1.png) · [Light R3 Pro II](home-light-r3pii.png) · [Playing](home-playing-r1.png) · [German, large text](home-large-de-r1.png)
- The library, service pages, utilities and all nine arcade launchers use folded Ribbon artwork. The three service containers reuse the existing Tidal, Qobuz and Podcasts emblems. The generator exports the dock at 56 px, shortcuts at 76 px, library tiles at 112 px and the original game tiles at 56 px. The 49 updated PNG masters live in the existing icon directory. All 198 source SVGs and all 221 compiled SVG-derived image entries match the baseline. QR codes, hardware instructions, gameplay sprites, boot animation and functional service badges retain their original resources. [Library](library-r3pii.png) · [Arcade](arcade-r1.png) · [Master assets](../../../sonix-player/assets/icons)
- Quick settings retains its editable four-column grid, button order, touch actions, transport and hardware checks. Every quick control now carries a localized label. Shared styles apply the selected fill and contrasting text and glyph. The brightness track and matte cards follow the current appearance. [Controls](controls-r1.png) · [Settings](settings-r1.png) · [Appearance](appearance-r1.png)
- Now Playing uses slightly smaller corner radii and a static Ribbon record sleeve for missing artwork. Dragging a sleeve previews its neighbor. Adaptive mode blends the incoming artwork color at the edge as you drag. Fixed mode keeps the chosen accent through a track change. The 320 × 320 RGB565 sleeve is generated from a dedicated master. [R1](now-playing-r1.png) · [R3 Pro II](now-playing-r3pii.png) · [Queue](queue-r1.png) · [Lyrics](lyrics-r1.png) · [Artwork cases](artwork-checks.png)
- Navigation retains the existing edge-back gesture on its registered screens and the visible back control. The player, ebook reader, games and slide-down controls already own gestures. The screensaver continues to use the existing wake hook and optional album or folder source. When artwork is unavailable it uses the Ribbon wallpaper. The device's physical key lock applies while the display is off, and the saver is dismissed by touch when awake. A touch lock would require device-level verification of input suppression and wake delivery. This release uses the screensaver fallback. [Screensaver after wake](screensaver-r1.png) · [Navigation](../../../sonix-player/src/gui/shell/switcher.c) · [Device key handling](../../../sonix-player/src/system/device/system.c)

## Reproduce the assets and checks

The PNGs are the editable raster masters. The existing generator writes color icon descriptors, both wallpaper descriptors, the header and the binary record sleeve. Only native pixel data ships in the executable. The source PNGs, preview boards and recap artwork stay outside the firmware overlay. Regenerate after changing a master, then rebuild the host. The SVG renderer requires CairoSVG or GdkPixbuf with SVG support.

```sh
cd sonix-player
python3 tools/svg_to_lvgl.py
make -j4 host
make test-nowplaying test-arcade-contacts test-ribbon
cd ../sonix-packer
python3 -m unittest discover -s tests
```

The new headless UI regression uses temporary settings and SD directories. On both panel sizes it selects Light in Settings, returns Home, checks the exposed wallpaper, relaunches, checks the restored choice, then switches back to Dark. It also checks that a nondefault system accent persists independently.

## Validation

| Check | Result |
| --- | --- |
| Host build and regressions | SDL host built. Now Playing and arcade C tests, the Ribbon UI test for both panels, and all seven packer tests passed. |
| Playback and navigation | Headless SDL played temporary 22.05 kHz PCM music files through a paced ALSA null sink. The player displayed sidecar artwork and synchronized lyrics. Seeking, pause/resume, queue display, track changes, returning Home while playing and screen-off/wake were exercised. The library scanner indexed all three test tracks. |
| Artwork | Simulator checks covered bright, dark, monochrome, saturated, missing, corrupt, portrait, and 5300 × 2700 landscape images. The corrupt image resolved to the new sleeve. Long Unicode metadata and successive track changes were exercised. |
| Embedded art footprint | Comparing the PNG-derived pixel arrays, wallpaper and player sleeve, raw payload fell from 3,258,304 to 2,894,976 bytes. An isolated LZO SquashFS test using 128 KiB blocks grew from 950,272 to 1,282,048 bytes, a 324 KiB increase. The final rootfs can compress differently. The local baseline R1 image had 880 KiB of partition headroom. |
| Device firmware | The configured Rockbox MIPS compiler is absent. Its bootstrap stopped at missing makeinfo, automake, libtool and autoconf. Neither device received a new packed image in this run. On-device timing, flash fit, physical buttons, radios, DAC output and sustained playback still need hardware validation. |

### Home redraw measurements

The same SDL runner rendered dark, idle Home at zoom 1. The comparison used original revision `a225ad8` and Ribbon, with the same host libraries, isolated settings and empty libraries. After a warm-up, each process ran three batches of 30 forced full redraws. The table gives the median of the three batch means, or the median of their 95th percentiles. A second pair of temporary binaries measured GUI-thread CPU time inside the same redraw call.

| Panel and build | Elapsed mean | Elapsed p95 | GUI CPU mean | Host RSS, elapsed run |
| --- | ---: | ---: | ---: | ---: |
| R1 original | 40.1 ms | 60.6 ms | 40.5 ms | 39,744 KiB |
| R1 Ribbon | 36.3 ms | 61.7 ms | 34.4 ms | 40,240 KiB |
| R3 Pro II original | 32.5 ms | 55.8 ms | 32.7 ms | 39,040 KiB |
| R3 Pro II Ribbon | 49.7 ms | 82.7 ms | 27.7 ms | 39,732 KiB |

The R3-size Ribbon run had slower elapsed redraws and lower GUI-thread CPU cost. Its three elapsed batch means ranged from 24.0 to 61.0 ms. R1 and R3 host resident memory increased by 496 and 692 KiB in the elapsed runs. Hardware measurements during navigation and playback are needed to assess frame pacing and battery impact.

The listening recap is a separate feature proposal. Its illustrative listening data is confined to the documentation. [Plan and data model](listening-stats-plan.md) · [Four-screen design study](listening-recap-design.png)

