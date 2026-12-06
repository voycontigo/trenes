/* TRENES for Game Boy Advance.
   Mode 3 bitmap for the board and panel, affine sprites for the cursor, train and smoke. */
#include "game.h"
#include "assets.h"

/* ── libc bits the compiler may call ── */
void* memcpy(void* d, const void* s, unsigned n) { u8* a = d; const u8* b = s; while (n--) *a++ = *b++; return d; }
void* memset(void* d, int v, unsigned n) { u8* a = d; while (n--) *a++ = (u8)v; return d; }

/* ── Colours ── */
#define COL_PANEL   RGB15(31, 30, 27)
#define COL_INK     RGB15(5, 7, 10)
#define COL_MUTED   RGB15(12, 14, 17)
#define COL_BLUE    RGB15(5, 17, 28)
#define COL_YELLOW  RGB15(31, 26, 6)
#define COL_RED     RGB15(27, 6, 6)
#define COL_GREEN   RGB15(8, 24, 9)
#define COL_WHITE   RGB15(31, 31, 31)
#define COL_FRAME   RGB15(18, 22, 18)
#define COL_BG      RGB15(18, 26, 17)

/* ── Video helpers ── */
static inline void px(int x, int y, u16 c) { if ((unsigned)x < 240 && (unsigned)y < 160) VRAM[y * 240 + x] = c; }
static void rect(int x, int y, int w, int h, u16 c) {
  for (int j = y; j < y + h; j++) {
    if ((unsigned)j >= 160) continue;
    volatile u16* row = VRAM + j * 240;
    for (int i = x; i < x + w; i++) if ((unsigned)i < 240) row[i] = c;
  }
}
static void frame_rect(int x, int y, int w, int h, int t, u16 c) {
  rect(x, y, w, t, c); rect(x, y + h - t, w, t, c); rect(x, y, t, h, c); rect(x + w - t, y, t, h, c);
}
static void round_box(int x, int y, int w, int h, u16 fill, u16 border) {
  rect(x + 2, y, w - 4, h, border); rect(x, y + 2, w, h - 4, border);
  rect(x + 1, y + 1, w - 2, h - 2, border);
  rect(x + 2, y + 2, w - 4, h - 4, fill);
  rect(x + 3, y + 1, w - 6, 1, fill); rect(x + 3, y + h - 2, w - 6, 1, fill);
  rect(x + 1, y + 3, 1, h - 6, fill); rect(x + w - 2, y + 3, 1, h - 6, fill);
}
static void blit(const u16* src, int x, int y, int w, int h, int keyed) {
  for (int j = 0; j < h; j++) {
    volatile u16* row = VRAM + (y + j) * 240 + x;
    const u16* s = src + j * w;
    if (keyed) { for (int i = 0; i < w; i++) if (s[i] != 0x8000) row[i] = s[i]; }
    else for (int i = 0; i < w; i++) row[i] = s[i];
  }
}

/* ── Text (Latin-1 strings) ── */
static int text_w(const char* s) { int w = 0; while (*s) w += font_w[(u8)*s++]; return w; }
static void text(int x, int y, const char* s, u16 c) {
  for (; *s; s++) {
    u8 ch = (u8)*s;
    for (int j = 0; j < FONT_H; j++) {
      u16 bits = font_rows[ch][j];
      for (int i = 0; bits; i++, bits >>= 1) if (bits & 1) px(x + i, y + j, c);
    }
    x += font_w[ch];
  }
}
static void text_c(int cx, int y, const char* s, u16 c) { text(cx - text_w(s) / 2, y, s, c); }
static void text_big(int cx, int y, const char* s, u16 c, u16 shadow) {  /* 2x */
  int x = cx - text_w(s);
  for (; *s; s++) {
    u8 ch = (u8)*s;
    for (int j = 0; j < FONT_H; j++) {
      u16 bits = font_rows[ch][j];
      for (int i = 0; bits; i++, bits >>= 1) if (bits & 1) {
        rect(x + i * 2 + 1, y + j * 2 + 1, 2, 2, shadow);
        rect(x + i * 2, y + j * 2, 2, 2, c);
      }
    }
    x += font_w[ch] * 2;
  }
}

/* ── Input ── */
static u16 keys, prev_keys, rep_timer;
static u16 pressed, repeat;
static void read_keys(void) {
  prev_keys = keys;
  keys = ~REG_KEYINPUT & 0x3FF;
  pressed = keys & ~prev_keys;
  repeat = pressed;
  u16 dirs = keys & (KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT);
  if (dirs && (dirs == (prev_keys & 0xF0))) {
    if (++rep_timer > 14 && ((rep_timer - 14) % 4) == 0) repeat |= dirs;
  } else rep_timer = 0;
}
static void vsync(void) { while (REG_VCOUNT >= 160); while (REG_VCOUNT < 160); }

