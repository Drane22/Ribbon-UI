"""Exercise live wallpaper changes and saved appearance on both simulator panels."""

import colorsys
import configparser
from datetime import date, timedelta
import os
from pathlib import Path
import sqlite3
import subprocess
import tempfile
import unittest
import wave

from PIL import Image, ImageStat


PLAYER = Path(__file__).resolve().parents[1]


class RibbonAppearanceTest(unittest.TestCase):
    def run_ui(self, root, height, steps):
        script = root / "steps.txt"
        script.write_text("\n".join(["wait 500", *steps, "quit", ""]))
        env = dict(os.environ, SDL_VIDEODRIVER="dummy", SDL_AUDIODRIVER="dummy",
                   SONIX_LANG_DIR=str(PLAYER.parent / "sonix-packer/assets/R1/usr/resource/sonix/language"),
                   SONIX_PANEL=f"480x{height}", SONIX_ZOOM="1",
                   SONIX_CONFIG=str(root / "config.ini"), SONIX_EBOOK_CONFIG=str(root / "ebook.ini"),
                   SONIX_SD_ROOT=str(root / "sd"), SONIX_AUTOTEST=str(script))
        # The host audio backend uses ALSA even with SDL's dummy video driver.
        alsa = root / "asound.conf"
        alsa.write_text("pcm.!default { type null }\n")
        env["ALSA_CONFIG_PATH"] = str(alsa)
        result = subprocess.run([str(PLAYER / "sonix_player_host")], cwd=PLAYER, env=env,
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=65)
        self.assertEqual(result.returncode, 0, result.stdout.decode(errors="replace")[-2000:])
        return result.stdout.decode(errors="replace")

    def check_wallpaper(self, path, height, dark):
        with Image.open(path) as shot:
            self.assertEqual(shot.size, (480, height))
            # This strip is outside Home's workspace and always exposes the wallpaper.
            strip = shot.crop((2, height // 2 - 32, 14, height // 2)).convert("L")
            brightness = ImageStat.Stat(strip).mean[0]
            if dark:
                self.assertLess(brightness, 70)
            else:
                self.assertGreater(brightness, 170)
            music_icon = shot.crop((52, height - 100, 96, height - 61)).convert("L")
            icon_luma = ImageStat.Stat(music_icon).mean[0]
            if dark:
                self.assertLess(icon_luma, 110)
            else:
                self.assertGreater(icon_luma, 145)

    def test_switch_and_relaunch(self):
        for height in (800, 720):
            with self.subTest(height=height), tempfile.TemporaryDirectory() as folder:
                root = Path(folder)
                (root / "sd").mkdir()
                config = root / "config.ini"
                config.write_text("[ui]\nlanguage = English\nstartup_animation = 0\n"
                                  "dark_theme = 1\naccent = 4\n[clock]\nconfigured = 1\n")
                # Use the real Home dock, Settings row, appearance choices and back buttons.
                appearance = [f"tap 410 {height - 65}", "wait 350", "tap 210 246", "wait 350"]
                back = ["tap 42 88", "wait 350", "tap 42 88", "wait 350"]
                self.run_ui(root, height, [f"shot {root}/initial.png", *appearance, "tap 230 248",
                                          "wait 350", *back, f"shot {root}/light.png"])
                self.check_wallpaper(root / "initial.png", height, True)
                self.check_wallpaper(root / "light.png", height, False)
                saved = configparser.ConfigParser()
                saved.read(config)
                self.assertFalse(saved.getboolean("ui", "dark_theme"))
                self.assertEqual(saved.getint("ui", "accent"), 4)
                self.run_ui(root, height, [f"shot {root}/restored.png", *appearance, "tap 90 248",
                                          "wait 350", *back, f"shot {root}/dark.png"])
                self.check_wallpaper(root / "restored.png", height, False)
                self.check_wallpaper(root / "dark.png", height, True)

    def test_word_edit_and_resume_practice(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            (root / "sd").mkdir()
            config = root / "config.ini"
            config.write_text("[ui]\nlanguage = English\nstartup_animation = 0\ndark_theme = 1\n"
                              "[clock]\nconfigured = 1\n[word]\npractice_seed = 12345\n")
            open_word = ["tap 380 248", "wait 350", "tap 180 212", "wait 350"]
            # Play a real practice round, submit BRAVE, then type TRACK. Removing
            # A in the middle and pressing Backspace should leave TRC on row two.
            self.run_ui(root, 800, [*open_word, "tap 200 618", "tap 236 670", "wait 250",
                                    "tap 285 755", "tap 170 638", "tap 55 695", "tap 240 755",
                                    "tap 124 637", "tap 44 755", "wait 2200",
                                    "tap 216 638", "tap 170 638", "tap 55 695", "tap 194 755",
                                    "tap 378 695", "tap 239 282", "tap 436 755", "tap 239 215",
                                    "tap 441 40", "wait 300", "tap 240 495", "wait 350",
                                    "tap 42 88", "wait 350", "tap 410 735", "wait 350",
                                    "tap 210 246", "wait 350", "tap 230 248", "wait 350"])
            saved = configparser.ConfigParser()
            saved.read(config)
            self.assertFalse(saved.getboolean("ui", "dark_theme"))
            self.assertEqual(saved["word"]["mode"], "practice")
            self.assertEqual(saved["word"]["practice_guesses"], "BRAVE")
            self.assertEqual(saved["word"]["draft"], "TRC")
            answer = saved["word"]["answer"]
            # A new process must reopen straight into the same editable guess.
            self.run_ui(root, 800, [*open_word, "tap 107 282"])
            saved.read(config)
            self.assertEqual(saved["word"]["draft"], "RC")
            self.assertEqual(saved["word"]["answer"], answer)
            self.assertEqual(saved.getint("word", "practice_cursor"), 1)

    def test_legacy_daily_and_series_resume(self):
        today = date.today()
        day = today.year * 1000 + today.timetuple().tm_yday
        cases = [
            (f"day = {day}\nguesses = AROSE\n", "AROSE"),
            ("mode = series\nanswer = POWER\nround = 2\nseries_guesses = 4\nseries_wins = 1\n"
             "practice_guesses = BRAVE\ndraft = TR\n", "BRAVE"),
        ]
        for checkpoint, history in cases:
            with self.subTest(checkpoint=checkpoint), tempfile.TemporaryDirectory() as folder:
                root = Path(folder)
                (root / "sd").mkdir()
                config = root / "config.ini"
                config.write_text("[ui]\nlanguage = English\nstartup_animation = 0\n"
                                  "[clock]\nconfigured = 1\n[word]\n" + checkpoint)
                self.run_ui(root, 800, ["tap 380 248", "wait 350", "tap 180 212",
                                       "wait 350", "tap 55 695"])
                saved = configparser.ConfigParser()
                saved.read(config)
                if checkpoint.startswith("day"):
                    self.assertEqual(saved["word"]["guesses"], history)
                    self.assertEqual(saved["word"]["draft"], "A")
                else:
                    self.assertEqual(saved["word"]["practice_guesses"], history)
                    self.assertEqual(saved["word"]["draft"], "TRA")
                    self.assertEqual(saved.getint("word", "round"), 2)
                    self.assertEqual(saved.getint("word", "series_wins"), 1)
                    self.assertEqual(saved.getint("word", "series_guesses"), 4)

    def test_power_hold_with_display_off(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            (root / "sd").mkdir()
            (root / "config.ini").write_text("[ui]\nlanguage = English\nstartup_animation = 0\n"
                                             "[clock]\nconfigured = 1\n")
            before_hold = root / "after-press.png"
            after_hold = root / "still-running.png"
            log = self.run_ui(root, 800, ["key p", "wait 700", f"shot {before_hold}",
                                         "key p 6000", "wait 3000", f"shot {after_hold}"])
            self.assertTrue(before_hold.exists())
            self.assertIn("power: screen off", log)
            self.assertIn("power held, shutting down", log)
            self.assertFalse(after_hold.exists())

    def test_fixed_player_accents(self):
        presets = [(185, 220, 250), (255, 120, 0), (229, 165, 10),
                   (46, 194, 126), (145, 65, 172), (213, 97, 153)]
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            tracks = []
            for colour in ("red", "blue"):
                album = root / "sd" / colour
                album.mkdir(parents=True)
                Image.new("RGB", (320, 320), colour).save(album / "cover.jpg")
                track = album / "music.wav"
                with wave.open(str(track), "wb") as audio:
                    audio.setparams((1, 2, 8000, 0, "NONE", ""))
                    audio.writeframes(bytes(2 * 8000 * 90))
                tracks.append(str(track))

            for height in (720, 800):
                for preset, rgb in enumerate(presets):
                    with self.subTest(height=height, preset=preset):
                        (root / "config.ini").write_text(
                            f"[ui]\nlanguage = English\nstartup_animation = 0\naccent = {preset}\n"
                            f"dark_theme = {int(height == 800)}\n[clock]\nconfigured = 1\n"
                            "[ambient]\naccent_mode = 0\n")
                        self.run_ui(root, height, ["play_queue 0 " + "|".join(tracks), "wait 850",
                                                  f"shot {root}/red.png", "drag_swipe 385 310 98 310 10",
                                                  "wait 850", f"shot {root}/blue.png"])
                        button = (223, 612 if height == 720 else 705)
                        samples = []
                        for colour, channel in (("red", 0), ("blue", 2)):
                            with Image.open(root / (colour + ".png")) as shot:
                                self.assertEqual(shot.size, (480, height))
                                self.assertGreater(shot.getpixel((240, 300))[channel], 230)
                                samples.append((shot.getpixel(button), shot.getpixel((464, 70))))
                        self.assertEqual(samples[0], samples[1])
                        fill, background = samples[0]
                        self.assertGreater(sum(fill) - sum(background), 230)
                        # Brightness is adjusted for readability. Hue should
                        # still match the selected preset on the RGB565 panel.
                        distance = abs(colorsys.rgb_to_hsv(*fill[:3])[0] - colorsys.rgb_to_hsv(*rgb)[0])
                        self.assertLess(min(distance, 1 - distance), 0.035)

    def test_level_meter_sits_inside_the_cover(self):
        # The meter must be built at all (it once never was) and must follow a
        # cover that is not square: a 16:9 sleeve ends well above hero_box.
        import math
        import struct
        period = [int(20000 * math.sin(2 * math.pi * k / 50)) for k in range(50)]  # 441 Hz at 22.05 kHz
        tone = b"".join(struct.pack("<hh", v, v) for v in period) * (22050 // 50 * 12)
        for height in (800, 720):
            with self.subTest(height=height), tempfile.TemporaryDirectory() as folder:
                root = Path(folder)
                album = root / "sd" / "wide"
                album.mkdir(parents=True)
                Image.new("RGB", (480, 270), (160, 60, 40)).save(album / "cover.jpg")
                track = album / "music.wav"
                with wave.open(str(track), "wb") as audio:
                    audio.setparams((2, 2, 22050, 0, "NONE", ""))
                    audio.writeframes(tone)
                shots = {}
                for on in (0, 1):
                    (root / "config.ini").write_text(
                        "[ui]\nlanguage = English\nstartup_animation = 0\ndark_theme = 1\n"
                        f"[clock]\nconfigured = 1\n[screen]\nvu_meter = {on}\nvu_style = 0\n")
                    self.run_ui(root, height, [f"play_queue 0 {track}", "wait 1500", f"shot {root}/vu{on}.png"])
                    shots[on] = Image.open(root / f"vu{on}.png").convert("RGB")
                # The cover's rows, down the middle column of the meter-less shot.
                cover_rows = [y for y in range(height) if
                              sum(abs(a - b) for a, b in zip(shots[0].getpixel((240, y)), (160, 60, 40))) < 60]
                self.assertTrue(cover_rows, "the wide cover is not on screen")
                top, bottom = min(cover_rows), max(cover_rows)
                self.assertLess(bottom - top, 330, "the cover was not drawn wide")
                changed = [y for y in range(60, height - 200) for x in range(40, 440, 4)
                           if sum(abs(a - b) for a, b in zip(shots[0].getpixel((x, y)), shots[1].getpixel((x, y)))) > 60]
                self.assertGreater(len(changed), 200, "the level meter did not appear")
                self.assertGreaterEqual(min(changed), top)
                self.assertLessEqual(max(changed), bottom + 1)

    def test_player_swipe_right_returns_home(self):
        for height in (800, 720):
            with self.subTest(height=height), tempfile.TemporaryDirectory() as folder:
                root = Path(folder)
                (root / "config.ini").write_text("[ui]\nlanguage = English\nstartup_animation = 0\ndark_theme = 0\n"
                                                 "[clock]\nconfigured = 1\n")
                album = root / "sd" / "One"
                album.mkdir(parents=True)
                Image.new("RGB", (320, 320), "red").save(album / "cover.jpg")
                track = album / "One.wav"
                with wave.open(str(track), "wb") as audio:
                    audio.setparams((1, 2, 8000, 0, "NONE", ""))
                    audio.writeframes(bytes(2 * 8000 * 90))
                self.run_ui(root, height, [
                    f"play_queue 0 {track}", "wait 800",
                    # A leftward swipe below the sleeve is not the player's gesture.
                    f"drag_swipe 400 {height - 30} 60 {height - 30} 10", "wait 500", f"shot {root}/left.png",
                    # A rightward one sends the player back to Home.
                    f"drag_swipe 60 {height - 30} 400 {height - 30} 10", "wait 600", f"shot {root}/home.png",
                ])
                with Image.open(root / "left.png") as img:
                    strip = img.crop((2, height // 2 - 32, 14, height // 2)).convert("L")
                    self.assertLess(ImageStat.Stat(strip).mean[0], 100)  # still the dark player
                self.check_wallpaper(root / "home.png", height, False)

    def test_carousel_peek_cancel_and_commit(self):
        for height in (800, 720):
            with self.subTest(height=height), tempfile.TemporaryDirectory() as folder:
                root = Path(folder)
                (root / "config.ini").write_text("[ui]\nlanguage = English\nstartup_animation = 0\n"
                                                 "[clock]\nconfigured = 1\n[screen]\nscreensaver = 1\n")
                tracks = []
                for name, colour in [("One", "red"), ("Two", "lime"), ("Three", "blue")]:
                    album = root / "sd" / name
                    album.mkdir(parents=True)
                    Image.new("RGB", (320, 320), colour).save(album / "cover.jpg")
                    track = album / (name + ".wav")
                    with wave.open(str(track), "wb") as audio:
                        audio.setparams((1, 2, 8000, 0, "NONE", ""))
                        audio.writeframes(bytes(2 * 8000 * 90))
                    tracks.append(str(track))
                log = self.run_ui(root, height, ["play_queue 1 " + "|".join(tracks), "wait 800", f"shot {root}/before.png",
                                             "drag_hold 330 310 275 310 8", f"shot {root}/peek.png",
                                             "wait 200", "drag_release", "wait 400", f"shot {root}/rest.png",
                                             "drag_swipe 388 313 100 313 10", "wait 40", f"shot {root}/commit.png",
                                             "wait 500", f"shot {root}/settled.png", "key p", "wait 650",
                                             "key p", "wait 500", f"shot {root}/saver.png"])
                for name, channel in [("peek", 1), ("rest", 1), ("commit", 2), ("settled", 2)]:
                    with Image.open(root / (name + ".png")) as img:
                        # Follow the exposed incoming cover at release. During a
                        # peek and snap-back the centre still belongs to song two.
                        pos = (350, 300) if name == "commit" else (240, 300)
                        pixel = img.getpixel(pos)
                        self.assertGreater(pixel[channel], max(pixel[(channel+1) % 3], pixel[(channel+2) % 3]) + 60)
                # The clear right margin above the stage shows the ambient field,
                # independent of cover opacity and the transport palette.
                edge = (464, 70)
                def edge_pixel(name):
                    with Image.open(root / (name + ".png")) as img:
                        return img.getpixel(edge)[:3]
                before = edge_pixel("before")
                self.assertEqual(before, edge_pixel("rest"))
                self.assertGreater(edge_pixel("peek")[2], before[2])
                self.assertGreater(edge_pixel("settled")[2], edge_pixel("peek")[2])
                with Image.open(root / "saver.png") as img:
                    # A centred, contained blue sleeve with visible space at both sides.
                    self.assertGreater(img.getpixel((240, height // 2))[2], 200)
                    self.assertLess(img.getpixel((12, height // 2))[2], 160)
                    self.assertLess(img.getpixel((464, height // 2))[2], 160)
                self.assertEqual(log.count("play requested '" + tracks[2] + "'"), 1)
                self.assertNotIn("play requested '" + tracks[0] + "'", log)

    def test_lockscreen_blurred_album_flick_and_mini_skip(self):
        for height in (800, 720):
            with self.subTest(height=height), tempfile.TemporaryDirectory() as folder:
                root = Path(folder)
                (root / "config.ini").write_text(
                    "[ui]\nlanguage = English\nstartup_animation = 0\ndark_theme = 0\n"
                    "[clock]\nconfigured = 1\n[screen]\nscreensaver = 1\n"
                )
                tracks = []
                for idx in (1, 2):
                    album = root / "sd" / f"Album{idx}"
                    album.mkdir(parents=True)
                    art = Image.new("RGB", (320, 320), (240, 50, 30))
                    art.paste((20, 180, 250), (0, 160, 320, 320))
                    art.save(album / "cover.jpg")
                    track = album / f"track{idx}.wav"
                    with wave.open(str(track), "wb") as audio:
                        audio.setparams((1, 2, 8000, 0, "NONE", ""))
                        audio.writeframes(bytes(2 * 8000 * 90))
                    tracks.append(str(track))

                log = self.run_ui(root, height, [
                    "play_queue 0 " + "|".join(tracks),
                    "wait 650",
                    "sheet_close",
                    "wait 300",
                    f"shot {root}/home_before.png",
                    # Tap Home mini-player's new Next button to advance without opening sheet
                    "tap 427 122",
                    "wait 500",
                    # Lock and wake into the blurred-album lockscreen under Light theme
                    "key p",
                    "wait 500",
                    "key p",
                    "wait 450",
                    f"shot {root}/lock_blur.png",
                    # Short, fast upward flick (90 px < height/5) must dismiss lockscreen
                    "drag_swipe 240 600 240 510 3",
                    "wait 350",
                    f"shot {root}/after_flick.png",
                ])
                self.assertIn("play requested '" + tracks[1] + "'", log)
                with Image.open(root / "lock_blur.png") as img:
                    # Blurred album backdrop preserves top-warm / bottom-cool spatial colours
                    # and stays darkened even when Home uses Porcelain light theme.
                    top_bg = img.getpixel((24, 150))[:3]
                    bot_bg = img.getpixel((24, height - 150))[:3]
                    self.assertGreater(top_bg[0], top_bg[2] + 30, f"top_bg={top_bg}")
                    self.assertLess(top_bg[0], 160, f"top_bg={top_bg}")
                    self.assertGreater(bot_bg[2], bot_bg[0] + 30, f"bot_bg={bot_bg}")
                    self.assertLess(bot_bg[2], 160, f"bot_bg={bot_bg}")
                    # Crisp rounded sleeve in the centre keeps both halves vivid.
                    self.assertGreater(img.getpixel((240, height // 2 - 60))[0], 190)
                    self.assertGreater(img.getpixel((240, height // 2 + 60))[2], 190)
                # Fast upward flick returned to Porcelain light Home screen.
                self.check_wallpaper(root / "after_flick.png", height, False)

    def _recap_segment_active(self, pixel, dark):
        r, g, b = pixel[:3]
        if dark:
            return (r + g + b) > 480
        return (b - r) > 65

    def _assert_recap_segments(self, shot_path, height, dark, active_mask):
        xs = (60, 180, 300, 420)
        with Image.open(shot_path) as img:
            self.assertEqual(img.size, (480, height))
            actual = tuple(self._recap_segment_active(img.getpixel((x, 51)), dark) for x in xs)
            self.assertEqual(actual, active_mask, f"{shot_path.name}: got {[img.getpixel((x, 51)) for x in xs]}")

    def test_listening_stats_and_recap_stories(self):
        # 1. Empty state via Music -> Music settings -> Listening stats
        with tempfile.TemporaryDirectory() as empty_dir:
            eroot = Path(empty_dir)
            (eroot / "sd").mkdir()
            (eroot / "config.ini").write_text(
                "[ui]\nlanguage = English\nstartup_animation = 0\ndark_theme = 1\n[clock]\nconfigured = 1\n"
            )
            self.run_ui(eroot, 800, [
                "tap 74 735", "wait 300",
                "tap 436 84", "wait 300",
                "tap 240 560", "wait 350",
                f"shot {eroot}/empty.png",
            ])
            with Image.open(eroot / "empty.png") as img:
                self.assertEqual(img.size, (480, 800))
                self.assertFalse(self._recap_segment_active(img.getpixel((60, 51)), True))

        # 2. Seeded multi-story recap on 480x800 (Dark + Light) and 480x720 (Large text),
        #    plus continuous playback, story swipes, and left-edge system swipe-back.
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            sd = root / "sd"
            sd.mkdir()
            tracks = []
            specs = [
                ("Glass Harbour", "Lena Vale", "Harbour Light", "#3b66d4", 18, 23160),
                ("Slow Field", "Orchid Hour", "Quiet Meadow", "#529471", 14, 17400),
                ("Pale Current", "Ari Sol", "Drifting", "#6a5acd", 11, 15600),
            ]
            for idx, (title, artist, album, colour, plays, secs) in enumerate(specs, start=1):
                sub = sd / f"rec_{idx}"
                sub.mkdir(parents=True)
                Image.new("RGB", (320, 320), colour).save(sub / "cover.jpg")
                wav_path = sub / f"song_{idx}.wav"
                with wave.open(str(wav_path), "wb") as wf:
                    wf.setparams((1, 2, 8000, 0, "NONE", ""))
                    wf.writeframes(bytes(2 * 8000 * 90))
                tracks.append((idx, str(wav_path), title, artist, album, plays, secs))

            (root / "config.ini").write_text(
                "[ui]\nlanguage = English\nstartup_animation = 0\ndark_theme = 1\n[clock]\nconfigured = 1\n"
            )
            self.run_ui(root, 800, [])

            # Dated relative to today: the recap opens on the current month, and
            # whatever the simulator plays below lands in it -- hard-coded dates
            # stop matching the moment the calendar turns over. The rich month
            # is this one, on several days as the stories expect, the single-story
            # month the one before.
            def ymd(d):
                return d.year * 10000 + d.month * 100 + d.day
            today = date.today()
            rich_day = lambda idx: ymd(today.replace(day=10 + idx * 5))
            single_day = ymd((today.replace(day=1) - timedelta(days=1)).replace(day=12))

            db_path = sd / ".local" / "library.db"
            conn = sqlite3.connect(db_path)
            cur = conn.cursor()
            for idx, path, title, artist, album, plays, secs in tracks:
                st = os.stat(path)
                cur.execute(
                    "INSERT OR REPLACE INTO MEDIA_TABLE"
                    "(id, path, name, artist, album, album_artist, genre, cue_id, dis_id, year, size, mtime, ctime, sortkey, disc, album_key)"
                    " VALUES (?, ?, ?, ?, ?, ?, 'Ambient', 0, ?, 2026, ?, ?, ?, ?, 1, ?)",
                    (idx, path, title, artist, album, artist, idx, st.st_size, int(st.st_mtime), int(st.st_ctime), title.lower(), album.lower()),
                )
                cur.execute(
                    "INSERT OR REPLACE INTO PLAY_COUNTS(path, plays, last_played) VALUES (?, ?, ?)",
                    (path, plays + 3, 1795800000 + idx),
                )
                cur.execute(
                    "INSERT OR REPLACE INTO LISTENING_STATS_DAILY(day, path, seconds, plays, title, artist, album)"
                    " VALUES (?, ?, ?, ?, ?, ?, ?)",
                    (rich_day(idx), path, secs, plays, title, artist, album),
                )
            # Single-story month (last month): unknown artist, 0 qualifying plays -> Story 1 only
            cur.execute(
                "INSERT OR REPLACE INTO LISTENING_STATS_DAILY(day, path, seconds, plays, title, artist, album)"
                " VALUES (?, ?, 900, 0, 'Untitled Tape', '', '')",
                (single_day, tracks[0][1]),
            )
            cur.execute("DELETE FROM COUNT_TABLE")
            cur.execute("INSERT INTO COUNT_TABLE(cn) VALUES (?)", (len(tracks),))
            cur.execute(
                "INSERT OR REPLACE INTO LISTENING_STATS_META(id, db_uid, tracking_start_day, undated_seconds, undated_plays)"
                " VALUES (0, 987654321, ?, 0, 0)",
                (single_day,),
            )
            conn.commit()
            conn.close()

            queue_arg = "|".join(t[1] for t in tracks)
            for tag, height, dark, text_size in [
                ("dark800", 800, True, 0),
                ("light800", 800, False, 0),
                ("large720", 720, True, 1),
            ]:
                with self.subTest(case=tag):
                    (root / "config.ini").write_text(
                        f"[ui]\nlanguage = English\nstartup_animation = 0\ndark_theme = {int(dark)}\n"
                        f"text_size = {text_size}\n[clock]\nconfigured = 1\n"
                        "[music]\ntiles = listening_stats,all,albums,artists,most_played\n"
                    )
                    next_y = height - 42
                    log = self.run_ui(root, height, [
                        f"play_queue 0 {queue_arg}", "wait 350",
                        "sheet_close", "wait 250",
                        f"tap 74 {height - 65}", "wait 300",
                        "tap 130 212", "wait 450",
                        "tap 240 430", "wait 300",
                        f"shot {root}/{tag}_s1.png",
                        "drag_swipe 380 360 110 360 8", "wait 250",
                        f"shot {root}/{tag}_s2.png",
                        f"tap 406 {next_y}", "wait 250",
                        f"shot {root}/{tag}_s3.png",
                        f"tap 406 {next_y}", "wait 250",
                        f"shot {root}/{tag}_s4.png",
                        "drag_swipe 110 360 380 360 8", "wait 250",
                        f"shot {root}/{tag}_back_s3.png",
                        "drag_swipe 8 360 340 360 10", "wait 350",
                        f"shot {root}/{tag}_summary_after_edge.png",
                    ])
                    self.assertIn("play requested '" + tracks[0][1] + "'", log)
                    self._assert_recap_segments(root / f"{tag}_s1.png", height, dark, (True, False, False, False))
                    self._assert_recap_segments(root / f"{tag}_s2.png", height, dark, (True, True, False, False))
                    self._assert_recap_segments(root / f"{tag}_s3.png", height, dark, (True, True, True, False))
                    self._assert_recap_segments(root / f"{tag}_s4.png", height, dark, (True, True, True, True))
                    self._assert_recap_segments(root / f"{tag}_back_s3.png", height, dark, (True, True, True, False))
                    with Image.open(root / f"{tag}_summary_after_edge.png") as after_edge:
                        self.assertFalse(self._recap_segment_active(after_edge.getpixel((60, 51)), dark))

            # 3. Single-eligible-story period (last month): step left one month -> View recap -> Done
            (root / "config.ini").write_text(
                "[ui]\nlanguage = English\nstartup_animation = 0\ndark_theme = 1\n[clock]\nconfigured = 1\n"
                "[music]\ntiles = listening_stats,all,albums,artists,most_played\n"
            )
            self.run_ui(root, 800, [
                "tap 74 735", "wait 300",
                "tap 130 212", "wait 450",
                "tap 54 290", "wait 400",
                f"shot {root}/oct_summary.png",
                "tap 240 456", "wait 300",
                f"shot {root}/oct_single_story.png",
                "tap 406 758", "wait 300",
                f"shot {root}/oct_done.png",
            ])
            # Single story expands segment 0 across the full width -> all 4 sample x positions are active!
            self._assert_recap_segments(root / "oct_single_story.png", 800, True, (True, True, True, True))
            with Image.open(root / "oct_done.png") as oct_done:
                self.assertFalse(self._recap_segment_active(oct_done.getpixel((60, 51)), True))


if __name__ == "__main__":
    unittest.main()
