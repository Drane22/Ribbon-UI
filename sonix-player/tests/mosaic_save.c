#include <assert.h>
#include <limits.h>
#include <unistd.h>

#include "src/gui/arcade/game_blockmosaic.c"

struct arcade_shell {
	int score;
};

int arcade_shell_score(const arcade_shell_t *s) { return s->score; }

int main(void) {
	char path[] = "/tmp/sonix-mosaic-XXXXXX";
	int fd = mkstemp(path);
	assert(fd >= 0);
	close(fd);
	assert(config_init(path));

	arcade_shell_t ui = {.score = 123456};
	mosaic_t original = {
		.tray = {-1, 23, 0}, .prism_slot = 1, .goal = 2,
		.streak = 27, .since_clear = 1, .rng = UINT32_MAX,
	};
	for (int r = 0; r < GRID; r++) {
		for (int c = 0; c < GRID; c++) {
			unsigned color = (r + c) % (LV_ARRAYLEN(colors) + 1);
			original.cells[r][c] = color && r % 2 ? color | CELL_PRISM_BIT : color;
		}
	}
	config_set_int("arcade", "blockmosaic_best", 456789);
	save_mosaic_state(&ui, &original);
	assert(config_save());
	assert(config_init(path));
	assert(game_blockmosaic_has_saved());
	mosaic_t restored = {0};
	int score = -1;
	assert(load_mosaic_state(&restored, &score));
	assert(score == ui.score && restored.rng == original.rng);
	assert(memcmp(restored.cells, original.cells, sizeof(original.cells)) == 0);
	assert(memcmp(restored.tray, original.tray, sizeof(original.tray)) == 0);
	assert(restored.prism_slot == original.prism_slot && restored.goal == original.goal);
	assert(restored.streak == original.streak && restored.since_clear == original.since_clear);

	// The previous writer always truncated its board before the tray fields.
	char legacy[160];
	memset(legacy, '0', 128);
	strcpy(legacy + 128, ";0,1,2,-1,0,0");
	config_set("arcade", "blockmosaic_state", legacy);
	assert(config_save());
	assert(config_init(path));
	assert(!load_mosaic_state(&restored, &score));
	assert(!game_blockmosaic_has_saved());
	assert(config_get_int("arcade", "blockmosaic_best", 0) == 456789);
	assert(unlink(path) == 0);
	puts("Block Mosaic checkpoint and truncated legacy save checks passed.");
	return 0;
}