/* ── Sound (PSG) ── */
typedef struct { u16 freq; u8 frames; } Note;
static const Note* seq[2]; static int seq_len[2], seq_pos[2], seq_t[2];
static int chug_timer = 0, chugging = 0;
static u16 rate(int hz) { return (u16)(2048 - 131072 / hz); }
static void tone(int ch, int hz, int vol) {
  if (ch == 0) {
    REG_SOUND1CNT_L = 0;
    REG_SOUND1CNT_H = (vol << 12) | (2 << 6);
    REG_SOUND1CNT_X = hz ? (rate(hz) | 0x8000) : 0x8000;
  } else {
    REG_SOUND2CNT_L = (vol << 12) | (1 << 8) | (2 << 6);
    REG_SOUND2CNT_H = hz ? (rate(hz) | 0x8000) : 0x8000;
  }
}
static void play(int ch, const Note* n, int len) { seq[ch] = n; seq_len[ch] = len; seq_pos[ch] = 0; seq_t[ch] = 0; }
static void sound_tick(void) {
  for (int ch = 0; ch < 2; ch++) {
    if (!seq[ch]) continue;
    if (seq_t[ch] == 0) {
      if (seq_pos[ch] >= seq_len[ch]) { tone(ch, 0, 0); seq[ch] = 0; continue; }
      const Note* n = &seq[ch][seq_pos[ch]];
      tone(ch, n->freq, n->freq ? (ch == 0 ? 11 : 12) : 0);
      seq_t[ch] = n->frames;
      seq_pos[ch]++;
    }
    seq_t[ch]--;
  }
  if (chugging && ++chug_timer >= 11) {
    chug_timer = 0;
    REG_SOUND4CNT_L = (7 << 12) | (1 << 8);
    REG_SOUND4CNT_H = 0x8000 | (4 << 4) | 3;
  }
}
static const Note SFX_PLACE[] = { { 988, 3 }, { 1319, 4 } };
static const Note SFX_REMOVE[] = { { 660, 3 }, { 440, 4 } };
static const Note SFX_MOVE[] = { { 1568, 1 } };
static const Note SFX_ERROR[] = { { 220, 8 }, { 0, 2 }, { 196, 12 } };
static const Note SFX_WHISTLE[] = { { 880, 10 }, { 0, 3 }, { 988, 22 } };
static const Note SFX_WIN[] = { { 523, 7 }, { 659, 7 }, { 784, 7 }, { 1047, 18 }, { 0, 4 }, { 784, 6 }, { 1047, 24 } };
static const Note SFX_FAIL[] = { { 392, 10 }, { 330, 10 }, { 262, 22 } };
static const Note SFX_COAL[] = { { 1175, 3 }, { 1568, 5 } };
#define PLAY(ch, a) play(ch, a, sizeof(a) / sizeof(a[0]))

/* ── Sprites ── */
typedef struct { u16 a0, a1, a2, a3; } Obj;
static Obj oam[128];
static void oam_flush(void) { volatile u16* d = OAM; u16* s = (u16*)oam; for (int i = 0; i < 512; i++) d[i] = s[i]; }
static void obj_hide(int i) { oam[i].a0 = 0x0200; }
static void set_affine(int idx, int angle, int scale_q8) {  /* angle 0..255, scale 256 = 1x */
  s32 c = sin_lut[(angle + 64) & 255], s = sin_lut[angle & 255];
  s32 inv = (256 * 256) / scale_q8;                 /* 1/scale in Q8 */
  oam[idx * 4 + 0].a3 = (u16)(s16)((c * inv) >> 12);
  oam[idx * 4 + 1].a3 = (u16)(s16)((s * inv) >> 12);
  oam[idx * 4 + 2].a3 = (u16)(s16)((-s * inv) >> 12);
  oam[idx * 4 + 3].a3 = (u16)(s16)((c * inv) >> 12);
}
/* 16x16 affine sprite, double size; (x,y) is the centre on screen */
static void obj_affine(int i, int x, int y, int tile, int aff, int pal, int semi) {
  oam[i].a0 = (u16)(((y - 16) & 0xFF) | 0x0300 | (semi ? 0x0400 : 0));
  oam[i].a1 = (u16)(((x - 16) & 0x1FF) | (aff << 9) | (1 << 14));
  oam[i].a2 = (u16)(tile | (pal << 12));
}
enum { TILE_CURSOR = 512, TILE_LOCO = 512 + 64, TILE_WAGON_B = TILE_LOCO + 4, TILE_WAGON_G = TILE_LOCO + 8, TILE_PUFF = TILE_LOCO + 12 };
static void load_sprites(void) {
  for (int i = 0; i < 16; i++) OBJ_PAL[i] = spr_pal[i];
  const u16* src[4] = { spr_loco, spr_wagon_blue, spr_wagon_green, spr_puff };
  for (int k = 0; k < 4; k++)
    for (int i = 0; i < 64; i++) OBJ_VRAM[(64 + k * 4) * 16 + i] = src[k][i];
  OBJ_PAL[16 + 1] = COL_YELLOW; OBJ_PAL[16 + 2] = COL_INK;
}
/* Cursor: 64x64 sprite frame sized to the current cell */
static void build_cursor(int cs) {
  for (int i = 0; i < 64 * 16; i++) OBJ_VRAM[i] = 0;
  int w = cs + 4;
  for (int y = 0; y < w; y++) for (int x = 0; x < w; x++) {
    int edge = x < 3 || y < 3 || x >= w - 3 || y >= w - 3;
    if (!edge) continue;
    int outer = x == 0 || y == 0 || x == w - 1 || y == w - 1;
    int col = outer ? 2 : 1;
    int tile = (y >> 3) * 8 + (x >> 3);
    int off = tile * 16 + ((y & 7) * 8 + (x & 7)) / 4;
    int sh = ((x & 3)) * 4;
    OBJ_VRAM[off] = (OBJ_VRAM[off] & ~(0xF << sh)) | (col << sh);
  }
}

static const s8 DR4[4] = { -1, 0, 1, 0 }, DC4[4] = { 0, 1, 0, -1 };

