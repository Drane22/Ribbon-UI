// Relic Grid: a turn-based 4 x 4 card crawler.
//
// The hero stands on one card of the grid. Tapping an orthogonally adjacent
// card (or swiping toward it) steps onto it and resolves it: monsters are
// fought, weapons / shields / potions / gold are taken, traps hurt, shrines
// grant a relic. The card the hero left is dealt a fresh one. Every
// RG_BOSS_EVERY turns a boss is placed on the grid; beating it clears the floor
// and offers a choice of two relics, which stack.
//
// Built from native LVGL cards with no framebuffer and no per-frame step: the
// shell's clock stays paused between turns, so the game costs nothing while it
// waits on the player -- it shares the one core with Hi-Res and DSD decoding.
//
// The rules (rg_*) are pure functions over rg_state_t and are unit-tested in
// tests/relicgrid_rules.c; everything below the UI marker only draws them.

#include "game_relicgrid.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "lvgl/lvgl.h"

#include "src/gui/arcade/arcade_shell.h"
#include "src/gui/fonts/fonts.h"
#include "src/gui/shell/icons.h"
#include "src/gui/shell/theme.h"
#include "src/system/core/config.h"
#include "src/system/core/lang.h"
#include "src/system/device/clock.h"

// ---------------------------------------------------------------------------
// Rules
// ---------------------------------------------------------------------------

#define RG_N 4
#define RG_CELLS (RG_N * RG_N)
#define RG_BOSS_EVERY 12
#define RG_START_HP 10
#define RG_STAT_MAX 9
#define RG_RELIC_STACK_MAX 3
#define RG_VALUE_MAX 99

typedef enum {
	RG_EMPTY = 0,
	RG_MONSTER,
	RG_WEAPON,
	RG_SHIELD,
	RG_POTION,
	RG_GOLD,
	RG_TRAP,
	RG_SHRINE,
	RG_BOSS,
	RG_KIND_COUNT,
} rg_kind_t;

typedef enum {
	RELIC_FANG = 0, // heal 1 per kill
	RELIC_PLATING,	// every hit deals 1 less
	RELIC_MIDAS,	// gold +1
	RELIC_THORNS,	// +1 attack that never wears
	RELIC_FLASK,	// potions +1
	RELIC_STRIDE,	// traps deal 2 less
	RELIC_COUNT,
} rg_relic_t;

typedef struct {
	uint8_t kind;
	uint8_t value;
} rg_card_t;

typedef struct {
	rg_card_t cells[RG_CELLS]; // the hero's own cell is RG_EMPTY
	int hero;
	int hp, max_hp, weapon, shield, gold, score, floor, turn;
	int boss_in; // turns until the next boss arrives; 0 while one is on the grid
	uint8_t relics[RELIC_COUNT];
	int offer[2]; // a relic choice waiting on the player, or -1
	uint32_t rng;
	bool dead;
} rg_state_t;

typedef struct {
	bool moved;
	int from, to;
	rg_kind_t kind;
	int value;
	int damage;	 // taken by the hero (after shield)
	int blocked; // absorbed by the shield
	int healed;
	int gold;
	int relic; // granted by a shrine, or -1
	bool killed, boss_killed, boss_spawned, died;
	int boss_cell;
} rg_result_t;

static const char KIND_CHARS[RG_KIND_COUNT + 1] = "EMWSPGTRB";

static uint32_t rg_rand(rg_state_t *st) {
	// xorshift32: deterministic for the daily seed, cheap, and its whole state
	// fits in the checkpoint.
	uint32_t x = st->rng ? st->rng : 0x9e3779b9u;
	x ^= x << 13;
	x ^= x >> 17;
	x ^= x << 5;
	st->rng = x;
	return x;
}

static int rg_range(rg_state_t *st, int lo, int hi) {
	if (hi <= lo) return lo;
	return lo + (int)(rg_rand(st) % (uint32_t)(hi - lo + 1));
}

