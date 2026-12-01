# R1 games and OS roadmap

Ship the R1 controls first, then deliver two replayable games and three listening features in six phases. Loop Lines comes before Pocket Links because it can prove save and resume on a static board. Continue from Home can then use a real saved game. Pocket Links gets a separate milestone for shot physics and music playback.

The R1 has a 480 × 800 portrait layout. The R3 Pro II shares its width and has 80 fewer vertical pixels. Use the R1 to tune one-thumb reach and the R3 simulator to catch clipping throughout development. The player targets MIPS32r2 and its code budgets for 64 MB. The arcade shell already supports native controls, input cancellation, screen-off pause, and idle games. Its optional compact RGB565 surface uses 192,000 bytes plus up to 768,000 bytes for native output on R1. Use simple geometry for the two games and measure the whole player with music running. [Panel layouts](../../../README.md) · [Target build](../../../sonix-player/Makefile) · [Memory budget](../../../sonix-player/src/gui/nowplaying/cover.c) · [Arcade framebuffer](../../../sonix-player/src/gui/arcade/arcade_fb.c)

## Phase 1. Improve the two existing games

**Repair Block Mosaic saves first.** The 8 × 8 board uses 128 hexadecimal characters before tray data. The settings store retains 127 characters per value, and the loader requires at least 134. A round trip through the current settings code retained 127 of 141 characters while leaving the saved flag set. Use a versioned compact encoding or split the checkpoint into bounded fields saved together. Validate the complete checkpoint before offering Resume. Older truncated records have lost their tray data, so retire the invalid resume entry and preserve the player's best score. Verify the board, tray, special piece, goal, streak and score after a real config write and restart. [Save and load](../../../sonix-player/src/gui/arcade/game_blockmosaic.c) · [Config storage](../../../sonix-player/src/system/core/config.c)

- **Block Mosaic.** Keep dragging and add a second way to place a piece. Tap the tray to select it, press the board to see its footprint, and release on a legal square to place it. An invalid placement keeps the piece selected for another try. Send both gestures through the existing placement, scoring, and save logic. [Block Mosaic](../../../sonix-player/src/gui/arcade/game_blockmosaic.c)
- **Breakwater.** Before each serve, let the player slide to position the paddle, show the opening direction above it, and launch on release along that direction. Once the ball is moving, dragging steers the paddle as today. Handle a lost touch and screen-off explicitly so waking the device cannot fire a shot. [Breakwater](../../../sonix-player/src/gui/arcade/game_breakwater.c) · [Shell input handling](../../../sonix-player/src/gui/arcade/arcade_shell.c)

**Acceptance.** On R1, place pieces against each board edge with one thumb, compare the same move through both controls, and verify one score change and one tray change. Cancel a serve by locking the screen, then relaunch and check the first bounce against the preview. Capture the arcade and playback measurements below on the current build before comparing the changes.

## Phase 2. Add Loop Lines

Use a 5 × 5 board with large tap targets. Each tap rotates one circuit tile. Generate a connected layout, scramble the tiles, and accept any valid solution connecting all terminals with no open ends. Offer one offline daily board and unlimited practice. When the device clock is unset, practice stays available. Stop stepping the game after the rotation settles.

Save the board identity, rules version, rotations and move count. Keep the daily and practice checkpoints separate. Show the fewest moves for a completed daily board. The shared score path awards larger values, so keep the completion record keyed to that board and display it in the game and hub with the correct units. Reuse Ribbon Word’s daily and practice behavior as a reference. [Daily puzzle](../../../sonix-player/src/gui/arcade/game_word.c) · [Score handling](../../../sonix-player/src/gui/arcade/arcade_shell.c) · [Arcade hub](../../../sonix-player/src/gui/arcade/gameshub.c)

**Acceptance.** Generate a repeatable batch of seeds, verify each starts unsolved and can reach a valid solution, and check taps on edge tiles. Leave mid-board, restart the player and restore the same rotations and move count. Test midnight rollover, practice during an unfinished daily, and a thirty-move finish followed by a twenty-move finish on the same board.

## Phase 3. Add Continue from Home

Add one optional Home shortcut showing the last eligible activity, such as *Loop Lines · 8 moves* or a book title and chapter. One tap reopens a saved puzzle, the correct audiobook part, or a downloaded podcast at its saved position. Support Loop Lines and established resumable puzzles at launch. Register Pocket Links when its checkpoints arrive in phase 4.

Remember which activity was used last and resolve it through its owner when Home opens and when tapped. A game save flag, a book’s ordering field, and an episode’s local recency counter cannot establish a common timeline. Keep card-backed references tied to the card, omit unavailable or finished items, and use the local podcast playback path for downloaded files. Refresh on entry or relevant changes to avoid database work on each mini-player tick. [Home](../../../sonix-player/src/gui/shell/main_menu.c) · [Audiobook playback](../../../sonix-player/src/gui/library/audiobooks.c) · [Local podcast playback](../../../sonix-player/src/gui/streaming/podcastcard.c) · [Podcast progress](../../../sonix-player/src/system/streaming/podcaststate.h)