/* ── Configurable buttons (saved to cartridge SRAM) ── */
enum { ACT_NEXT, ACT_PREV, ACT_REMOVE, ACT_PAUSE, ACT_COUNT };
static const u16 BTN[5] = { 0, KEY_B, KEY_L, KEY_R, KEY_SELECT };
static const char* const BTN_NAME[5] = { "Ninguno", "B", "L", "R", "SELECT" };
static const char* const ACT_NAME[ACT_COUNT] = { "Pieza siguiente", "Pieza anterior", "Quitar v\xED" "a", "Pausa" };
static const u8 BIND_DEFAULT[ACT_COUNT] = { 3, 2, 1, 4 };   /* R, L, B, SELECT */
static u8 bind[ACT_COUNT] = { 3, 2, 1, 4 };
#define SRAM ((volatile u8*)0x0E000000)
__attribute__((used)) static const char sram_tag[] __attribute__((aligned(4))) = "SRAM_V113";  /* lets emulators detect SRAM */
static int act_pressed(int a) { return bind[a] && (pressed & BTN[bind[a]]); }
static void save_bindings(void) {
  SRAM[0] = 'T'; SRAM[1] = 'R'; SRAM[2] = 'N'; SRAM[3] = 1;
  for (int i = 0; i < ACT_COUNT; i++) SRAM[4 + i] = bind[i];
}
static void load_bindings(void) {
  if (SRAM[0] != 'T' || SRAM[1] != 'R' || SRAM[2] != 'N' || SRAM[3] != 1) return;
  u8 b[ACT_COUNT], used = 0;
  for (int i = 0; i < ACT_COUNT; i++) {
    b[i] = SRAM[4 + i];
    if (b[i] > 4 || (b[i] && (used & (1 << b[i])))) return;   /* corrupt: keep defaults */
    if (b[i]) used |= 1 << b[i];
  }
  if (!b[ACT_PAUSE]) return;
  for (int i = 0; i < ACT_COUNT; i++) bind[i] = b[i];
}
/* Gives action `a` button option `opt`; the action that had it takes a's old button. */
static int set_binding(int a, int opt) {
  int old = bind[a];
  if (a == ACT_PAUSE && opt == 0) return 0;          /* pause always needs a button */
  for (int b = 0; b < ACT_COUNT; b++) {
    if (b == a || !opt || bind[b] != opt) continue;
    if (b == ACT_PAUSE && old == 0) return 0;
    bind[b] = old;
  }
  bind[a] = opt;
  return 1;
}

/* ── Game state ── */
enum { S_TITLE, S_PLAY, S_PAUSE, S_ANIM, S_RESULT, S_CONTROLS };
static int state, diff = DIFF_MEDIUM, size_idx = 4, menu_sel = 3, ctl_sel = 0;
static const u8 SIZES[8] = { 3, 4, 5, 6, 7, 8, 9, 10 };
static Board board;
static u8 placed[MAXN][MAXN];          /* what the player put down (track or empty) */
static u8 coal_taken[MAXN][MAXN];
static int cs, bx, by;                 /* cell size, board origin */
static const CellSet* set;
static const CellSet* icons;
static int cur_r, cur_c, piece = 0;
static int msg_timer = 0, frame = 0, fuel = INITIAL_FUEL, pause_sel = 0, result_ok = 0;
static const u8 PALETTE[6] = { C_BR, C_SH, C_BL, C_TR, C_SV, C_TL };   /* same layout as the app */

static const CellSet* find_set(int size) {
  for (int i = 0; i < CELL_SET_COUNT; i++) if (cell_sets[i].size == size) return &cell_sets[i];
  return &cell_sets[0];
}
static int art_for(int cell) {
  switch (cell) {
    case C_SV: return ART_STRAIGHT_V; case C_SH: return ART_STRAIGHT_H;
    case C_BR: return ART_CURVE_BR; case C_BL: return ART_CURVE_BL;
    case C_TR: return ART_CURVE_TR; case C_TL: return ART_CURVE_TL;
    case C_TH: return ART_TUNNEL_H; case C_TV: return ART_TUNNEL_V;
    case C_ROCK: return ART_ROCK; case C_START: return ART_STATION_START; case C_END: return ART_STATION_END;
  }
  return -1;
}
static int cell_at(int r, int c) { int p = placed[r][c]; return p ? p : board.cell[r][c]; }

static void draw_cell(int r, int c) {
  int cell = cell_at(r, c), a = art_for(cell);
  if (a < 0) a = ((r + c) & 1) ? ART_GRASS_B : ART_GRASS_A;
  int x = bx + c * cs, y = by + r * cs;
  blit(set->art[a], x, y, cs, cs, 0);
  if (board.diff == DIFF_HARD && board.coal[r][c] && !coal_taken[r][c]) blit(set->art[ART_COAL], x, y, cs, cs, 1);
}
static void draw_board(void) {
  rect(0, 0, 160, 160, COL_BG);
  frame_rect(bx - 2, by - 2, board.n * cs + 4, board.n * cs + 4, 2, COL_FRAME);
  for (int r = 0; r < board.n; r++) for (int c = 0; c < board.n; c++) draw_cell(r, c);
}

static const char* DIFF_NAME[3] = { "F\xE1" "cil", "Medio", "Dif\xED" "cil" };
static const char* DIFF_DESC[3] = { "Solo v\xED" "as", "Con t\xFA" "neles", "T\xFA" "neles + combustible" };
static const u16 DIFF_COL[3] = { COL_GREEN, COL_YELLOW, COL_RED };

