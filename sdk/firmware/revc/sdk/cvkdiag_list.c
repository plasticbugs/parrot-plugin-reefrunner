// cvkdiag_list.c -- cvkdiag.h's note and screen. Plain C for the cart and
// the models alike: no pico-sdk, no allocation, no printf (a fault may
// have stopped one), and nothing assumed of the console's VRAM.
#include "cvkdiag.h"

#include "../midihello/font8.h"
#include "../midihello/vdp.h"

static char *put_str(char *o, const char *end, const char *s) {
    while (*s && o < end) *o++ = *s++;
    return o;
}

static char *put_hex(char *o, const char *end, uint32_t v, const char *digits) {
    for (int i = 28; i >= 0 && o < end; i -= 4) *o++ = digits[v >> i & 15];
    return o;
}

static const char lower_hex[] = "0123456789abcdef", upper_hex[] = "0123456789ABCDEF";

// cvdiag.c's notes, the same words
void cvkd_note(char note[33], const cvkd_stop_t *s) {
    char *o = note, *end = note + 32;
    switch (s->why) {
    case CVKD_STACK:
        o = put_hex(put_str(o, end, "stack sp"), end, s->sp, lower_hex);
        o = put_hex(put_str(o, end, " pc"), end, s->pc, lower_hex);
        break;
    case CVKD_HUNG:
        o = put_hex(put_str(o, end, "hung pc"), end, s->pc, lower_hex);
        o = put_hex(put_str(o, end, " lr"), end, s->lr, lower_hex);
        break;
    case CVKD_PANIC:                     // its message to its first '%' or line end, cut to 15: 30 in all
        o = put_str(o, end, "panic ");
        for (const char *m = s->msg; m && *m && *m != '%' && *m != '\n' && o < note + 21; m++)
            *o++ = *m >= ' ' && *m < 127 ? *m : '?';
        while (o > note + 5 && o[-1] == ' ') o--;    // (no message: one space)
        *o++ = ' ';
        o = put_hex(o, end, s->pc, lower_hex);
        break;
    default:
        o = put_hex(put_str(o, end, "fault pc"), end, s->pc, lower_hex);
        o = put_hex(put_str(o, end, " cfsr"), end, s->cfsr, lower_hex);
        break;
    }
    *o = 0;
}

// ---- the screen's lines ----------------------------------------------------------------
static char *line(cvkd_line_t *out, int *n, int row, int col, int scale, int colour) {
    cvkd_line_t *l = &out[(*n)++];
    l->row = (uint8_t)row;
    l->col = (uint8_t)col;
    l->scale = (uint8_t)scale;
    l->colour = (uint8_t)colour;
    l->text[0] = 0;
    return l->text;
}

static void hex_line(cvkd_line_t *out, int *n, int row, const char *label, uint32_t v) {
    char *t = line(out, n, row, 2, 1, C_WHITE), *end = t + 28;
    *put_hex(put_str(t, end, label), end, v, upper_hex) = 0;
}

int cvkd_lines(const cvkd_stop_t *s, cvkd_line_t out[CVKD_LINES]) {
    int n = 0, row = 9;
    char *t = line(out, &n, 2, 2, 2, C_LRED);
    *put_str(t, t + 28, "PLUGIN STOPPED") = 0;
    t = line(out, &n, 6, 2, 1, C_WHITE);
    switch (s->why) {
    case CVKD_STACK:
        *put_str(t, t + 28, "ITS STACK RAN OUT.") = 0;
        hex_line(out, &n, row++, "SP   ", s->sp);
        hex_line(out, &n, row++, "PC   ", s->pc);
        hex_line(out, &n, row++, "CFSR ", s->cfsr);
        break;
    case CVKD_HUNG:
        *put_str(t, t + 28, "IT HUNG.") = 0;
        hex_line(out, &n, row++, "PC   ", s->pc);
        hex_line(out, &n, row++, "LR   ", s->lr);
        break;
    case CVKD_PANIC: {
        *put_str(t, t + 28, "IT CALLED PANIC():") = 0;
        char *m = line(out, &n, 7, 2, 1, C_WHITE), *o = m;
        for (const char *c = s->msg; c && *c && *c != '%' && *c != '\n' && o < m + 28; c++) {
            const int k = *c >= 'a' && *c <= 'z' ? *c - 32 : *c;
            *o++ = k >= ' ' && k <= '_' ? (char)k : '?';
        }
        while (o > m && o[-1] == ' ') o--;
        *o = 0;
        hex_line(out, &n, row++, "FROM ", s->pc);
        break;
    }
    default:
        *put_str(t, t + 28, "IT HIT A FAULT.") = 0;
        hex_line(out, &n, row++, "PC   ", s->pc);
        hex_line(out, &n, row++, "LR   ", s->lr);
        hex_line(out, &n, row++, "CFSR ", s->cfsr);
        if (s->cfsr & 0x8080u) hex_line(out, &n, row++, "ADDR ", s->addr);   // BFARVALID, MMARVALID
        break;
    }
    t = line(out, &n, 20, 2, 1, C_LYELLOW);
    *put_str(t, t + 28, "PRESS RESET FOR THE MENU.") = 0;
    return n;
}

