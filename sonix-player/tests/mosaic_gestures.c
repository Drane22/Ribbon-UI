#include <assert.h>
#include <stdio.h>

#include "src/gui/arcade/game_blockmosaic.c"

void arcade_shell_mark_dirty(arcade_shell_t *s) { (void)s; }

static mosaic_t new_board(void) {
	return (mosaic_t){.selected = -1, .tray = {0, 1, -1}, .prism_slot = -1, .rng = 7};
}

static void select_first_piece(mosaic_t *g) {
	assert(begin_placement(g, 40, TRAY_Y + 10));
	assert(!finish_placement(g, 40, TRAY_Y + 10, 0).points);
	assert(g->selected == 0 && g->press == MOSAIC_RELEASED);
}

static void test_tap_preview_and_retry(void) {
	mosaic_t g = new_board();
	const int x = BOARD_X + CELL / 2;
	const int y = BOARD_Y + CELL / 2;
	g.cells[0][0] = 1;
	select_first_piece(&g);
	assert(begin_placement(&g, x, y));
	assert(g.snapping && !fits(&g, g.tray[0], g.col, g.row));
	assert(!finish_placement(&g, x, y, 0).points);
	assert(g.selected == 0 && g.tray[0] == 0);
	assert(begin_placement(&g, x, y + CELL));
	assert(g.snapping && g.col == 0 && g.row == 1 && !g.cells[1][0]);
	assert(finish_placement(&g, x, y + CELL, 0).points == 1);
	assert(g.cells[1][0] && g.selected == -1 && g.tray[0] == -1);
	assert(!finish_placement(&g, x, y + CELL, 1).points);
}

static void test_drag_and_tap_score_alike(void) {
	mosaic_t dragged = new_board();
	for (int i = 0; i < GRID - 1; ++i) dragged.cells[0][i] = 1;
	mosaic_t tapped = dragged;
	const int x = BOARD_X + GRID * CELL - CELL / 2;
	const int y = BOARD_Y + CELL / 2;
	select_first_piece(&tapped);
	assert(begin_placement(&tapped, x, y));
	assert(begin_placement(&dragged, 40, TRAY_Y + 10));
	assert(update_preview(&dragged, x, y + CELL / 2));
	assert(dragged.snapping && dragged.col == tapped.col && dragged.row == tapped.row);
	place_outcome_t drag = finish_placement(&dragged, x, y + CELL / 2, 0);
	place_outcome_t tap = finish_placement(&tapped, x, y, 0);
	assert(drag.lines == 1 && tap.lines == 1 && drag.points == tap.points);
	assert(!memcmp(dragged.cells, tapped.cells, sizeof(tapped.cells)));
}

static void test_cancel_and_edges(void) {
	mosaic_t g = new_board();
	select_first_piece(&g);
	assert(begin_placement(&g, 120, TRAY_Y + 10));
	assert(!finish_placement(&g, 120, TRAY_Y + 10, 0).points && g.selected == 1);
	int x = BOARD_X + GRID * CELL - 1;
	int y = BOARD_Y + GRID * CELL - 1;
	assert(begin_placement(&g, x, y) && g.col == GRID - 2 && g.row == GRID - 1);
	assert(!finish_placement(&g, x + 1, y, 0).points && g.selected == 1);
	assert(begin_placement(&g, x, y));
	cancel(NULL, &g);
	assert(!g.snapping && g.selected == -1 && !finish_placement(&g, x, y, 0).points);
	assert(!begin_placement(&g, x, y));
	assert(begin_placement(&g, 40, TRAY_Y + 10));
	assert(!finish_placement(&g, 0, BOARD_Y - CELL, 0).points && g.selected == -1);
}

int main(void) {
	test_tap_preview_and_retry();
	test_drag_and_tap_score_alike();
	test_cancel_and_edges();
	puts("Block Mosaic tap, drag, retry and cancellation passed.");
	return 0;
}