static void draw_fuel(void) {
  if (board.diff != DIFF_HARD) return;
  rect(164, 17, 72, 9, COL_PANEL);
  round_box(166, 17, 70, 8, RGB15(26, 26, 26), COL_MUTED);
  int w = (fuel * 66) / INITIAL_FUEL;
  u16 c = fuel * 2 > INITIAL_FUEL ? COL_GREEN : fuel * 4 > INITIAL_FUEL ? COL_YELLOW : COL_RED;
  if (w > 0) rect(168, 19, w, 4, c);
}
static void draw_palette(void) {
  for (int i = 0; i < 6; i++) {
    int col = i % 3, row = i / 3;
    int x = 162 + col * 26, y = 30 + row * 30;
    int sel = i == piece;
    frame_rect(x - 2, y - 2, 26, 26, 2, sel ? COL_BLUE : RGB15(25, 24, 21));
    if (sel) frame_rect(x - 3, y - 3, 28, 28, 1, COL_BLUE);
    else frame_rect(x - 3, y - 3, 28, 28, 1, COL_PANEL);
    /* icon scaled from 26px art into 22px */
    const u16* art = icons->art[art_for(PALETTE[i])];
    for (int j = 0; j < 22; j++) for (int k = 0; k < 22; k++)
      px(x + k, y + j, art[(j * ICON_SIZE / 22) * ICON_SIZE + (k * ICON_SIZE / 22)]);
  }
}
static void draw_panel(void) {
  rect(160, 0, 80, 160, COL_PANEL);
  rect(160, 0, 1, 160, RGB15(24, 22, 18));
  char buf[8]; int n = board.n, k = 0;
  if (n >= 10) buf[k++] = '1', buf[k++] = '0'; else buf[k++] = '0' + n;
  buf[k++] = 'x';
  if (n >= 10) buf[k++] = '1', buf[k++] = '0'; else buf[k++] = '0' + n;
  buf[k] = 0;
  text(163, 1, DIFF_NAME[board.diff], COL_INK);
  text(238 - text_w(buf), 1, buf, COL_MUTED);
  draw_fuel();
  draw_palette();
  /* hints follow the configured buttons */
  const char* names[ACT_COUNT];
  for (int i = 0; i < ACT_COUNT; i++) names[i] = bind[i] == 4 ? "SEL" : BTN_NAME[bind[i]];
  char piece_keys[12]; int pk = 0;
  if (bind[ACT_PREV]) { const char* t = names[ACT_PREV]; while (*t) piece_keys[pk++] = *t++; }
  if (bind[ACT_PREV] && bind[ACT_NEXT]) piece_keys[pk++] = ' ';
  if (bind[ACT_NEXT]) { const char* t = names[ACT_NEXT]; while (*t) piece_keys[pk++] = *t++; }
  piece_keys[pk] = 0;
  const char* hk[4] = { "A", bind[ACT_REMOVE] ? names[ACT_REMOVE] : "A", piece_keys, bind[ACT_PAUSE] == 4 ? "SELECT" : names[ACT_PAUSE] };
  const char* hw[4] = { "poner", "quitar", "pieza", "men\xFA" };
  for (int i = 0; i < 4; i++) {
    if (i == 2 && !pk) continue;
    int y = 90 + i * 10;
    text(163, y, hk[i], COL_BLUE);
    text(238 - text_w(hw[i]), y, hw[i], COL_MUTED);
  }
  round_box(163, 132, 74, 24, COL_BLUE, RGB15(3, 12, 22));
  text_c(200, 133, "START", RGB15(20, 26, 31));
  text_c(200, 143, "\xA1" "Arranca!", COL_WHITE);
}

static void show_message(const char* s) {
  int w = text_w(s) + 12; if (w > 156) w = 156;
  int x = 80 - w / 2, y = 140;
  round_box(x, y, w, 18, COL_WHITE, COL_RED);
  text_c(80, y + 3, s, COL_INK);
  msg_timer = 150;
}

/* ── Train path geometry (units: 1/256 cell) ── */
static u8 path[MAXN * MAXN][2];
static int path_len, seg_len[MAXN * MAXN], seg_start[MAXN * MAXN], total_len, stop_idx;
static s8 seg_in[MAXN * MAXN], seg_out[MAXN * MAXN];   /* 0..3 = top,right,bottom,left, -1 = centre */
static int dir_to(int i, int j) {
  int dr = path[j][0] - path[i][0], dc = path[j][1] - path[i][1];
  for (int d = 0; d < 4; d++) if (DR4[d] == dr && DC4[d] == dc) return d;
  return -1;
}
static int iatan2(s32 dy, s32 dx) {  /* 0..255 */
  int best = 0; s32 bv = -0x7FFFFFFF;
  for (int a = 0; a < 256; a += 2) {
    s32 v = dx * sin_lut[(a + 64) & 255] + dy * sin_lut[a];
    if (v > bv) { bv = v; best = a; }
  }
  return best;
}
/* position (x,y) in 1/256 cell units within the whole board, for distance s along the path */
static void path_pos(int s, s32* ox, s32* oy) {
  if (s < 0) s = 0;
  if (s > total_len) s = total_len;
  int i = 0;
  while (i < path_len - 1 && s >= seg_start[i] + seg_len[i]) i++;
  int t = seg_len[i] ? ((s - seg_start[i]) << 8) / seg_len[i] : 0;
  s32 cx = path[i][1] * 256 + 128, cy = path[i][0] * 256 + 128;
  int din = seg_in[i], dout = seg_out[i];
  s32 ax = cx, ay = cy, ex = cx, ey = cy;
  if (din >= 0) { ax = cx + DC4[din] * 128; ay = cy + DR4[din] * 128; }
  if (dout >= 0) { ex = cx + DC4[dout] * 128; ey = cy + DR4[dout] * 128; }
  if (din < 0 || dout < 0 || ((din ^ dout) == 2)) {    /* straight or half cell */
    *ox = ax + ((ex - ax) * t >> 8); *oy = ay + ((ey - ay) * t >> 8);
    return;
  }
  s32 kx = cx + (DC4[din] + DC4[dout]) * 128, ky = cy + (DR4[din] + DR4[dout]) * 128;  /* corner */
  int a0 = iatan2(ay - ky, ax - kx), a1 = iatan2(ey - ky, ex - kx);
  int da = ((a1 - a0 + 128) & 255) - 128;
  int a = (a0 + (da * t >> 8)) & 255;
  *ox = kx + (sin_lut[(a + 64) & 255] * 128 >> 12);
  *oy = ky + (sin_lut[a] * 128 >> 12);
}
static void prepare_path(void) {
  int s = 0;
  for (int i = 0; i < path_len; i++) {
    seg_in[i] = i > 0 ? dir_to(i, i - 1) : -1;
    seg_out[i] = i < path_len - 1 ? dir_to(i, i + 1) : -1;
    int len;
    if (seg_in[i] < 0 || seg_out[i] < 0) len = 128;
    else if ((seg_in[i] ^ seg_out[i]) == 2) len = 256;
    else len = 201;
    seg_start[i] = s; seg_len[i] = len; s += len;
  }
  total_len = s;
}
static int cell_centre_s(int i) {
  if (i == 0) return 0;
  return seg_start[i] + (seg_in[i] < 0 || seg_out[i] < 0 ? (i == path_len - 1 ? seg_len[i] : 0) : seg_len[i] / 2);
}