// ---- the list ----------------------------------------------------------------------------
typedef struct {
    void (*put)(void *ctx, size_t i, uint8_t b);
    void *ctx;
    size_t n;
} out_t;

#define TAIL 4                             // the display's register write and the end mark, always

static bool room(const out_t *o, size_t k) { return o->n + k + TAIL <= CVKD_LIST_MAX; }
static void b(out_t *o, uint8_t v) { o->put(o->ctx, o->n++, v); }

static void cmd(out_t *o, unsigned head, unsigned a) {
    b(o, (uint8_t)head);
    b(o, (uint8_t)a);
    b(o, (uint8_t)(a >> 8 | 0x40));
}

static void reg(out_t *o, int r, uint8_t v) {
    b(o, 0);
    b(o, v);
    b(o, (uint8_t)(0x80 | r));
}

static void fill(out_t *o, unsigned a, uint8_t v, unsigned n) {
    while (n && room(o, 4)) {
        const unsigned k = n < LIST_FILL_MAX ? n : LIST_FILL_MAX;
        cmd(o, 0x80 + k, a);
        b(o, v);
        a += k;
        n -= k;
    }
}

static const uint8_t *glyph(char ch) {     // as canvas_text() has them
    int c = (unsigned char)ch;
    if (c >= 'a' && c <= 'z') c -= 32;
    if (c < 32 || c > 95) c = '?';
    return font8[c - 32];
}

// row y of the tile at (tx, ty) of a character drawn at scale s
static uint8_t glyph_row(char ch, int s, int tx, int ty, int y) {
    const uint8_t row = glyph(ch)[(ty * 8 + y) / s];
    uint8_t out = 0;
    for (int x = 0; x < 8; x++)
        if (row >> (7 - (tx * 8 + x) / s) & 1) out |= (uint8_t)(0x80 >> x);
    return out;
}

// a line's words: their tiles' patterns and colours (a space's tiles keep
// the black on black of the whole screen)
static void text(out_t *o, const cvkd_line_t *l) {
    const int s = l->scale;
    for (int i = 0; l->text[i];) {
        if (l->text[i] == ' ') { i++; continue; }
        int j = i;
        while (l->text[j] && l->text[j] != ' ') j++;
        int last = l->col + j * s;                      // (a line too long for the row is cut at its end)
        if (last > 32) last = 32;
        const int first = l->col + i * s;
        for (int ty = 0; ty < s && first < last && l->row + ty < 24; ty++) {
            const unsigned tile = (unsigned)(l->row + ty) * 32 + (unsigned)first, tiles = (unsigned)(last - first);
            for (unsigned u = 0; u < tiles; u += LIST_COPY_MAX / 8) {
                const unsigned k = tiles - u < LIST_COPY_MAX / 8 ? tiles - u : LIST_COPY_MAX / 8;
                if (!room(o, 3 + k * 8)) return;
                cmd(o, k * 8, VRAM_PAT + (tile + u) * 8);
                for (unsigned v = u; v < u + k; v++)
                    for (int y = 0; y < 8; y++) b(o, glyph_row(l->text[i + (int)v / s], s, (int)v % s, ty, y));
            }
            fill(o, VRAM_COL + tile * 8, (uint8_t)(l->colour << 4 | C_BLACK), tiles * 8);
        }
        i = j;
    }
}

size_t cvkd_list(const cvkd_stop_t *s, void (*put)(void *ctx, size_t i, uint8_t b), void *ctx) {
    static const uint8_t regs[8] = {0x02, 0xE0, 0x0E, 0xFF, 0x03, 0x76, 0x03, 0x01};   // midihello.asm's, running
    out_t o = {put, ctx, 0};
    reg(&o, 1, (uint8_t)(regs[1] & ~0x40));           // blanked while it's drawn (the frame's NMI still on)
    for (int r = 0; r < 8; r++)
        if (r != 1) reg(&o, r, regs[r]);
    for (unsigned a = 0; a < 768; a += LIST_COPY_MAX) {   // names: 0-255 in each third
        cmd(&o, LIST_COPY_MAX, VRAM_NAME + a);
        for (unsigned k = 0; k < LIST_COPY_MAX; k++) b(&o, (uint8_t)(a + k));
    }
    fill(&o, VRAM_COL, C_BLACK << 4 | C_BLACK, 0x1800);   // every tile black on black
    fill(&o, VRAM_SAT, 0xD0, 1);           // no sprites
    cvkd_line_t lines[CVKD_LINES];
    const int n = cvkd_lines(s, lines);
    for (int k = 0; k < n; k++) text(&o, &lines[k]);
    reg(&o, 1, regs[1]);
    b(&o, LIST_END);
    return o.n;
}

static void put_buf(void *ctx, size_t i, uint8_t v) { ((uint8_t *)ctx)[i] = v; }

size_t cvkd_list_buf(const cvkd_stop_t *s, uint8_t list[CVKD_LIST_MAX]) { return cvkd_list(s, put_buf, list); }
