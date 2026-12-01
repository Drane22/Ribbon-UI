// Run with make test-relicgrid_rules: the Relic Grid rules, without LVGL.
#include <assert.h>
#include <stdio.h>

#include "src/gui/arcade/game_relicgrid.c"

static int any_adjacent(const rg_state_t *st) {
	for (int i = 0; i < RG_CELLS; i++) {
		if (rg_adjacent(st->hero, i)) return i;
	}
	return -1;
}

static void test_new_run(void) {
	rg_state_t st;
	rg_new_run(&st, 1234);
	assert(st.hp == RG_START_HP && st.floor == 1 && st.boss_in == RG_BOSS_EVERY && st.offer[0] == -1);
	for (int i = 0; i < RG_CELLS; i++) {
		if (i == st.hero) assert(st.cells[i].kind == RG_EMPTY);
		else assert(st.cells[i].kind != RG_EMPTY && st.cells[i].kind != RG_BOSS);
		if (rg_adjacent(i, st.hero) && st.cells[i].kind == RG_MONSTER) assert(st.cells[i].value <= 2);
	}
}

static void test_adjacency_and_combat(void) {
	rg_state_t st;
	rg_new_run(&st, 99);
	st.hero = 5;
	st.cells[5] = (rg_card_t){RG_EMPTY, 0};
	st.cells[9] = (rg_card_t){RG_MONSTER, 6}; // below the hero
	st.cells[0] = (rg_card_t){RG_GOLD, 3};	  // diagonal: not reachable
	rg_result_t r;
	assert(!rg_move(&st, 0, &r) && !r.moved && st.hero == 5);
	assert(!rg_move(&st, 15, &r));

	// Weapon 3 + thorns 1 against a 6: 2 damage, shield 1 soaks one of them.
	st.weapon = 3;
	st.shield = 1;
	st.relics[RELIC_THORNS] = 1;
	int score = st.score;
	assert(rg_move(&st, 9, &r) && r.moved && r.killed);
	assert(r.blocked == 1 && r.damage == 1 && st.hp == RG_START_HP - 1);
	assert(st.weapon == 2 && st.shield == 0 && st.score == score + 6);
	assert(st.hero == 9 && st.cells[9].kind == RG_EMPTY && st.cells[5].kind != RG_EMPTY);

	// Plating takes 1 off every hit; Stride takes 2 off traps.
	st.relics[RELIC_PLATING] = 1;
	st.relics[RELIC_STRIDE] = 1;
	st.cells[13] = (rg_card_t){RG_TRAP, 4};
	int hp = st.hp;
	assert(rg_move(&st, 13, &r) && r.damage == 1 && st.hp == hp - 1);

	// Potions cap at max HP; the Flask adds one.
	st.relics[RELIC_FLASK] = 1;
	st.hp = 5;
	st.cells[12] = (rg_card_t){RG_POTION, 2};
	assert(rg_move(&st, 12, &r) && r.healed == 3 && st.hp == 8);
	st.cells[8] = (rg_card_t){RG_POTION, 4};
	assert(rg_move(&st, 8, &r) && st.hp == st.max_hp);

	// Midas adds one to gold, and gold counts towards the score.
	st.relics[RELIC_MIDAS] = 2;
	st.cells[4] = (rg_card_t){RG_GOLD, 3};
	score = st.score;
	assert(rg_move(&st, 4, &r) && r.gold == 5 && st.gold >= 5 && st.score == score + 5);
}