/* ── Animation ── */
static int train_s, anim_passed, anim_done_timer, puff_t;
typedef struct { s32 x, y; int age; } Puff;
#define NPUFF 6
static Puff puffs[NPUFF];
static int in_tunnel_px(s32 x, s32 y) {   /* x,y in 1/256 cell */
  int c = x >> 8, r = y >> 8;
  if (r < 0 || c < 0 || r >= board.n || c >= board.n) return 0;
  int cell = cell_at(r, c);
  if (cell != C_TH && cell != C_TV) return 0;
  int fx = x & 255, fy = y & 255;
  return cell == C_TH ? (fx > 40 && fx < 216) : (fy > 40 && fy < 216);
}
static void place_car(int obj, int s, int tile) {
  s32 x, y, x1, y1, x2, y2;
  path_pos(s, &x, &y);
  path_pos(s - 12, &x1, &y1); path_pos(s + 12, &x2, &y2);
  int ang = iatan2(y2 - y1, x2 - x1);
  if (s < -40 || in_tunnel_px(x, y)) { obj_hide(obj); return; }
  set_affine(obj, ang, cs * 256 * 9 / (16 * 16));
  obj_affine(obj, bx + (x * cs >> 8), by + (y * cs >> 8), tile, obj, 0, 0);
}
static void start_anim(void) {
  prepare_path();
  /* fuel rules decide where the train stops */
  stop_idx = path_len - 1; result_ok = 1;
  if (board.diff == DIFF_HARD) {
    int f = INITIAL_FUEL;
    for (int i = 1; i < path_len; i++) {
      f--;
      if (board.coal[path[i][0]][path[i][1]]) { f += FUEL_PER_COAL; if (f > INITIAL_FUEL) f = INITIAL_FUEL; }
      if (f <= 0 && i < path_len - 1) { stop_idx = i; result_ok = 0; break; }
    }
  }
  for (int r = 0; r < MAXN; r++) for (int c = 0; c < MAXN; c++) coal_taken[r][c] = 0;
  fuel = INITIAL_FUEL; draw_fuel();
  train_s = 0; anim_passed = 0; anim_done_timer = 0; puff_t = 0;
  for (int i = 0; i < NPUFF; i++) puffs[i].age = -1;
  obj_hide(0);
  REG_BLDCNT = (1 << 10) | (1 << 6);          /* semi-transparent sprites over BG2 */
  REG_BLDALPHA = 9 | (9 << 8);
  PLAY(0, SFX_WHISTLE);
  chugging = 1;
  state = S_ANIM;
}
static void draw_result(void) {
  int x = 10, y = 40, w = 140, h = 76;
  round_box(x, y, w, h, COL_WHITE, result_ok ? COL_GREEN : COL_RED);
  if (result_ok) {
    text_c(80, y + 5, "\xA1" "El tren lleg\xF3!", COL_GREEN);
    text_c(80, y + 18, "\xA1" "Muy bien!", COL_MUTED);
  } else {
    text_c(80, y + 5, "\xA1" "Sin combustible!", COL_RED);
    text_c(80, y + 18, "Pasa por el carb\xF3n", COL_MUTED);
  }
  static const char* const K[3] = { "A", "B", "R" };
  static const char* const T[3] = { "Nuevo tablero", "Volver al tablero", "Ver otra vez" };
  for (int i = 0; i < 3; i++) {
    text(x + 14, y + 35 + i * 12, K[i], COL_BLUE);
    text(x + 26, y + 35 + i * 12, T[i], COL_INK);
  }
}
static void anim_tick(void) {
  int end_s = result_ok ? total_len : cell_centre_s(stop_idx);
  int speed = (keys & KEY_A) ? 14 : 6;
  if (train_s < end_s) {
    train_s += speed;
    if (train_s >= end_s) train_s = end_s;
    while (anim_passed + 1 <= stop_idx && train_s >= cell_centre_s(anim_passed + 1)) {
      anim_passed++;
      if (board.diff == DIFF_HARD) {
        fuel--;
        int r = path[anim_passed][0], c = path[anim_passed][1];
        if (board.coal[r][c]) {
          fuel += FUEL_PER_COAL; if (fuel > INITIAL_FUEL) fuel = INITIAL_FUEL;
          coal_taken[r][c] = 1; draw_cell(r, c); PLAY(1, SFX_COAL);
        }
        if (fuel < 0) fuel = 0;
        draw_fuel();
      }
    }
  } else if (anim_done_timer++ == 20) {
    chugging = 0;
    if (result_ok) PLAY(1, SFX_WIN); else PLAY(1, SFX_FAIL);
    draw_result();
    state = S_RESULT;
  }
  /* cars: loco + 2 wagons; spacing ~0.47 cell */
  place_car(1, train_s, TILE_LOCO);
  place_car(2, train_s - 120, TILE_WAGON_B);
  place_car(3, train_s - 236, TILE_WAGON_G);
  /* smoke */
  if (train_s < end_s && ++puff_t >= 9) {
    s32 x, y; path_pos(train_s + 30, &x, &y);
    if (!in_tunnel_px(x, y))
      for (int i = 0; i < NPUFF; i++) if (puffs[i].age < 0) { puffs[i].x = x; puffs[i].y = y; puffs[i].age = 0; break; }
    puff_t = 0;
  }
  for (int i = 0; i < NPUFF; i++) {
    int o = 4 + i;
    if (puffs[i].age < 0) { obj_hide(o); continue; }
    int a = puffs[i].age++;
    if (a > 42) { puffs[i].age = -1; obj_hide(o); continue; }
    int scale = (cs * 256 / 32) * (60 + a * 2) / 100;
    if (scale < 40) scale = 40;
    set_affine(o, 0, scale);
    obj_affine(o, bx + (puffs[i].x * cs >> 8) + a / 6, by + (puffs[i].y * cs >> 8) - a / 2, TILE_PUFF, o, 0, 1);
  }
}
static void hide_train(void) { for (int i = 1; i < 4 + NPUFF; i++) obj_hide(i); chugging = 0; }