**Acceptance.** Resume each supported type after restart, including a book in its second file and a downloaded episode with Wi-Fi off. A completed puzzle, expired daily, deleted episode or swapped card must never reopen an unrelated item. Check the shortcut, mini-player playback button and dock together at the largest text size.

## Phase 4. Add Pocket Links

Play three portrait mini-golf holes drawn from a small collection of tested layouts. A drag strip below the course controls angle and power while the ball and aim line remain visible. Release takes the shot. A date selects a repeatable offline course, and practice deals another course. Count strokes and remember the fewest for the completed course. Use the same daily identity and completion-record conventions as Loop Lines.

Advance a single ball in fixed simulation steps while it moves. At rest the course can idle. Persist the pre-shot state and the settled outcome so interruption during a shot returns to a playable lie with a consistent stroke count. Connect completed-hole and resting-ball checkpoints to Continue from Home. [Arcade lifecycle](../../../sonix-player/src/gui/arcade/arcade_shell.h) · [Existing contact tests](../../../sonix-player/tests/arcade_contacts.c)

**Acceptance.** Verify every template has a reachable cup. Replay identical inputs at different display rates and check the resting position, cup result and score. Check grazing a wall, a corner impact, a cancelled drag, and screen-off during motion. Complete the same daily twice and verify the lower total wins. Test shot responsiveness with wired and Bluetooth music on an R1.

## Phase 5. Add Smart mixes

Add *Unplayed* and *Seldom played* under Music. Unplayed means zero qualifying plays, including tracks with no count row. Seldom played draws from tracks with positive counts, lowest first, and varies ties between fresh mixes. Build a bounded snapshot of up to 25 indexed tracks from the mounted card when requested. Once started, the mix uses the ordinary queue and can survive a reboot in its original order.

Use the existing library index and lifetime play counts. Build a usable result before replacing the active queue. A fresh card with no listening history can already produce an Unplayed mix. [Library and play counts](../../../sonix-player/src/system/library/library.c) · [Queue APIs](../../../sonix-player/src/system/playback/playlist.h)

**Acceptance.** Exercise an empty card, a fresh library, tied play counts, a rescan, card removal during selection and a large library during playback. Verify unique playable entries, correct ordering by eligibility, continued playback when there are no matches, and the same queue and current position after reboot. Run this with recap collection paused as well.

## Phase 6. Add Listening presets

Add an optional Control Centre tile to select a named preset such as *Bedtime*. Save brightness, screen timeout, and a sleep-timer setting. Apply brightness and timeout through the existing settings paths. Apply the timer to the active listening type so music, audiobook and podcast settings remain independent. When idle or using a source without a sleep timer, apply the display fields and show that no timer was armed. Show the chosen values before the user saves a preset. [Control Centre](../../../sonix-player/src/gui/shell/quickpanel.c) · [Screen settings](../../../sonix-player/src/gui/settings/settings.c) · [Sleep timer semantics](../../../sonix-player/src/system/playback/sleeptimer.h)

**Acceptance.** Apply Bedtime during a song, book and podcast, then while idle and in Bluetooth receiver mode. Check actual brightness and timeout, timer expiry, pause and restart, media changes, and saved values after reboot. Existing customized Control Centre layouts, including full ones, must retain their tile order after upgrade.

## Integration and device verification

The orchestrator can run arcade and OS work in parallel after phase 1. Integrate in the order above. Agree the game identity, checkpoint and completed-record formats before wiring Home. Give one integration owner responsibility for shared hub and Home wiring, configuration compatibility and the two language overlays. Smart mixes and Listening presets can be developed independently of Pocket Links.

Run isolated SDL checks at 480 × 800 first and 480 × 720 second for every UI change. Include light, dark, large text, and long translated labels. Set model resources separately when testing device-specific behavior. Keep the existing Arcade, Now Playing, Listening Stats and Ribbon checks and add focused tests for the acceptance cases above. [Simulator and model selection](../../../README.md) · [Ribbon UI fixtures](../../../sonix-player/tests/ribbon_appearance.py)

Before R1 release, compare the same music, volume, output and display settings on baseline and candidate firmware. Exercise gameplay, lock and wake, and repeated entry and exit. Record frame times, available memory, playback CPU and audio-write recoveries. Look for uninterrupted sound, no added recoveries and stable memory across repeated runs. Verify physical thumb reach and measure battery use on hardware before making a runtime claim. Build the MIPS target, run its ABI check, and verify the compressed root filesystem fits the selected firmware base. Repeat the physical checks with the R3 Pro II image before declaring that model ready. [Playback diagnostics](../../../sonix-player/src/system/audio/audio.c) · [Firmware packer](../../../sonix-packer/sonix_firmware_packer.sh)