static void test_boss_cycle_and_relic_choice(void) {
	rg_state_t st;
	rg_new_run(&st, 4242);
	rg_result_t r;
	int spawned_at = -1;
	for (int t = 0; t < RG_BOSS_EVERY; t++) {
		int target = any_adjacent(&st);
		// Make every step harmless so the walk is about the clock.
		st.cells[target] = (rg_card_t){RG_GOLD, 1};
		for (int i = 0; i < RG_CELLS; i++) {
			if (st.cells[i].kind == RG_BOSS) assert(t == RG_BOSS_EVERY); // not before its time
		}
		assert(rg_move(&st, target, &r) && r.moved);
		if (r.boss_spawned) spawned_at = r.boss_cell;
	}
	assert(spawned_at >= 0 && st.boss_in == 0);
	assert(spawned_at != st.hero && !rg_adjacent(spawned_at, st.hero));
	assert(st.cells[spawned_at].kind == RG_BOSS && st.cells[spawned_at].value == 6 + 3 * 1);

	// Walk up to the boss and beat it with a big blade.
	st.cells[spawned_at] = (rg_card_t){RG_EMPTY, 0};
	int next_to_boss = -1;
	for (int i = 0; i < RG_CELLS; i++) {
		if (i != st.hero && rg_adjacent(i, spawned_at) && i != spawned_at) next_to_boss = i;
	}
	st.cells[st.hero] = (rg_card_t){RG_GOLD, 1};
	st.hero = next_to_boss;
	st.cells[next_to_boss] = (rg_card_t){RG_EMPTY, 0};
	st.cells[spawned_at] = (rg_card_t){RG_BOSS, 9};
	st.weapon = 9;
	assert(rg_move(&st, spawned_at, &r) && r.boss_killed && st.floor == 2 && st.boss_in == RG_BOSS_EVERY);
	assert(rg_choice_pending(&st) && st.offer[0] != st.offer[1]);

	// No step while the choice is open.
	int target = any_adjacent(&st);
	assert(!rg_move(&st, target, &r));
	int chosen = st.offer[1];
	assert(rg_choose_relic(&st, 1) && !rg_choice_pending(&st) && st.relics[chosen] == 1);
	assert(rg_move(&st, target, &r) || st.dead);
}

static void test_death(void) {
	rg_state_t st;
	rg_new_run(&st, 7);
	int target = any_adjacent(&st);
	st.hp = 2;
	st.cells[target] = (rg_card_t){RG_MONSTER, 9};
	rg_result_t r;
	assert(rg_move(&st, target, &r) && r.died && st.dead && st.hp == 0 && !r.moved);
	assert(!rg_move(&st, any_adjacent(&st), &r));
}

static void test_checkpoint(void) {
	rg_state_t st, back;
	rg_new_run(&st, 0xDEADBEEF);
	st.relics[RELIC_MIDAS] = 3;
	st.gold = 123;
	st.score = 456;
	char hero[128], board[128];
	assert(rg_format(&st, hero, sizeof(hero), board, sizeof(board)));
	assert(strlen(hero) < 127 && strlen(board) < 127);
	assert(rg_parse(&back, hero, board));
	assert(memcmp(back.cells, st.cells, sizeof(st.cells)) == 0);
	assert(back.rng == st.rng && back.score == 456 && back.gold == 123 && back.relics[RELIC_MIDAS] == 3);

	// The same seed deals the same game: what the daily dungeon relies on.
	rg_state_t a, b;
	rg_new_run(&a, 2026334);
	rg_new_run(&b, 2026334);
	for (int i = 0; i < 30 && !a.dead; i++) {
		int t = any_adjacent(&a);
		if (rg_choice_pending(&a)) rg_choose_relic(&a, 0), rg_choose_relic(&b, 0);
		rg_move(&a, t, NULL);
		rg_move(&b, t, NULL);
	}
	assert(memcmp(&a, &b, sizeof(a)) == 0);

	// Damaged or hand-edited saves are refused rather than half-loaded.
	char bad[128];
	assert(!rg_parse(&back, "v2:1,0,10,10,0,0,0,0,12,9,1,000000,-1,-1", board));
	assert(!rg_parse(&back, hero, "v1:E00"));
	snprintf(bad, sizeof(bad), "%s", board);
	bad[3 + st.hero * 3] = 'M'; // a card under the hero
	assert(!rg_parse(&back, hero, bad));
	snprintf(bad, sizeof(bad), "%s", hero);
	char *hp = strchr(bad + 3, ',');
	hp = strchr(hp + 1, ',');
	hp[1] = '0'; // hp 0 (or 00..): a dead hero is not a run to resume
	assert(!rg_parse(&back, bad, board) || back.hp > 0);
}

int main(void) {
	test_new_run();
	test_adjacency_and_combat();
	test_boss_cycle_and_relic_choice();
	test_death();
	test_checkpoint();
	puts("Relic Grid moves, combat, boss cycle, relic choice and checkpoints passed.");
	return 0;
}