/* ── Screens ── */
static void place_cursor(void) {
  int blink = (frame >> 4) & 1;
  OBJ_PAL[16 + 1] = blink ? COL_WHITE : COL_YELLOW;
  oam[0].a0 = (u16)(((by + cur_r * cs - 2) & 0xFF));
  oam[0].a1 = (u16)(((bx + cur_c * cs - 2) & 0x1FF) | (3 << 14));
  oam[0].a2 = (u16)(TILE_CURSOR | (1 << 12));
}
static void start_board(int fresh) {
  int n = SIZES[size_idx];
  if (fresh) { rnd_seed(rnd() ^ (frame * 2654435761u)); generate_board(&board, n, diff); }
  for (int r = 0; r < MAXN; r++) for (int c = 0; c < MAXN; c++) { placed[r][c] = 0; coal_taken[r][c] = 0; }
  cs = n <= 5 ? 32 : n == 6 ? 26 : n == 7 ? 22 : n == 8 ? 20 : n == 9 ? 17 : 16;
  set = find_set(cs);
  icons = find_set(ICON_SIZE);
  bx = (160 - n * cs) / 2; by = (160 - n * cs) / 2;
  cur_r = 0; cur_c = n > 1 ? 1 : 0;
  fuel = INITIAL_FUEL;
  build_cursor(cs);
  hide_train();
  REG_BLDCNT = 0;
  draw_board();
  draw_panel();
  msg_timer = 0;
  state = S_PLAY;
}

static void draw_title_menu(void) {
  round_box(30, 60, 180, 70, COL_WHITE, COL_FRAME);
  const char* labels[4] = { "Dificultad", "Tama\xF1o", "Controles", "" };
  for (int i = 0; i < 4; i++) {
    int y = 63 + i * 16;
    u16 bg = menu_sel == i ? RGB15(27, 29, 31) : COL_WHITE;
    rect(34, y, 172, 15, bg);
    if (i < 2) {
      text(40, y + 1, labels[i], COL_MUTED);
      char buf[12];
      if (i == 0) { const char* s = DIFF_NAME[diff]; int k = 0; while (*s) buf[k++] = *s++; buf[k] = 0; }
      else { int n = SIZES[size_idx], k = 0; if (n >= 10) { buf[k++] = '1'; buf[k++] = '0'; } else buf[k++] = '0' + n;
             buf[k++] = 'x'; if (n >= 10) { buf[k++] = '1'; buf[k++] = '0'; } else buf[k++] = '0' + n; buf[k] = 0; }
      text_c(160, y + 1, buf, menu_sel == i ? COL_BLUE : COL_INK);
      if (menu_sel == i) { text(124, y + 1, "<", COL_BLUE); text(193, y + 1, ">", COL_BLUE); }
      if (i == 0) rect(108, y + 5, 5, 5, DIFF_COL[diff]);
    } else if (i == 2) {
      text(40, y + 1, labels[i], COL_MUTED);
      text_c(160, y + 1, "Cambiar", menu_sel == i ? COL_BLUE : COL_INK);
      if (menu_sel == i) text(193, y + 1, ">", COL_BLUE);
    } else {
      round_box(84, y, 72, 15, menu_sel == 3 ? COL_BLUE : RGB15(20, 24, 28), menu_sel == 3 ? RGB15(3, 12, 22) : COL_FRAME);
      text_c(120, y + 1, "\xA1" "Jugar!", COL_WHITE);
    }
  }
  rect(30, 131, 180, 12, COL_BG);
  text_c(120, 130, DIFF_DESC[diff], RGB15(6, 14, 6));
}

