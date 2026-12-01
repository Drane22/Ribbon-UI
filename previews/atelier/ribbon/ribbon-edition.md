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

<details>
<summary>Artwork production prompts</summary>

The built-in ImageGen tool produced the master artwork. The approved concept sheet supplied five symbols. Atlas crops received a common transparent squircle mask. The service marks came from the repository’s original badges. The native export from the checked-in PNG masters is deterministic. [Original contact sheet and prompt](theme-feasibility.md)

**Launcher**

Produce one production icon master atlas. Square image, exact 3 x 3 contact sheet, equal-size square cells in row-major order, every cell extends continuously all the way to its grid boundaries, edges touch, zero padding/gutter between cells. No labels, typography, outlines, margins, separators or shadows outside the cell. Each cell is a separate full-bleed dark tonal background, with ONE large centered distinctive 3D folded ribbon pictogram occupying only the central 68% of its cell, so corners can be clipped later. HiBy premium DAP firmware Sonix Atelier Ribbon. Rich broad colored satin strips with simple sculptural folds, restrained two-face gradients and subtle upper left light, confident negative space. Frontal, crisp, quiet, legible at 56 pixels. Glyphs are made from folded material rather than white line icons. Precisely these subjects, reading left to right, top to bottom: 1. Streaming — an open triangular play symbol folded from a single turquoise ribbon on deep petroleum teal. 2. Games — a hand-held gamepad made of folded orchid silk, directional cross and two buttons in relief on plum. 3. More — four ribbon loops forming a neat four-petal collection motif in warm copper on russet. 4. Settings — a broad-toothed folded satin cog with a hexagonal cutout on graphite lavender. 5. All songs — a single mint quaver and two short parallel track-list bands on dark forest. 6. Artists — a sculptural performer's bust in muted peach on aubergine. 7. Album artists — two overlapping profile busts in copper and plum on plum-black. 8. Genres — three distinctly shaped curling lilac bands woven together on mulberry. 9. Years — a folded desktop calendar with two binding loops and a simple grid, no numbers, on slate blue

**Library**

Produce one production icon master atlas. Square image, exact 3 x 3 contact sheet, equal-size square cells in row-major order, every cell extends continuously all the way to its grid boundaries, edges touch, zero padding/gutter between cells. No labels, typography, outlines, margins, separators or shadows outside the cell. Each cell is a separate full-bleed dark tonal background, with ONE large centered distinctive 3D folded ribbon pictogram occupying only the central 68% of its cell, so corners can be clipped later. HiBy premium DAP firmware Sonix Atelier Ribbon. Rich broad colored satin strips with simple sculptural folds, restrained two-face gradients and subtle upper left light, confident negative space. Frontal, crisp, quiet, legible at 56 pixels. Glyphs are made from folded material rather than white line icons. Precisely these subjects, reading left to right, top to bottom: 1. Favorites — a heart folded from rose pink satin on deep burgundy. 2. Most Played — three ascending tapered equalizer bars stepping upward in apricot on umber. 3. Playlists — three parallel periwinkle strips, last strip folds into a play arrow, on indigo. 4. Explorer — an open folded gold file folder on tobacco brown. 5. Audiobook Library — a row of varied upright book spines with an angled end volume in amber. 6. Audiobook Series — a matching set of three numbered-free nested volumes in copper and terra cotta. 7. Audiobook Author — a broad folded writer's quill on golden ochre. 8. Audiobook Continue — an amber bookmark that folds into a forward play triangle on chocolate. 9. Wi-Fi transfer — two opposite-facing turquoise folded arrows under one radio arc on teal

**Utility**

Produce one production icon master atlas. Square image, exact 3 x 3 contact sheet, equal-size square cells in row-major order, every cell extends continuously all the way to its grid boundaries, edges touch, zero padding/gutter between cells. No labels, typography, outlines, margins, separators or shadows outside the cell. Each cell is a separate full-bleed dark tonal background, with ONE large centered distinctive 3D folded ribbon pictogram occupying only the central 68% of its cell, so corners can be clipped later. HiBy premium DAP firmware Sonix Atelier Ribbon. Rich broad colored satin strips with simple sculptural folds, restrained two-face gradients and subtle upper left light, confident negative space. Frontal, crisp, quiet, legible at 56 pixels. Glyphs are made from folded material rather than white line icons. Precisely these subjects, reading left to right, top to bottom: 1. Bluetooth — recognizable Bluetooth rune sculpted from folded ice blue tape on navy. 2. AirPlay — screen with a triangular base in azure satin on ink blue. 3. SonixLink — two interlocking folded links in blue and lavender on indigo. 4. DLNA — three connected media nodes in sage and aqua on pine. 5. Radio — a small tabletop tuner with a dial and angled antenna in copper and orange on brown. 6. Podcasts — a violet broadcast microphone with two opposing waves in mulberry. 7. USB DAC — a single USB plug with a short folded cable in ice blue on slate. 8. Ebook — a cream open folded book with three visible lines on terracotta. 9. Metronome — a triangular wind-up metronome with a diagonal brass pendulum on olive

**Arcade**

