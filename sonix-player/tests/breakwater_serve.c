#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#include "src/gui/arcade/game_breakwater.c"

struct arcade_shell {
	arcade_state_t state;
	int score;
};

int arcade_shell_width(const arcade_shell_t *s) { return 480; }
arcade_state_t arcade_shell_state(const arcade_shell_t *s) { return s->state; }
int arcade_shell_score(const arcade_shell_t *s) { return s->score; }
void arcade_shell_set_score(arcade_shell_t *s, int score) { s->score = score; }
void arcade_shell_restore_score(arcade_shell_t *s, int score) { s->score = score; }
void arcade_shell_mark_dirty(arcade_shell_t *s) {}
void arcade_shell_set_sub_hud(arcade_shell_t *s, const char *msg) {}
void arcade_shell_show_callout(arcade_shell_t *s, const char *msg, lv_color_t color) {}
void arcade_shell_trigger_game_over(arcade_shell_t *s, int delay_ms) {}
void arcade_sfx_play(arcade_sfx_id_t id) {}
void arcade_sfx_play_pitch(arcade_sfx_id_t id, int pitch) {}
const char *tr(const char *key) { return key; }
const theme_palette_t *theme(void) { static theme_palette_t palette; return &palette; }

static void verify_shot(arcade_shell_t *s, int press_x, int release_x) {
	breaker_t b = {.paddle = 120, .target = 120};
	park_single_ball(&b);
	touch(s, &b, true, press_x, 480);
	aim(s, &b, release_x, 550);
	assert(!b.served && b.aiming_serve && waiting_for_serve(&b));
	float angle = serve_angle(&b);
	float expected_x = touch_target(&b, release_x, 480);
	assert(b.paddle == expected_x && b.balls[0].x == expected_x);
	assert(press_x == release_x ? angle == 0 : (release_x > press_x ? angle > 0 : angle < 0));
	float speed = ball_speed(&b);
	touch(s, &b, false, release_x, 550);
	assert(b.served && !b.aiming_serve && b.balls[0].x == expected_x);
	assert(fabsf(b.balls[0].vx - speed * sinf(angle)) < 0.03f);
	assert(fabsf(b.balls[0].vy + speed * cosf(angle)) < 0.03f);
	float shot_vx = b.balls[0].vx;
	touch(s, &b, true, 200, 450);
	aim(s, &b, 220, 456);
	assert(b.target == 110 && b.paddle == expected_x);
	touch(s, &b, false, 220, 456);
	assert(b.balls[0].vx == shot_vx && b.served);
}

int main(void) {
	arcade_shell_t ui = {.state = ARCADE_ST_PLAYING};
	verify_shot(&ui, 100, 100);
	verify_shot(&ui, 300, -10);
	verify_shot(&ui, 100, 510);

	breaker_t b = {.paddle = 120, .target = 120, .rng = 71};
	rack(&b);
	touch(&ui, &b, true, 160, 600);
	aim(&ui, &b, 220, 610);
	cancel_serve(&ui, &b);
	touch(&ui, &b, false, 220, 610);
	assert(!b.served && !b.aiming_serve && serve_angle(&b) == 0);

	touch(&ui, &b, true, 80, 600);
	touch(&ui, &b, false, 100, 600);
	assert(b.served && b.balls[0].x == 50 && b.balls[0].vx > 0);
	touch(&ui, &b, true, 100, 600);
	rack(&b);
	touch(&ui, &b, false, 160, 600);
	assert(!b.served && !b.aiming_serve);

	apply_powerup(&ui, &b, DROP_MULTI);
	assert(!b.served && b.balls[1].active && b.balls[2].active);
	touch(&ui, &b, true, 320, 500);
	assert(b.balls[2].x == b.paddle && b.paddle == 160);
	touch(&ui, &b, false, 320, 500);
	assert(b.served && b.balls[1].vx < 0 && b.balls[2].vx > 0);

	ui.state = ARCADE_ST_TITLE;
	rack(&b);
	step(&ui, &b, 1.0f / 30.0f);
	assert(b.served && b.balls[0].vy < 0 && b.balls[0].vx != 0);
	puts("Breakwater serve, aim, cancel, multiball and demo passed.");

	// Wave checkpoint: clear two waves, step away mid-wave with a life lost,
	// write it through a real config file, then resume the identical reef.
	char path[] = "/tmp/sonix-breakwater-XXXXXX";
	int fd = mkstemp(path);
	assert(fd >= 0);
	close(fd);
	assert(config_init(path));
	ui.state = ARCADE_ST_PLAYING;
	start_run(&ui, &b);
	assert(!game_breakwater_has_saved());
	for (int w = 0; w < 9; w++) { // crosses the 8-reef reshuffle
		b.wave++;
		ui.score += 100;
		rack(&b);
		b.wave_score = ui.score;
		write_checkpoint(&b);
	}
	uint8_t reef[ROWS][COLS];
	memcpy(reef, b.bricks, sizeof(reef));
	int wave = b.wave, opened_with = b.wave_score;
	b.bricks[0][0] = BRICK_NONE; // progress inside the wave is not kept
	b.lives = 2;
	ui.score += 37;
	leave(&ui, &b);
	char rec[128];
	snprintf(rec, sizeof(rec), "%s", config_get("arcade", "breakwater_run", ""));
	assert(strlen(rec) < 64 && strncmp(rec, "v1:", 3) == 0);
	assert(config_init(path)); // restart
	assert(game_breakwater_has_saved());
	breaker_t r = {0};
	ui.score = 0;
	resume_run(&ui, &r);
	assert(r.wave == wave && r.lives == 2 && ui.score == opened_with && r.wave_score == opened_with);
	assert(memcmp(r.bricks, reef, sizeof(reef)) == 0 && !r.served);

	// Damaged or hostile records never offer Resume.
	static const char *const bad[] = {
		"", "v2:3,2,10,5,01234567", "v1:0,2,10,5,01234567", "v1:3,0,10,5,01234567", "v1:3,9,10,5,01234567",
		"v1:3,2,-1,5,01234567", "v1:3,2,10,0,01234567", "v1:3,2,10,5,01234566", "v1:3,2,10,5,0123456",
		"v1:3,2,10,5,012345678", "v1:3,2,10,5,01234567x", "v1:3,2,10,99999999999,01234567",
	};
	for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
		config_set("arcade", "breakwater_run", bad[i]);
		assert(!game_breakwater_has_saved());
	}

	// Losing the last life retires the checkpoint.
	config_set("arcade", "breakwater_run", rec);
	assert(game_breakwater_has_saved());
	resume_run(&ui, &r);
	r.lives = 1;
	r.served = true;
	memset(r.balls, 0, sizeof(r.balls));
	step(&ui, &r, 1.0f / 30.0f);
	assert(r.lost && !game_breakwater_has_saved());
	unlink(path);
	puts("Breakwater wave checkpoint, restart, rejection and game-over passed.");
	return 0;
}