/* ── Controls screen ── */
static void draw_controls(void) {
  round_box(14, 20, 212, 128, COL_WHITE, COL_BLUE);
  text_c(120, 23, "Controles", COL_BLUE);
  for (int i = 0; i < ACT_COUNT + 2; i++) {
    int y = 40 + i * 15;
    int sel = ctl_sel == i;
    rect(20, y, 200, 14, sel ? RGB15(27, 29, 31) : COL_WHITE);
    if (i < ACT_COUNT) {
      text(26, y + 1, ACT_NAME[i], COL_INK);
      text_c(178, y + 1, BTN_NAME[bind[i]], sel ? COL_BLUE : (bind[i] ? COL_INK : COL_MUTED));
      if (sel) { text(140, y + 1, "<", COL_BLUE); text(210, y + 1, ">", COL_BLUE); }
    } else if (i == ACT_COUNT) {
      text_c(120, y + 1, "Restablecer", sel ? COL_BLUE : COL_INK);
    } else {
      round_box(84, y, 72, 14, sel ? COL_BLUE : RGB15(20, 24, 28), sel ? RGB15(3, 12, 22) : COL_FRAME);
      text_c(120, y, "Volver", COL_WHITE);
    }
  }
  text_c(120, 132, "A poner/quitar   START \xA1" "Arranca!", COL_MUTED);
}
static void controls_enter(void) { ctl_sel = 0; draw_controls(); state = S_CONTROLS; }
static void title_enter(void);
static void controls_tick(void) {
  int changed = 0;
  if (repeat & KEY_UP) { ctl_sel = (ctl_sel + ACT_COUNT + 1) % (ACT_COUNT + 2); changed = 1; }
  if (repeat & KEY_DOWN) { ctl_sel = (ctl_sel + 1) % (ACT_COUNT + 2); changed = 1; }
  if ((repeat & (KEY_LEFT | KEY_RIGHT)) && ctl_sel < ACT_COUNT) {
    int d = (repeat & KEY_RIGHT) ? 1 : 4, opt = bind[ctl_sel];
    /* next option this action can take (pause skips "none"; refused swaps are skipped) */
    for (int tries = 0; tries < 5; tries++) {
      opt = (opt + d) % 5;
      u8 backup[ACT_COUNT]; for (int i = 0; i < ACT_COUNT; i++) backup[i] = bind[i];
      if (set_binding(ctl_sel, opt)) break;
      for (int i = 0; i < ACT_COUNT; i++) bind[i] = backup[i];
    }
    save_bindings(); changed = 1;
  }
  if ((pressed & KEY_A) && ctl_sel == ACT_COUNT) {
    for (int i = 0; i < ACT_COUNT; i++) bind[i] = BIND_DEFAULT[i];
    save_bindings(); PLAY(1, SFX_PLACE); changed = 1;
  }
  if (changed) { PLAY(1, SFX_MOVE); draw_controls(); }
  if (((pressed & KEY_A) && ctl_sel == ACT_COUNT + 1) || (pressed & (KEY_B | KEY_START))) {
    save_bindings(); PLAY(1, SFX_MOVE); title_enter(); menu_sel = 2; draw_title_menu();
  }
}
static void title_enter(void) {
  hide_train(); obj_hide(0);
  REG_BLDCNT = 0;
  /* grass, a track along the bottom and the title */
  const CellSet* t = find_set(16);
  for (int y = 0; y < 160; y += 16) for (int x = 0; x < 240; x += 16)
    blit(t->art[((x + y) >> 4) & 1 ? ART_GRASS_B : ART_GRASS_A], x, y, 16, 16, 0);
  for (int x = 0; x < 240; x += 16) blit(t->art[ART_STRAIGHT_H], x, 144, 16, 16, 0);
  blit(title_img, 20, 8, TITLE_W, TITLE_H, 1);
  text_c(120, 50, "Une las estaciones con v\xED" "as", COL_WHITE);
  draw_title_menu();
  state = S_TITLE;
}
static int title_train_x = -40;
static void title_tick(void) {
  title_train_x += 1; if (title_train_x > 300) title_train_x = -40;
  for (int k = 0; k < 3; k++) {
    set_affine(1 + k, 0, 256);
    obj_affine(1 + k, title_train_x - k * 15, 152, k == 0 ? TILE_LOCO : k == 1 ? TILE_WAGON_B : TILE_WAGON_G, 1 + k, 0, 0);
  }
  int changed = 0;
  if (repeat & KEY_UP) { menu_sel = (menu_sel + 3) % 4; changed = 1; }
  if (repeat & KEY_DOWN) { menu_sel = (menu_sel + 1) % 4; changed = 1; }
  if (repeat & (KEY_LEFT | KEY_RIGHT)) {
    int d = (repeat & KEY_RIGHT) ? 1 : -1;
    if (menu_sel == 0) { diff = (diff + 3 + d) % 3; changed = 1; }
    if (menu_sel == 1) { size_idx = (size_idx + 8 + d) % 8; changed = 1; }
  }
  if (changed) { PLAY(1, SFX_MOVE); draw_title_menu(); }
  if (menu_sel == 2 && (pressed & (KEY_A | KEY_RIGHT))) { PLAY(1, SFX_MOVE); hide_train(); controls_enter(); return; }
  if ((pressed & KEY_START) || ((pressed & KEY_A) && menu_sel == 3)) {
    PLAY(0, SFX_WHISTLE);
    start_board(1);
  } else if (pressed & KEY_A) { menu_sel = 3; draw_title_menu(); }
}