Produce one production icon master atlas. Square image, exact 3 x 3 contact sheet, equal-size square cells in row-major order, every cell extends continuously all the way to its grid boundaries, edges touch, zero padding/gutter between cells. No labels, typography, outlines, margins, separators or shadows outside the cell. Each cell is a separate full-bleed dark tonal background, with ONE large centered distinctive 3D folded ribbon pictogram occupying only the central 68% of its cell, so corners can be clipped later. HiBy premium DAP firmware Sonix Atelier Ribbon. Rich broad colored satin strips with simple sculptural folds, restrained two-face gradients and subtle upper left light, confident negative space. Frontal, crisp, quiet, legible at 56 pixels. Glyphs are made from folded material rather than white line icons. Precisely these subjects, reading left to right, top to bottom: 1. Tower Blast — a rising tower of broad stacked coral blocks with a gap on oxblood. 2. Block Mosaic — three colorful interlocking puzzle blocks in cobalt and amber on navy. 3. Breakwater — a turquoise breaking wave hitting a golden brick on ocean blue. 4. Orbit — one pale planet with a diagonally folded orbital ring on violet-black. 5. 2048 — a small stair of overlapping square mustard and terracotta numbered-free game tiles on plum. 6. Atelier Word — a folded ruled paper word puzzle with three square letter slots, no letters, on pine green. 7. Flappy Bird — a tiny side-view bird folded from yellow and orange paper with a broad cream wing on petrol. 8. Gearboy — an upright retro portable console with a screen, D-pad and two buttons on steel blue. 9. Record — a half-exposed record in a lilac sleeve on deep indigo

**Wallpaper**

Produce a wallpaper diptych atlas, two equal portrait panels side by side, edge to edge, no border separating them, no text, logos, cards, device or icons. Full image landscape 6:5, each individual panel 3:5 portrait. Sonix Atelier Ribbon wallpaper for a premium pocket music player. Left panel is matte midnight #10121E with a single elegant very broad loop of folded indigo and periwinkle silk with a tapered ice-blue illuminated edge winding across the lower half, fading into deep blue. Right panel is an independently composed porcelain-ivory background with a silvery lavender ribbon loop curving diagonally up from the lower right, understated cool indigo reverse face, soft matte shadows. Negative space in upper half and behind icon labels. Intentional broad form, smooth surfaces, low contrast away from the focal fold, no busy detail, no speckles. Refined luxury industrial editorial art.

**Utilities and brand containers**

One full-bleed 2 by 2 master icon atlas, four exactly equal square art regions, no gutters, labels or frames. Premium Sonix Atelier Ribbon style, simple sculptural symbols of broad folded colored satin strips, restrained dimensional upper-left lighting on matte dark tonal backgrounds. Each pictogram occupies 68% of its cell with generous safe padding, details legible at 56 pixels. Upper left: Wi-Fi settings, three curved icy jade wireless bands above a small dot, on forest green. Upper right: file manager, a teal folded open file folder holding two ice-blue paper tabs on deep petrol. Lower left: a purplish copper audio cassette with two reels, spools and a folded tape loop on dark plum. Lower right: a quiet graphite and dark indigo satin ribbon sweeping only around the lower right corner of an otherwise empty midnight field, for a third-party logo container; the center of this fourth cell must remain clear. Flat front view, colored backgrounds touch at grid boundaries edge to edge, nothing outside the grid, no text, no branding.

**Mode illustrations**

Draw a single square 2x2 icon asset atlas. Four equal square cells abut precisely, each has its own full-bleed quiet matte background to the edges, no gaps, labels, numbers or typography. Each symbol fills only the central two-thirds of its cell. Premium native music player, Sonix Atelier Ribbon: gently shaded sculptural folded satin bands, front view, clear negative space. Top left USB DAC mode: a coiled blue-silver ribbon cable connecting a USB plug and an audio jack against shaded midnight blue. Top right Bluetooth Receiver mode: the instantly recognizable Bluetooth rune formed from lavender ribbon, flanked by two curved incoming signal arcs on deep blue. Bottom left SonixLink mode: two interwoven indigo and lilac ribbon chain links between simple small device silhouettes on dark plum. Bottom right game 2048: four tactile gold and copper square puzzle tiles sliding together with an inset diagonal motion fold on plum. No text or logos except standard Bluetooth symbol.

**Fallback sleeve**

Create one square instrumental album-cover artwork for the missing-album fallback of a luxury digital audio player. Full bleed square. A dark, almost-black vinyl disc emerging from a sculptural indigo record sleeve formed from a single broad folded periwinkle ribbon, the bottom front face curves past the sleeve rim to reveal a pale blue underside. One small restrained ice-blue disc label and just two broad grooves. Artful 3/4 sleeve tilted slightly left; proper circular vinyl, collectible art object. The objects occupy the central two thirds, visible soft grounding shadow on matte midnight #10121E field with a subtle dark-to-indigo falloff. Crisp silk-paper folds, soft upper left lighting, sophisticated still life. No text, branding, icons, device frame, UI, container, squircle, numbers or labels with writing. Identifiable as a record at small sizes and legible on RGB565.

</details>