static int rg_clamp(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

static int rg_relic_total(const rg_state_t *st) {
	int n = 0;
	for (int i = 0; i < RELIC_COUNT; i++) n += st->relics[i];
	return n;
}

static rg_card_t rg_deal(rg_state_t *st) {
	int f = st->floor;
	int roll = rg_range(st, 0, 99);
	rg_card_t c;
	if (roll < 34) {
		c.kind = RG_MONSTER;
		c.value = (uint8_t)rg_range(st, 1, 2 + f);
	} else if (roll < 46) {
		c.kind = RG_WEAPON;
		c.value = (uint8_t)rg_range(st, 2, 3 + f / 2);
	} else if (roll < 57) {
		c.kind = RG_SHIELD;
		c.value = (uint8_t)rg_range(st, 1, 3);
	} else if (roll < 70) {
		c.kind = RG_POTION;
		c.value = (uint8_t)rg_range(st, 2, 4);
	} else if (roll < 87) {
		c.kind = RG_GOLD;
		c.value = (uint8_t)rg_range(st, 1, 2 + f);
	} else if (roll < 95) {
		c.kind = RG_TRAP;
		c.value = (uint8_t)rg_clamp(rg_range(st, 1, 1 + f), 1, 6);
	} else if (rg_relic_total(st) < RELIC_COUNT * RG_RELIC_STACK_MAX) {
		c.kind = RG_SHRINE;
		c.value = 0;
	} else {
		c.kind = RG_GOLD; // every relic is at its cap: a shrine would be empty
		c.value = (uint8_t)rg_range(st, 2, 3 + f);
	}
	if (c.value > RG_VALUE_MAX) c.value = RG_VALUE_MAX;
	return c;
}

static bool rg_adjacent(int a, int b) {
	int ar = a / RG_N, ac = a % RG_N, br = b / RG_N, bc = b % RG_N;
	return (ar == br && abs(ac - bc) == 1) || (ac == bc && abs(ar - br) == 1);
}

static void rg_new_run(rg_state_t *st, uint32_t seed) {
	memset(st, 0, sizeof(*st));
	st->rng = seed ? seed : 1u;
	st->hp = st->max_hp = RG_START_HP;
	st->floor = 1;
	st->boss_in = RG_BOSS_EVERY;
	st->hero = 9; // second row from the bottom: within easy thumb reach
	st->offer[0] = st->offer[1] = -1;
	for (int i = 0; i < RG_CELLS; i++) {
		if (i != st->hero) st->cells[i] = rg_deal(st);
	}
	// The opening steps are never all monsters.
	for (int i = 0; i < RG_CELLS; i++) {
		if (rg_adjacent(i, st->hero) && st->cells[i].kind == RG_MONSTER && st->cells[i].value > 2) {
			st->cells[i] = (rg_card_t){RG_GOLD, 1};
		}
	}
}

static int rg_take_damage(rg_state_t *st, int dmg, int *blocked) {
	dmg -= st->relics[RELIC_PLATING];
	if (dmg <= 0) {
		if (blocked) *blocked = 0;
		return 0;
	}
	int b = dmg < st->shield ? dmg : st->shield;
	st->shield -= b;
	dmg -= b;
	st->hp -= dmg;
	if (blocked) *blocked = b;
	return dmg;
}

static void rg_offer_relics(rg_state_t *st) {
	int pool[RELIC_COUNT], n = 0;
	for (int i = 0; i < RELIC_COUNT; i++) {
		if (st->relics[i] < RG_RELIC_STACK_MAX) pool[n++] = i;
	}
	st->offer[0] = st->offer[1] = -1;
	if (n == 0) return;
	int a = rg_range(st, 0, n - 1);
	st->offer[0] = pool[a];
	if (n > 1) {
		int b = rg_range(st, 0, n - 2);
		if (b >= a) b++;
		st->offer[1] = pool[b];
	}
}

static bool rg_choice_pending(const rg_state_t *st) { return st->offer[0] >= 0; }

static bool rg_choose_relic(rg_state_t *st, int slot) {
	if (slot < 0 || slot > 1 || st->offer[slot] < 0) return false;
	int r = st->offer[slot];
	if (st->relics[r] < RG_RELIC_STACK_MAX) st->relics[r]++;
	st->offer[0] = st->offer[1] = -1;
	return true;
}

static bool rg_move(rg_state_t *st, int target, rg_result_t *out) {
	rg_result_t res = {.from = st->hero, .to = target, .relic = -1, .boss_cell = -1};
	if (st->dead || rg_choice_pending(st) || target < 0 || target >= RG_CELLS || !rg_adjacent(st->hero, target)) {
		if (out) *out = res;
		return false;
	}
	rg_card_t card = st->cells[target];
	res.kind = (rg_kind_t)card.kind;
	res.value = card.value;

	switch (card.kind) {
	case RG_MONSTER:
	case RG_BOSS: {
		int attack = st->weapon + st->relics[RELIC_THORNS];
		res.damage = rg_take_damage(st, card.value - attack, &res.blocked);
		if (st->weapon > 0) st->weapon--; // a blade wears with every fight
		if (st->hp > 0) {
			res.killed = true;
			st->score += card.kind == RG_BOSS ? card.value * 3 : card.value;
			int heal = st->relics[RELIC_FANG];
			if (card.kind == RG_BOSS) {
				res.boss_killed = true;
				st->floor++;
				st->boss_in = RG_BOSS_EVERY;
				st->score += 20 * st->floor;
				heal += 2;
				rg_offer_relics(st);
			}
			int before = st->hp;
			st->hp = rg_clamp(st->hp + heal, 0, st->max_hp);
			res.healed = st->hp - before;
		}
		break;
	}
	case RG_WEAPON:
		st->weapon = rg_clamp(card.value > st->weapon ? card.value : st->weapon + 1, 0, RG_STAT_MAX);
		break;
	case RG_SHIELD:
		st->shield = rg_clamp(st->shield + card.value, 0, RG_STAT_MAX);
		break;
	case RG_POTION: {
		int before = st->hp;
		st->hp = rg_clamp(st->hp + card.value + st->relics[RELIC_FLASK], 0, st->max_hp);
		res.healed = st->hp - before;
		break;
	}
	case RG_GOLD:
		res.gold = card.value + st->relics[RELIC_MIDAS];
		st->gold += res.gold;
		st->score += res.gold;
		break;
	case RG_TRAP:
		res.damage = rg_take_damage(st, card.value - 2 * st->relics[RELIC_STRIDE], &res.blocked);
		break;
	case RG_SHRINE: {
		int pool[RELIC_COUNT], n = 0;
		for (int i = 0; i < RELIC_COUNT; i++) {
			if (st->relics[i] < RG_RELIC_STACK_MAX) pool[n++] = i;
		}
		if (n > 0) {
			res.relic = pool[rg_range(st, 0, n - 1)];
			st->relics[res.relic]++;
		} else {
			st->gold += 5;
			st->score += 5;
			res.gold = 5;
		}
		break;
	}
	default:
		break;
	}

	if (st->hp <= 0) {
		st->hp = 0;
		st->dead = true;
		res.died = true;
		if (out) *out = res;
		return true;
	}

	res.moved = true;
	int from = st->hero;
	st->hero = target;
	st->cells[target] = (rg_card_t){RG_EMPTY, 0};
	st->cells[from] = rg_deal(st);
	st->turn++;

	// The step that beat a boss starts the next countdown; it does not use one up.
	if (!res.boss_killed && st->boss_in > 0 && --st->boss_in == 0) {
		// Somewhere not next to the hero, so its arrival is never a forced fight.
		int spots[RG_CELLS], n = 0;
		for (int i = 0; i < RG_CELLS; i++) {
			if (i != st->hero && !rg_adjacent(i, st->hero)) spots[n++] = i;
		}
		int cell = spots[rg_range(st, 0, n - 1)];
		st->cells[cell] = (rg_card_t){RG_BOSS, (uint8_t)rg_clamp(6 + 3 * st->floor, 1, RG_VALUE_MAX)};
		res.boss_spawned = true;
		res.boss_cell = cell;
	}
	if (out) *out = res;
	return true;
}

// Checkpoint: two config values, each well under CONFIG_VALUE_LEN (128).
//   hero  "v1:floor,turn,hp,max,weapon,shield,gold,score,boss_in,hero,rng,RRRRRR,o0,o1"
//   board "v1:" + 16 x "<kind char><2-digit value>"
static bool rg_format(const rg_state_t *st, char *hero, size_t hero_sz, char *board, size_t board_sz) {
	int n = snprintf(hero, hero_sz, "v1:%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%lu,%d%d%d%d%d%d,%d,%d", st->floor, st->turn,
					 st->hp, st->max_hp, st->weapon, st->shield, st->gold, st->score, st->boss_in, st->hero,
					 (unsigned long)st->rng, st->relics[0], st->relics[1], st->relics[2], st->relics[3],
					 st->relics[4], st->relics[5], st->offer[0], st->offer[1]);
	if (n <= 0 || (size_t)n >= hero_sz) return false;
	size_t pos = (size_t)snprintf(board, board_sz, "v1:");
	for (int i = 0; i < RG_CELLS; i++) {
		if (pos + 4 > board_sz) return false;
		int k = st->cells[i].kind < RG_KIND_COUNT ? st->cells[i].kind : 0;
		pos += (size_t)snprintf(board + pos, board_sz - pos, "%c%02d", KIND_CHARS[k], st->cells[i].value % 100);
	}
	return true;
}

static bool rg_parse(rg_state_t *st, const char *hero, const char *board) {
	if (!hero || !board || strncmp(hero, "v1:", 3) != 0 || strncmp(board, "v1:", 3) != 0) return false;
	if (strlen(board) != 3 + RG_CELLS * 3) return false;
	rg_state_t t;
	memset(&t, 0, sizeof(t));
	unsigned long rng = 0;
	char relics[8] = {0};
	int consumed = 0;
	if (sscanf(hero + 3, "%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%lu,%6[0-9],%d,%d%n", &t.floor, &t.turn, &t.hp, &t.max_hp,
			   &t.weapon, &t.shield, &t.gold, &t.score, &t.boss_in, &t.hero, &rng, relics, &t.offer[0], &t.offer[1],
			   &consumed) != 14 ||
		hero[3 + consumed] != '\0' || strlen(relics) != RELIC_COUNT) {
		return false;
	}
	if (t.floor < 1 || t.floor > 999 || t.turn < 0 || t.max_hp < 1 || t.max_hp > 30 || t.hp < 1 || t.hp > t.max_hp ||
		t.weapon < 0 || t.weapon > RG_STAT_MAX || t.shield < 0 || t.shield > RG_STAT_MAX || t.gold < 0 ||
		t.score < 0 || t.boss_in < 0 || t.boss_in > RG_BOSS_EVERY || t.hero < 0 || t.hero >= RG_CELLS ||
		rng == 0 || rng > 0xffffffffUL || t.offer[0] < -1 || t.offer[0] >= RELIC_COUNT || t.offer[1] < -1 ||
		t.offer[1] >= RELIC_COUNT) {
		return false;
	}
	t.rng = (uint32_t)rng;
	for (int i = 0; i < RELIC_COUNT; i++) {
		t.relics[i] = (uint8_t)(relics[i] - '0');
		if (t.relics[i] > RG_RELIC_STACK_MAX) return false;
	}
	bool boss_seen = false;
	const char *p = board + 3;
	for (int i = 0; i < RG_CELLS; i++, p += 3) {
		const char *k = strchr(KIND_CHARS, p[0]);
		if (!k || !*k || p[1] < '0' || p[1] > '9' || p[2] < '0' || p[2] > '9') return false;
		t.cells[i].kind = (uint8_t)(k - KIND_CHARS);
		t.cells[i].value = (uint8_t)((p[1] - '0') * 10 + (p[2] - '0'));
		if ((i == t.hero) != (t.cells[i].kind == RG_EMPTY)) return false;
		if (t.cells[i].kind == RG_BOSS) boss_seen = true;
	}
	// A boss is on the grid exactly when none is pending.
	if (boss_seen != (t.boss_in == 0)) return false;
	*st = t;
	return true;
}

// ---------------------------------------------------------------------------
// UI
// ---------------------------------------------------------------------------

#define BOARD_X 28
#define CELL 100
#define GAP 8
#define BOARD_W (RG_N * CELL + (RG_N - 1) * GAP)
#define SWIPE_PX 26
#define SLIDE_MS 120

typedef struct {
	lv_obj_t *box, *glyph, *value;
} rg_card_widget_t;

typedef struct {
	lv_obj_t *pill, *icon, *label;
} rg_stat_widget_t;

typedef struct {
	arcade_shell_t *shell;
	rg_state_t st;
	bool daily;
	bool config_dirty;
	int board_y;

	lv_obj_t *wallpaper, *board_box;
	rg_card_widget_t cells[RG_CELLS];
	rg_card_widget_t hero;
	lv_obj_t *float_lbl;
	rg_stat_widget_t stats[4]; // hp, weapon, shield, gold
	lv_obj_t *relic_row;
	rg_stat_widget_t relics[RELIC_COUNT];
	lv_obj_t *hint_lbl;

	lv_obj_t *choice_veil, *choice_card, *choice_title;
	lv_obj_t *choice_btn[2], *choice_icon[2], *choice_name[2], *choice_desc[2];

	lv_obj_t *mode_btn, *mode_lbl;

	bool tracking;
	int press_x, press_y;
} rg_ctx_t;

static rg_ctx_t g_rg;

static const char *const RELIC_NAME[RELIC_COUNT] = {"relic_fang",	"relic_plating", "relic_midas",
													 "relic_thorns", "relic_flask",	 "relic_stride"};
static const char *const RELIC_DESC[RELIC_COUNT] = {"relic_fang_desc",	 "relic_plating_desc", "relic_midas_desc",
													 "relic_thorns_desc", "relic_flask_desc",	"relic_stride_desc"};

static const lv_image_dsc_t *relic_icon(int r) {
	switch (r) {
	case RELIC_FANG: return &icon_relic_heart;
	case RELIC_PLATING: return &icon_relic_shield;
	case RELIC_MIDAS: return &icon_relic_coins;
	case RELIC_THORNS: return &icon_relic_spikes;
	case RELIC_FLASK: return &icon_relic_flask;
	default: return &icon_relic_wind;
	}
}

static const lv_image_dsc_t *kind_icon(rg_kind_t k) {
	switch (k) {
	case RG_MONSTER: return &icon_relic_skull;
	case RG_WEAPON: return &icon_relic_sword;
	case RG_SHIELD: return &icon_relic_shield;
	case RG_POTION: return &icon_relic_flask;
	case RG_GOLD: return &icon_relic_coins;
	case RG_TRAP: return &icon_relic_spikes;
	case RG_SHRINE: return &icon_relic_gem;
	case RG_BOSS: return &icon_relic_crown;
	default: return NULL;
	}
}

// Saturated jewel tones that hold white ink in both themes.
static lv_color_t kind_color(rg_kind_t k) {
	switch (k) {
	case RG_MONSTER: return lv_color_hex(0xB23A48);
	case RG_WEAPON: return lv_color_hex(0x3D6FB6);
	case RG_SHIELD: return lv_color_hex(0x23877F);
	case RG_POTION: return lv_color_hex(0x3E9A4F);
	case RG_GOLD: return lv_color_hex(0xC08A1E);
	case RG_TRAP: return lv_color_hex(0x5E5872);
	case RG_SHRINE: return lv_color_hex(0x7B4FC4);
	case RG_BOSS: return lv_color_hex(0x6E1424);
	default: return lv_color_hex(0x444444);
	}
}

static int cell_x(int i) { return (i % RG_N) * (CELL + GAP); }
static int cell_y(int i) { return (i / RG_N) * (CELL + GAP); }

static void style_card(rg_card_widget_t *w, rg_kind_t kind, int value) {
	lv_color_t bg = kind_color(kind);
	lv_obj_set_style_bg_color(w->box, bg, 0);
	lv_obj_set_style_bg_grad_color(w->box, lv_color_mix(bg, lv_color_black(), 200), 0);
	lv_obj_set_style_bg_grad_dir(w->box, LV_GRAD_DIR_VER, 0);
	lv_obj_set_style_border_color(w->box, kind == RG_BOSS ? lv_color_hex(0xF2C14E) : lv_color_mix(bg, lv_color_white(), 150), 0);
	lv_obj_set_style_border_width(w->box, kind == RG_BOSS ? 3 : 1, 0);
	const lv_image_dsc_t *icon = kind_icon(kind);
	if (icon) lv_image_set_src(w->glyph, icon);
	lv_obj_set_hidden(w->glyph, icon == NULL);
	char buf[8];
	if (kind == RG_SHRINE || value <= 0) buf[0] = '\0';
	else snprintf(buf, sizeof(buf), "%d", value);
	lv_label_set_text(w->value, buf);
}

static void style_hero(rg_ctx_t *ctx) {
	const theme_palette_t *pal = theme();
	lv_obj_set_style_bg_color(ctx->hero.box, pal->accent, 0);
	lv_obj_set_style_bg_grad_color(ctx->hero.box, lv_color_mix(pal->accent, lv_color_black(), 210), 0);
	lv_obj_set_style_bg_grad_dir(ctx->hero.box, LV_GRAD_DIR_VER, 0);
	lv_obj_set_style_border_color(ctx->hero.box, lv_color_white(), 0);
	lv_obj_set_style_border_width(ctx->hero.box, 2, 0);
	lv_obj_set_style_image_recolor(ctx->hero.glyph, pal->accent_ink, 0);
	lv_obj_set_style_text_color(ctx->hero.value, pal->accent_ink, 0);
	char buf[8];
	snprintf(buf, sizeof(buf), "%d", ctx->st.hp);
	lv_label_set_text(ctx->hero.value, buf);
}

static void refresh_stats(rg_ctx_t *ctx) {
	const rg_state_t *st = &ctx->st;
	char buf[24];
	snprintf(buf, sizeof(buf), "%d/%d", st->hp, st->max_hp);
	lv_label_set_text(ctx->stats[0].label, buf);
	int attack = st->weapon + st->relics[RELIC_THORNS];
	snprintf(buf, sizeof(buf), "%d", attack);
	lv_label_set_text(ctx->stats[1].label, buf);
	snprintf(buf, sizeof(buf), "%d", st->shield);
	lv_label_set_text(ctx->stats[2].label, buf);
	snprintf(buf, sizeof(buf), "%d", st->gold);
	lv_label_set_text(ctx->stats[3].label, buf);

	bool any = false;
	for (int r = 0; r < RELIC_COUNT; r++) {
		bool have = st->relics[r] > 0;
		lv_obj_set_hidden(ctx->relics[r].pill, !have);
		if (have) {
			snprintf(buf, sizeof(buf), "x%d", st->relics[r]);
			lv_label_set_text(ctx->relics[r].label, buf);
			any = true;
		}
	}
	lv_obj_set_hidden(ctx->hint_lbl, any);

	char sub[64], part[40];
	snprintf(sub, sizeof(sub), tr("relicgrid_floor"), st->floor);
	if (st->boss_in > 0) snprintf(part, sizeof(part), tr("relicgrid_boss_in"), st->boss_in);
	else snprintf(part, sizeof(part), "%s", tr("relicgrid_boss"));
	size_t len = strlen(sub);
	snprintf(sub + len, sizeof(sub) - len, "  ·  %s", part);
	arcade_shell_set_sub_hud(ctx->shell, sub);
	arcade_shell_set_score(ctx->shell, st->score);
}

static void sync_board(rg_ctx_t *ctx) {
	for (int i = 0; i < RG_CELLS; i++) {
		rg_card_widget_t *w = &ctx->cells[i];
		lv_anim_delete(w->box, NULL);
		lv_obj_set_style_transform_scale(w->box, 256, 0);
		lv_obj_set_style_opa(w->box, LV_OPA_COVER, 0);
		bool hero_here = i == ctx->st.hero;
		lv_obj_set_hidden(w->box, hero_here);
		if (!hero_here) style_card(w, (rg_kind_t)ctx->st.cells[i].kind, ctx->st.cells[i].value);
	}
	lv_anim_delete(ctx->hero.box, NULL);
	lv_obj_set_pos(ctx->hero.box, cell_x(ctx->st.hero), cell_y(ctx->st.hero));
	style_hero(ctx);
	refresh_stats(ctx);
}

static void apply_theme(rg_ctx_t *ctx) {
	const theme_palette_t *pal = theme();
	lv_image_set_src(ctx->wallpaper, pal->dark ? &ribbon_midnight : &ribbon_porcelain);
	lv_obj_set_style_bg_color(ctx->board_box, pal->surface, 0);
	lv_obj_set_style_border_color(ctx->board_box, pal->border, 0);
	lv_obj_set_style_bg_opa(ctx->board_box, pal->dark ? 200 : 225, 0);
	// The light accent is too pale on a white pill; the dark one reads well.
	lv_color_t glyph = pal->dark ? pal->accent : pal->text_secondary;
	for (int i = 0; i < 4; i++) {
		lv_obj_set_style_image_recolor(ctx->stats[i].icon, glyph, 0);
		lv_obj_set_style_text_color(ctx->stats[i].label, pal->text_primary, 0);
	}
	for (int r = 0; r < RELIC_COUNT; r++) {
		lv_obj_set_style_image_recolor(ctx->relics[r].icon, glyph, 0);
		lv_obj_set_style_text_color(ctx->relics[r].label, pal->text_primary, 0);
	}
	lv_obj_set_style_text_color(ctx->hint_lbl, pal->text_secondary, 0);
	lv_obj_set_style_bg_color(ctx->choice_card, pal->elevated, 0);
	lv_obj_set_style_border_color(ctx->choice_card, pal->border, 0);
	lv_obj_set_style_text_color(ctx->choice_title, pal->text_primary, 0);
	for (int i = 0; i < 2; i++) {
		lv_obj_set_style_bg_color(ctx->choice_btn[i], pal->surface, 0);
		lv_obj_set_style_bg_color(ctx->choice_btn[i], pal->surface_pressed, LV_STATE_PRESSED);
		lv_obj_set_style_border_color(ctx->choice_btn[i], pal->accent, 0);
		lv_obj_set_style_image_recolor(ctx->choice_icon[i], pal->accent, 0);
		lv_obj_set_style_text_color(ctx->choice_name[i], pal->text_primary, 0);
		lv_obj_set_style_text_color(ctx->choice_desc[i], pal->text_secondary, 0);
	}
	if (ctx->mode_btn) {
		lv_obj_set_style_bg_color(ctx->mode_btn, pal->elevated, 0);
		lv_obj_set_style_border_color(ctx->mode_btn, pal->border, 0);
		lv_obj_set_style_text_color(ctx->mode_lbl, pal->text_primary, 0);
	}
	style_hero(ctx);
}

// --- checkpoint ------------------------------------------------------------

static void save_run(rg_ctx_t *ctx) {
	if (ctx->daily || ctx->st.dead) return; // the daily dungeon is played in one sitting
	char hero[128], board[128];
	if (!rg_format(&ctx->st, hero, sizeof(hero), board, sizeof(board))) return;
	config_set("arcade", "relicgrid_hero", hero);
	config_set("arcade", "relicgrid_board", board);
	config_set_int("arcade", "relicgrid_saved", 1);
	ctx->config_dirty = true;
}

static void clear_run(rg_ctx_t *ctx) {
	if (config_get_int("arcade", "relicgrid_saved", 0) != 0) {
		config_set_int("arcade", "relicgrid_saved", 0);
		config_set("arcade", "relicgrid_hero", "");
		config_set("arcade", "relicgrid_board", "");
		ctx->config_dirty = true;
	}
}

static bool load_run(rg_state_t *st) {
	if (config_get_int("arcade", "relicgrid_saved", 0) == 0) return false;
	return rg_parse(st, config_get("arcade", "relicgrid_hero", ""), config_get("arcade", "relicgrid_board", ""));
}

bool game_relicgrid_has_saved(void) {
	rg_state_t st;
	return load_run(&st);
}

// --- feedback --------------------------------------------------------------

static void float_y_cb(void *obj, int32_t v) { lv_obj_set_y((lv_obj_t *)obj, v); }
static void float_opa_cb(void *obj, int32_t v) { lv_obj_set_style_opa((lv_obj_t *)obj, (lv_opa_t)v, 0); }

static void show_float(rg_ctx_t *ctx, const char *text, lv_color_t color) {
	lv_obj_t *l = ctx->float_lbl;
	lv_anim_delete(l, NULL);
	lv_label_set_text(l, text);
	lv_obj_set_style_text_color(l, color, 0);
	lv_obj_update_layout(l);
	int x = BOARD_X + cell_x(ctx->st.hero) + (CELL - lv_obj_get_width(l)) / 2;
	int y = ctx->board_y + cell_y(ctx->st.hero) + 6;
	lv_obj_set_pos(l, x, y);
	lv_obj_set_hidden(l, false);
	lv_anim_t a;
	lv_anim_init(&a);
	lv_anim_set_var(&a, l);
	lv_anim_set_exec_cb(&a, float_y_cb);
	lv_anim_set_values(&a, y, y - 34);
	lv_anim_set_duration(&a, 620);
	lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
	lv_anim_start(&a);
	lv_anim_set_exec_cb(&a, float_opa_cb);
	lv_anim_set_values(&a, LV_OPA_COVER, LV_OPA_TRANSP);
	lv_anim_set_delay(&a, 260);
	lv_anim_set_duration(&a, 360);
	lv_anim_start(&a);
}

static void anim_x_cb(void *obj, int32_t v) { lv_obj_set_x((lv_obj_t *)obj, v); }
static void anim_y_cb(void *obj, int32_t v) { lv_obj_set_y((lv_obj_t *)obj, v); }
static void anim_scale_cb(void *obj, int32_t v) { lv_obj_set_style_transform_scale((lv_obj_t *)obj, v, 0); }

static void slide_hero(rg_ctx_t *ctx, int from, int to) {
	lv_anim_t a;
	lv_anim_init(&a);
	lv_anim_set_var(&a, ctx->hero.box);
	lv_anim_set_duration(&a, SLIDE_MS);
	lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
	if (cell_x(from) != cell_x(to)) {
		lv_anim_set_exec_cb(&a, anim_x_cb);
		lv_anim_set_values(&a, cell_x(from), cell_x(to));
		lv_anim_start(&a);
	}
	if (cell_y(from) != cell_y(to)) {
		lv_anim_set_exec_cb(&a, anim_y_cb);
		lv_anim_set_values(&a, cell_y(from), cell_y(to));
		lv_anim_start(&a);
	}
}

static void pop_in(lv_obj_t *box, int delay) {
	lv_obj_set_style_transform_scale(box, 150, 0);
	lv_anim_t a;
	lv_anim_init(&a);
	lv_anim_set_var(&a, box);
	lv_anim_set_exec_cb(&a, anim_scale_cb);
	lv_anim_set_values(&a, 150, 256);
	lv_anim_set_delay(&a, delay);
	lv_anim_set_duration(&a, 170);
	lv_anim_set_path_cb(&a, lv_anim_path_overshoot);
	lv_anim_start(&a);
}

static void show_choice(rg_ctx_t *ctx) {
	bool open = rg_choice_pending(&ctx->st);
	lv_obj_set_hidden(ctx->choice_veil, !open);
	if (!open) return;
	for (int i = 0; i < 2; i++) {
		int r = ctx->st.offer[i];
		lv_obj_set_hidden(ctx->choice_btn[i], r < 0);
		if (r < 0) continue;
		lv_image_set_src(ctx->choice_icon[i], relic_icon(r));
		lv_label_set_text(ctx->choice_name[i], tr(RELIC_NAME[r]));
		lv_label_set_text(ctx->choice_desc[i], tr(RELIC_DESC[r]));
	}
}

static void end_run(rg_ctx_t *ctx) {
	clear_run(ctx);
	char summary[64];
	snprintf(summary, sizeof(summary), tr("relicgrid_summary"), ctx->st.floor, ctx->st.gold);
	arcade_shell_set_end_summary(ctx->shell, summary);
	arcade_shell_trigger_game_over(ctx->shell, 520);
}

static void do_move(rg_ctx_t *ctx, int target) {
	if (arcade_shell_state(ctx->shell) != ARCADE_ST_PLAYING) return;
	rg_result_t res;
	if (!rg_move(&ctx->st, target, &res)) {
		if (!ctx->st.dead && !rg_choice_pending(&ctx->st)) arcade_sfx_play(ARCADE_SFX_MISS);
		return;
	}
	const theme_palette_t *pal = theme();
	char buf[24];

	if (res.died) {
		arcade_sfx_play(ARCADE_SFX_SMASH);
		style_hero(ctx);
		refresh_stats(ctx);
		show_float(ctx, "0", lv_color_hex(0xFF6B6B));
		end_run(ctx);
		return;
	}

	// The card stepped onto is gone; the hero slides over its place, and the
	// cell left behind is dealt a new card.
	lv_obj_set_hidden(ctx->cells[res.to].box, true);
	rg_card_widget_t *fresh = &ctx->cells[res.from];
	style_card(fresh, (rg_kind_t)ctx->st.cells[res.from].kind, ctx->st.cells[res.from].value);
	lv_obj_set_hidden(fresh->box, false);
	pop_in(fresh->box, SLIDE_MS / 2);
	slide_hero(ctx, res.from, res.to);

	if (res.boss_spawned) {
		rg_card_widget_t *b = &ctx->cells[res.boss_cell];
		style_card(b, RG_BOSS, ctx->st.cells[res.boss_cell].value);
		lv_obj_set_hidden(b->box, false);
		pop_in(b->box, SLIDE_MS);
		arcade_shell_show_callout(ctx->shell, tr("relicgrid_boss"), lv_color_hex(0xF2C14E));
	}

	switch (res.kind) {
	case RG_MONSTER:
	case RG_BOSS:
		arcade_sfx_play_pitch(res.boss_killed ? ARCADE_SFX_WIN : ARCADE_SFX_SMASH, LV_MIN(10, res.value));
		if (res.damage > 0) {
			snprintf(buf, sizeof(buf), "-%d", res.damage);
			show_float(ctx, buf, lv_color_hex(0xFF6B6B));
		} else if (res.healed > 0) {
			snprintf(buf, sizeof(buf), "+%d", res.healed);
			show_float(ctx, buf, lv_color_hex(0x7BE495));
		}
		break;
	case RG_TRAP:
		arcade_sfx_play(ARCADE_SFX_MISS);
		snprintf(buf, sizeof(buf), "-%d", res.damage);
		show_float(ctx, buf, lv_color_hex(0xFF6B6B));
		break;
	case RG_POTION:
		arcade_sfx_play(ARCADE_SFX_POWERUP);
		snprintf(buf, sizeof(buf), "+%d", res.healed);
		show_float(ctx, buf, lv_color_hex(0x7BE495));
		break;
	case RG_GOLD:
		arcade_sfx_play_pitch(ARCADE_SFX_POP, LV_MIN(10, res.gold));
		snprintf(buf, sizeof(buf), "+%d", res.gold);
		show_float(ctx, buf, lv_color_hex(0xF2C14E));
		break;
	case RG_SHRINE:
		arcade_sfx_play(ARCADE_SFX_COMBO);
		if (res.relic >= 0) arcade_shell_show_callout(ctx->shell, tr(RELIC_NAME[res.relic]), pal->accent);
		break;
	default:
		arcade_sfx_play(ARCADE_SFX_SLIDE);
		break;
	}
	if (res.boss_killed) {
		snprintf(buf, sizeof(buf), tr("relicgrid_floor"), ctx->st.floor);
		arcade_shell_show_callout(ctx->shell, buf, lv_color_hex(0xF2C14E));
	}
	style_hero(ctx);
	refresh_stats(ctx);
	show_choice(ctx);
	save_run(ctx);
}

static void choice_cb(lv_event_t *e) {
	rg_ctx_t *ctx = &g_rg;
	int slot = (int)(intptr_t)lv_event_get_user_data(e);
	if (arcade_shell_state(ctx->shell) != ARCADE_ST_PLAYING) return;
	int r = ctx->st.offer[slot];
	if (!rg_choose_relic(&ctx->st, slot)) return;
	arcade_sfx_play(ARCADE_SFX_POWERUP);
	arcade_shell_show_callout(ctx->shell, tr(RELIC_NAME[r]), theme()->accent);
	refresh_stats(ctx);
	show_choice(ctx);
	save_run(ctx);
}

// --- modes -----------------------------------------------------------------

static unsigned local_day_id(void) {
	time_t now = time(NULL);
	struct tm t;
	localtime_r(&now, &t);
	return (unsigned)((t.tm_year + 1900) * 1000 + t.tm_yday + 1);
}

static void refresh_mode_pill(rg_ctx_t *ctx) {
	if (ctx->mode_lbl) lv_label_set_text(ctx->mode_lbl, tr(ctx->daily ? "arcade_daily" : "arcade_endless"));
}

static void set_mode(rg_ctx_t *ctx, bool daily) {
	ctx->daily = daily;
	arcade_shell_set_score_id(ctx->shell, daily ? "relicgrid_daily" : "relicgrid");
	refresh_mode_pill(ctx);
}

static void mode_pill_cb(lv_event_t *e) {
	(void)e;
	rg_ctx_t *ctx = &g_rg;
	if (!ctx->daily && !clock_is_set()) {
		// The daily dungeon is the same for everyone on a given day: without a
		// date there is no "today" to seed it from.
		arcade_sfx_play(ARCADE_SFX_MISS);
		return;
	}
	arcade_sfx_play(ARCADE_SFX_TAP);
	set_mode(ctx, !ctx->daily);
}

// --- shell callbacks -------------------------------------------------------

static void showcase(rg_ctx_t *ctx) {
	rg_new_run(&ctx->st, 0x51ED2701u);
	ctx->st.cells[5] = (rg_card_t){RG_BOSS, 9};
	ctx->st.cells[10] = (rg_card_t){RG_SHRINE, 0};
	sync_board(ctx);
	lv_obj_set_hidden(ctx->choice_veil, true);
}

static void rg_on_enter(arcade_shell_t *s, void *arg) {
	rg_ctx_t *ctx = arg;
	ctx->tracking = false;
	set_mode(ctx, false);
	(void)s;
	showcase(ctx);
	apply_theme(ctx);
}

static void rg_on_exit(arcade_shell_t *s, void *arg) {
	(void)s;
	rg_ctx_t *ctx = arg;
	lv_anim_delete(ctx->hero.box, NULL);
	lv_anim_delete(ctx->float_lbl, NULL);
	if (ctx->config_dirty) {
		config_save();
		ctx->config_dirty = false;
	}
}

static void rg_on_start(arcade_shell_t *s, void *arg) {
	(void)s;
	rg_ctx_t *ctx = arg;
	uint32_t seed;
	if (ctx->daily) {
		unsigned d = local_day_id();
		seed = d * 2654435761u ^ 0xA5C3u;
	} else {
		clear_run(ctx);
		seed = arcade_rng_seed();
	}
	rg_new_run(&ctx->st, seed);
	ctx->tracking = false;
	lv_obj_set_hidden(ctx->float_lbl, true);
	sync_board(ctx);
	show_choice(ctx);
	save_run(ctx);
}

static bool rg_has_saved(const void *arg) {
	const rg_ctx_t *ctx = arg;
	return !ctx->daily && game_relicgrid_has_saved();
}

static void rg_resume_saved(arcade_shell_t *s, void *arg) {
	rg_ctx_t *ctx = arg;
	if (!load_run(&ctx->st)) {
		rg_on_start(s, arg);
		return;
	}
	ctx->tracking = false;
	lv_obj_set_hidden(ctx->float_lbl, true);
	arcade_shell_restore_score(s, ctx->st.score);
	sync_board(ctx);
	show_choice(ctx);
}

static int cell_at(rg_ctx_t *ctx, int x, int y) {
	int bx = x - BOARD_X, by = y - ctx->board_y;
	if (bx < 0 || by < 0 || bx >= BOARD_W || by >= BOARD_W) return -1;
	int c = bx / (CELL + GAP), r = by / (CELL + GAP);
	return r * RG_N + c;
}

static int neighbour(int cell, int dx, int dy) {
	int r = cell / RG_N, c = cell % RG_N;
	if (abs(dx) >= abs(dy)) c += dx > 0 ? 1 : -1;
	else r += dy > 0 ? 1 : -1;
	if (r < 0 || r >= RG_N || c < 0 || c >= RG_N) return -1;
	return r * RG_N + c;
}

static void rg_on_touch(arcade_shell_t *s, void *arg, bool pressed, int x, int y) {
	(void)s;
	rg_ctx_t *ctx = arg;
	if (pressed) {
		ctx->tracking = true;
		ctx->press_x = x;
		ctx->press_y = y;
		return;
	}
	if (!ctx->tracking) return;
	ctx->tracking = false;
	if (rg_choice_pending(&ctx->st)) return;
	int dx = x - ctx->press_x, dy = y - ctx->press_y;
	if (abs(dx) >= SWIPE_PX || abs(dy) >= SWIPE_PX) {
		// A flick anywhere on screen steps that way: playable with one thumb
		// low on the glass, without reaching for the top row.
		int t = neighbour(ctx->st.hero, dx, dy);
		if (t >= 0) do_move(ctx, t);
		else arcade_sfx_play(ARCADE_SFX_MISS);
		return;
	}
	int cell = cell_at(ctx, x, y);
	if (cell >= 0 && cell != ctx->st.hero) do_move(ctx, cell);
}

static void rg_on_cancel(arcade_shell_t *s, void *arg) {
	(void)s;
	((rg_ctx_t *)arg)->tracking = false;
}

static void rg_on_theme(arcade_shell_t *s, void *arg) {
	(void)s;
	rg_ctx_t *ctx = arg;
	apply_theme(ctx);
}

static const arcade_game_ops_t RG_OPS = {
	.id = "relicgrid",
	.title_tag = "game_relicgrid",
	.subtitle_tag = "game_relicgrid_desc",
	.hint_tag = "game_relicgrid_hint",
	.icon = &icon_atelier_relicgrid,
	.target_fps = 30,
	.use_framebuffer = false,
	.on_enter = rg_on_enter,
	.on_exit = rg_on_exit,
	.on_start = rg_on_start,
	.has_saved_run = rg_has_saved,
	.on_resume_saved = rg_resume_saved,
	.on_touch = rg_on_touch,
	.on_cancel = rg_on_cancel,
	.on_theme_changed = rg_on_theme,
};

// --- widgets ---------------------------------------------------------------

static void make_card(lv_obj_t *parent, rg_card_widget_t *w) {
	w->box = lv_obj_create(parent);
	lv_obj_remove_style_all(w->box);
	lv_obj_set_size(w->box, CELL, CELL);
	lv_obj_set_style_bg_opa(w->box, LV_OPA_COVER, 0);
	lv_obj_set_style_radius(w->box, 16, 0);
	lv_obj_set_style_transform_pivot_x(w->box, CELL / 2, 0);
	lv_obj_set_style_transform_pivot_y(w->box, CELL / 2, 0);
	lv_obj_set_scrollable(w->box, false);
	lv_obj_set_clickable(w->box, false);

	w->glyph = lv_image_create(w->box);
	lv_obj_align(w->glyph, LV_ALIGN_TOP_MID, 0, 14);
	lv_obj_set_style_image_recolor_opa(w->glyph, LV_OPA_COVER, 0);
	lv_obj_set_style_image_recolor(w->glyph, lv_color_white(), 0);

	w->value = lv_label_create(w->box);
	lv_obj_set_style_text_font(w->value, &font_ui_28_bold, 0);
	lv_obj_set_style_text_color(w->value, lv_color_white(), 0);
	lv_obj_align(w->value, LV_ALIGN_BOTTOM_MID, 0, -8);
}

static void make_stat(lv_obj_t *parent, rg_stat_widget_t *w, const lv_image_dsc_t *icon, int width, int h) {
	w->pill = lv_obj_create(parent);
	lv_obj_remove_style_all(w->pill);
	lv_obj_add_style(w->pill, &theme_style_card, 0);
	lv_obj_set_size(w->pill, width, h);
	lv_obj_set_style_radius(w->pill, h / 2, 0);
	lv_obj_set_style_pad_hor(w->pill, 10, 0);
	lv_obj_set_style_pad_column(w->pill, 6, 0);
	lv_obj_set_flex_flow(w->pill, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(w->pill, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_scrollable(w->pill, false);
	lv_obj_set_clickable(w->pill, false);
	w->icon = lv_image_create(w->pill);
	lv_image_set_src(w->icon, icon);
	lv_image_set_scale(w->icon, h >= 38 ? 200 : 170);
	lv_obj_set_style_image_recolor_opa(w->icon, LV_OPA_COVER, 0);
	w->label = lv_label_create(w->pill);
	lv_obj_set_style_text_font(w->label, h >= 38 ? &font_ui_20_bold : &font_ui_16, 0);
}

static void build_widgets(rg_ctx_t *ctx) {
	int h = arcade_shell_height(ctx->shell);
	bool short_panel = h < 760; // R3 Pro II, 480 x 720
	ctx->board_y = short_panel ? 182 : 204;
	int stats_y = ctx->board_y - 54;

	lv_obj_t *root = arcade_shell_content(ctx->shell);
	ctx->wallpaper = lv_image_create(root);
	lv_obj_set_size(ctx->wallpaper, lv_pct(100), lv_pct(100));
	lv_image_set_inner_align(ctx->wallpaper, LV_IMAGE_ALIGN_STRETCH);
	lv_obj_set_clickable(ctx->wallpaper, false);

	ctx->board_box = lv_obj_create(root);
	lv_obj_remove_style_all(ctx->board_box);
	lv_obj_set_pos(ctx->board_box, BOARD_X - 8, ctx->board_y - 8);
	lv_obj_set_size(ctx->board_box, BOARD_W + 16, BOARD_W + 16);
	lv_obj_set_style_bg_opa(ctx->board_box, LV_OPA_COVER, 0);
	lv_obj_set_style_radius(ctx->board_box, 22, 0);
	lv_obj_set_style_border_width(ctx->board_box, 1, 0);
	lv_obj_set_style_pad_all(ctx->board_box, 8, 0);
	lv_obj_set_scrollable(ctx->board_box, false);
	lv_obj_set_clickable(ctx->board_box, false);

	for (int i = 0; i < RG_CELLS; i++) {
		make_card(ctx->board_box, &ctx->cells[i]);
		lv_obj_set_pos(ctx->cells[i].box, cell_x(i), cell_y(i));
	}
	make_card(ctx->board_box, &ctx->hero);
	lv_image_set_src(ctx->hero.glyph, &icon_relic_heart);

	ctx->float_lbl = lv_label_create(root);
	lv_obj_set_style_text_font(ctx->float_lbl, &font_ui_28_bold, 0);
	lv_obj_set_hidden(ctx->float_lbl, true);
	lv_obj_set_clickable(ctx->float_lbl, false);

	lv_obj_t *hud = arcade_shell_hud(ctx->shell);
	static const lv_image_dsc_t *const STAT_ICONS[4] = {&icon_relic_heart, &icon_relic_sword, &icon_relic_shield,
														&icon_relic_coins};
	int pill_w = (BOARD_W - 3 * 8) / 4;
	for (int i = 0; i < 4; i++) {
		make_stat(hud, &ctx->stats[i], STAT_ICONS[i], pill_w, 40);
		lv_obj_set_pos(ctx->stats[i].pill, BOARD_X + i * (pill_w + 8), stats_y);
	}

	ctx->relic_row = lv_obj_create(root);
	lv_obj_remove_style_all(ctx->relic_row);
	lv_obj_set_pos(ctx->relic_row, BOARD_X, ctx->board_y + BOARD_W + (short_panel ? 16 : 24));
	lv_obj_set_size(ctx->relic_row, BOARD_W, 34);
	lv_obj_set_flex_flow(ctx->relic_row, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(ctx->relic_row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_pad_column(ctx->relic_row, 6, 0);
	lv_obj_set_scrollable(ctx->relic_row, false);
	lv_obj_set_clickable(ctx->relic_row, false);
	for (int r = 0; r < RELIC_COUNT; r++) {
		make_stat(ctx->relic_row, &ctx->relics[r], relic_icon(r), 64, 32);
		lv_obj_set_hidden(ctx->relics[r].pill, true);
	}

	ctx->hint_lbl = lv_label_create(root);
	lv_label_set_text(ctx->hint_lbl, tr("game_relicgrid_hint"));
	lv_obj_set_style_text_font(ctx->hint_lbl, &font_ui_14, 0);
	lv_obj_set_style_text_align(ctx->hint_lbl, LV_TEXT_ALIGN_CENTER, 0);
	lv_label_set_long_mode(ctx->hint_lbl, LV_LABEL_LONG_WRAP);
	lv_obj_set_width(ctx->hint_lbl, BOARD_W);
	lv_obj_set_pos(ctx->hint_lbl, BOARD_X, ctx->board_y + BOARD_W + (short_panel ? 14 : 22));
	lv_obj_set_clickable(ctx->hint_lbl, false);

	// Relic choice: a veil over the board with two large buttons, low enough on
	// the glass to reach with a thumb.
	// On the screen, directly above the HUD and touch layer (so its buttons get
	// the taps) but below the shell's own pause / title / game-over cards.
	ctx->choice_veil = lv_obj_create(arcade_shell_screen(ctx->shell));
	lv_obj_move_to_index(ctx->choice_veil, (int32_t)lv_obj_get_index(hud) + 1);
	lv_obj_remove_style_all(ctx->choice_veil);
	lv_obj_set_size(ctx->choice_veil, lv_pct(100), lv_pct(100));
	lv_obj_set_style_bg_color(ctx->choice_veil, lv_color_black(), 0);
	lv_obj_set_style_bg_opa(ctx->choice_veil, LV_OPA_50, 0);
	lv_obj_set_clickable(ctx->choice_veil, true);
	lv_obj_set_event_bubble(ctx->choice_veil, false);
	lv_obj_set_hidden(ctx->choice_veil, true);

	ctx->choice_card = lv_obj_create(ctx->choice_veil);
	lv_obj_remove_style_all(ctx->choice_card);
	lv_obj_set_size(ctx->choice_card, BOARD_W, LV_SIZE_CONTENT);
	lv_obj_align(ctx->choice_card, LV_ALIGN_BOTTOM_MID, 0, short_panel ? -40 : -64);
	lv_obj_set_style_bg_opa(ctx->choice_card, LV_OPA_COVER, 0);
	lv_obj_set_style_radius(ctx->choice_card, 24, 0);
	lv_obj_set_style_border_width(ctx->choice_card, 1, 0);
	lv_obj_set_style_pad_all(ctx->choice_card, 18, 0);
	lv_obj_set_style_pad_row(ctx->choice_card, 12, 0);
	lv_obj_set_flex_flow(ctx->choice_card, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_scrollable(ctx->choice_card, false);

	ctx->choice_title = lv_label_create(ctx->choice_card);
	lv_label_set_text(ctx->choice_title, tr("relicgrid_choose"));
	lv_obj_set_style_text_font(ctx->choice_title, &font_ui_22_bold, 0);

	for (int i = 0; i < 2; i++) {
		lv_obj_t *btn = ctx->choice_btn[i] = lv_btn_create(ctx->choice_card);
		lv_obj_set_size(btn, lv_pct(100), 86);
		lv_obj_set_style_radius(btn, 18, 0);
		lv_obj_set_style_border_width(btn, 1, 0);
		lv_obj_set_style_shadow_width(btn, 0, 0);
		lv_obj_set_style_pad_hor(btn, 16, 0);
		lv_obj_set_event_bubble(btn, false);
		lv_obj_add_event_cb(btn, choice_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
		ctx->choice_icon[i] = lv_image_create(btn);
		lv_obj_align(ctx->choice_icon[i], LV_ALIGN_LEFT_MID, 0, 0);
		lv_obj_set_style_image_recolor_opa(ctx->choice_icon[i], LV_OPA_COVER, 0);
		ctx->choice_name[i] = lv_label_create(btn);
		lv_obj_set_style_text_font(ctx->choice_name[i], &font_ui_20_bold, 0);
		lv_obj_align(ctx->choice_name[i], LV_ALIGN_TOP_LEFT, 50, 12);
		ctx->choice_desc[i] = lv_label_create(btn);
		lv_obj_set_style_text_font(ctx->choice_desc[i], &font_ui_14, 0);
		lv_label_set_long_mode(ctx->choice_desc[i], LV_LABEL_LONG_WRAP);
		lv_obj_set_width(ctx->choice_desc[i], BOARD_W - 36 - 32 - 50);
		lv_obj_align(ctx->choice_desc[i], LV_ALIGN_TOP_LEFT, 50, 42);
	}

	lv_obj_t *extra = arcade_shell_title_extra(ctx->shell);
	if (extra) {
		ctx->mode_btn = lv_btn_create(extra);
		lv_obj_set_size(ctx->mode_btn, LV_SIZE_CONTENT, 34);
		lv_obj_set_style_radius(ctx->mode_btn, 17, 0);
		lv_obj_set_style_border_width(ctx->mode_btn, 1, 0);
		lv_obj_set_style_pad_hor(ctx->mode_btn, 16, 0);
		lv_obj_set_style_shadow_width(ctx->mode_btn, 0, 0);
		lv_obj_set_ext_click_area(ctx->mode_btn, 6);
		lv_obj_set_event_bubble(ctx->mode_btn, false);
		lv_obj_add_event_cb(ctx->mode_btn, mode_pill_cb, LV_EVENT_CLICKED, NULL);
		ctx->mode_lbl = lv_label_create(ctx->mode_btn);
		lv_obj_set_style_text_font(ctx->mode_lbl, &font_ui_16, 0);
		lv_obj_center(ctx->mode_lbl);
		arcade_shell_set_title_extra_visible(ctx->shell, true);
	}
}

void game_relicgrid_open(gui_config_t *cfg) {
	if (!g_rg.shell) {
		g_rg.shell = arcade_shell_create(cfg, &RG_OPS, &g_rg);
		if (g_rg.shell) build_widgets(&g_rg);
	}
	if (g_rg.shell) arcade_shell_open(g_rg.shell);
}