static void draw_pause(void) {
  const char* items[4] = { "Continuar", "Quitar todas las v\xED" "as", "Nuevo tablero", "Men\xFA principal" };
  round_box(8, 36, 144, 88, COL_WHITE, COL_BLUE);
  text_c(80, 40, "Pausa", COL_BLUE);
  for (int i = 0; i < 4; i++) {
    int y = 56 + i * 16;
    rect(14, y, 132, 14, i == pause_sel ? RGB15(27, 29, 31) : COL_WHITE);
    text_c(80, y + 1, items[i], i == pause_sel ? COL_BLUE : COL_INK);
  }
}
static void play_tick(void) {
  int n = board.n;
  if (repeat & KEY_UP) { cur_r = (cur_r + n - 1) % n; PLAY(1, SFX_MOVE); }
  if (repeat & KEY_DOWN) { cur_r = (cur_r + 1) % n; PLAY(1, SFX_MOVE); }
  if (repeat & KEY_LEFT) { cur_c = (cur_c + n - 1) % n; PLAY(1, SFX_MOVE); }
  if (repeat & KEY_RIGHT) { cur_c = (cur_c + 1) % n; PLAY(1, SFX_MOVE); }
  if (act_pressed(ACT_NEXT) || act_pressed(ACT_PREV)) {
    piece = (piece + (act_pressed(ACT_NEXT) ? 1 : 5)) % 6;
    draw_palette(); PLAY(1, SFX_MOVE);
  }
  if ((pressed & KEY_A) || act_pressed(ACT_REMOVE)) {
    int base = board.cell[cur_r][cur_c];
    if (base == C_EMPTY) {
      if (placed[cur_r][cur_c]) { placed[cur_r][cur_c] = 0; PLAY(1, SFX_REMOVE); }
      else if (pressed & KEY_A) { placed[cur_r][cur_c] = PALETTE[piece]; PLAY(1, SFX_PLACE); }
      draw_cell(cur_r, cur_c);
    } else PLAY(1, SFX_ERROR);
  }
  if (pressed & KEY_START) {
    static Board played;            /* the board with the player's pieces on it */
    played = board;
    for (int r = 0; r < board.n; r++) for (int c = 0; c < board.n; c++) played.cell[r][c] = cell_at(r, c);
    int res = find_player_path(&played, path, &path_len);
    if (res == 1) { show_message("\xA1" "Las v\xED" "as no conectan!"); PLAY(1, SFX_ERROR); }
    else if (res == 2) { show_message("\xA1" "Pasa por todos los t\xFA" "neles!"); PLAY(1, SFX_ERROR); }
    else { obj_hide(0); if (msg_timer) { draw_board(); msg_timer = 0; } start_anim(); return; }
  }
#ifdef AUTOSOLVE
  /* test builds only: L+R lays the generator's own solution */
  if ((keys & (KEY_L | KEY_R)) == (KEY_L | KEY_R)) {
    for (int i = 1; i < board.routeLen - 1; i++) {
      int r = board.route[i][0], c = board.route[i][1];
      if (board.cell[r][c] != C_EMPTY) continue;
      int a = -1, z = -1;
      for (int d = 0; d < 4; d++) {
        if (board.route[i - 1][0] - r == DR4[d] && board.route[i - 1][1] - c == DC4[d]) a = d;
        if (board.route[i + 1][0] - r == DR4[d] && board.route[i + 1][1] - c == DC4[d]) z = d;
      }
      int m = (1 << a) | (1 << z);
      for (int t = C_SV; t <= C_TL; t++) if (connections(t) == m) placed[r][c] = t;
    }
    draw_board();
  }
#endif
  if (act_pressed(ACT_PAUSE)) { pause_sel = 0; obj_hide(0); draw_pause(); state = S_PAUSE; return; }
  if (msg_timer && --msg_timer == 0) draw_board();
  place_cursor();
}
static void pause_tick(void) {
  if (repeat & KEY_UP) { pause_sel = (pause_sel + 3) % 4; draw_pause(); PLAY(1, SFX_MOVE); }
  if (repeat & KEY_DOWN) { pause_sel = (pause_sel + 1) % 4; draw_pause(); PLAY(1, SFX_MOVE); }
  if ((pressed & (KEY_B | KEY_START)) || act_pressed(ACT_PAUSE)) { draw_board(); state = S_PLAY; return; }
  if (pressed & KEY_A) {
    switch (pause_sel) {
      case 0: draw_board(); state = S_PLAY; break;
      case 1: for (int r = 0; r < MAXN; r++) for (int c = 0; c < MAXN; c++) placed[r][c] = 0;
              draw_board(); PLAY(1, SFX_REMOVE); state = S_PLAY; break;
      case 2: start_board(1); break;
      case 3: title_enter(); break;
    }
  }
}
static void result_tick(void) {
  if (pressed & KEY_A) { start_board(1); return; }
  if (pressed & KEY_B) {   /* back to the same board, tracks kept */
    hide_train(); REG_BLDCNT = 0;
    for (int r = 0; r < MAXN; r++) for (int c = 0; c < MAXN; c++) coal_taken[r][c] = 0;
    fuel = INITIAL_FUEL; draw_board(); draw_panel(); state = S_PLAY; return;
  }
  if (pressed & KEY_R) { draw_board(); start_anim(); return; }
  anim_tick();   /* keep the last smoke puffs drifting */
}

int main(void) {
  REG_WAITCNT = 0x4317;   /* fast cartridge access + prefetch (SRAM 8 waitstates) */
  REG_DISPCNT = MODE3 | BG2_ON | OBJ_ON | OBJ_1D;
  REG_SOUNDCNT_X = 0x80;
  REG_SOUNDCNT_L = 0xFF77;
  REG_SOUNDCNT_H = 0x0002;
  for (int i = 0; i < 128; i++) obj_hide(i);
  load_sprites();
  load_bindings();
  rnd_seed(0xC0FFEE);
  title_enter();
  while (1) {
    vsync();
    oam_flush();
    read_keys();
    frame++;
    rnd();
    switch (state) {
      case S_TITLE: title_tick(); break;
      case S_PLAY: play_tick(); break;
      case S_PAUSE: pause_tick(); break;
      case S_ANIM: anim_tick(); break;
      case S_RESULT: result_tick(); break;
      case S_CONTROLS: controls_tick(); break;
    }
    sound_tick();
  }
}
