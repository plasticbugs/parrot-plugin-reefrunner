// cvkdiag_test.c -- the stop's screen and note (cvkdiag.h, cvkdiag_list.c)
// on the Mac (test/run.sh). For each kind of stop: the list fits the
// kernel's 4K and ends where it says; its copies are 64 bytes at most and
// its fills 126 (vdp.h); from VRAM and registers full of junk, the kernel's
// run of it (vdp_run) leaves the kernel's registers, the names 0-255 in
// each third, no sprites, and the picture canvas_text() draws of its lines,
// pixel for pixel; the lines say what they should; and the note is
// cvdiag.c's, 30 characters at most.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cvkdiag.h"
#include "../midihello/vdp.h"

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { printf("FAIL %s:%d  %s: ", __FILE__, __LINE__, #c); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)

static const uint8_t kernel_regs[8] = {0x02, 0xE0, 0x0E, 0xFF, 0x03, 0x76, 0x03, 0x01};
static canvas_t want;
static uint8_t pic[VDP_H][VDP_W];

static void check(const char *name, const cvkd_stop_t *s, const char *note_want, const char *const *texts) {
    static uint8_t list[CVKD_LIST_MAX + 64];
    memset(list, 0xEE, sizeof list);
    const size_t n = cvkd_list_buf(s, list);
    CHECK(n > 0 && n <= CVKD_LIST_MAX, "%s: %zu bytes", name, n);
    CHECK(list[CVKD_LIST_MAX] == 0xEE, "%s: written past the 4K", name);
    // the commands, one by one, to the end mark, which is the last byte
    size_t i = 0, copies = 0, fills = 0, regs = 0;
    while (i < n && list[i] != LIST_END) {
        const uint8_t h = list[i];
        if (h == 0) { regs++; i += 3; continue; }
        if (h & 0x80) {
            CHECK(h - 0x80 >= 1 && h - 0x80 <= LIST_FILL_MAX, "%s: a fill of %d", name, h - 0x80);
            fills++;
            i += 4;
        } else {
            CHECK(h <= LIST_COPY_MAX, "%s: a copy of %d", name, h);
            copies++;
            i += 3u + h;
        }
    }
    CHECK(i == n - 1 && list[i] == LIST_END, "%s: the end mark at %zu of %zu", name, i, n);
    // the console's run of it, from junk
    cvkd_line_t lines[CVKD_LINES];
    const int nl = cvkd_lines(s, lines);
    canvas_init(&want);
    for (int k = 0; k < nl; k++)
        canvas_text(&want, lines[k].col * 8, lines[k].row * 8, lines[k].text, lines[k].colour, lines[k].scale);
    for (unsigned seed = 1; seed <= 3; seed++) {
        static uint8_t vram[VRAM_SIZE];
        uint8_t r[8];
        srand(seed);
        for (size_t k = 0; k < sizeof vram; k++) vram[k] = (uint8_t)rand();
        for (int k = 0; k < 8; k++) r[k] = (uint8_t)rand();
        CHECK(vdp_run(vram, r, list, n), "%s: the kernel can't run it", name);
        CHECK(!memcmp(r, kernel_regs, 8), "%s: the registers", name);
        CHECK(vram[VRAM_SAT] == 0xD0, "%s: sprites", name);
        int names_ok = 1;
        for (int k = 0; k < 768; k++) names_ok &= vram[VRAM_NAME + k] == (uint8_t)k;
        CHECK(names_ok, "%s: the names", name);
        vdp_picture(vram, r[7] & 15, pic);
        int bad = 0;
        for (int y = 0; y < VDP_H; y++)
            for (int x = 0; x < VDP_W; x++) bad += pic[y][x] != want.px[y][x];
        CHECK(!bad, "%s: %d pixels differ from canvas_text()'s (seed %u)", name, bad, seed);
    }
    // what the lines say: these, in this order
    int k = 0;
    for (; texts[k]; k++) CHECK(k < nl && !strcmp(lines[k].text, texts[k]), "%s: line %d is \"%s\", not \"%s\"", name, k, k < nl ? lines[k].text : "(none)", texts[k]);
    CHECK(k == nl, "%s: %d lines, not %d", name, nl, k);
    char note[33];
    memset(note, 'x', sizeof note);
    cvkd_note(note, s);
    CHECK(!strcmp(note, note_want), "%s: the note \"%s\", not \"%s\"", name, note, note_want);
    CHECK(strlen(note) <= 30, "%s: the note is %zu characters (the menu shows 30)", name, strlen(note));
    printf("  %-14s %4zu bytes (%zu copies, %zu fills, %zu registers), note \"%s\"\n", name, n, copies, fills, regs, note);
}

int main(void) {
    printf("cvkdiag: the stop's screen and note\n");
    const cvkd_stop_t bus = {CVKD_FAULT, 0x1000ABCDu, 0x10001235u, 0x00008200u, 0x40001234u, 0x20081F00u, NULL};
    check("a bus fault", &bus, "fault pc1000abcd cfsr00008200", (const char *const[]){
        "PLUGIN STOPPED", "IT HIT A FAULT.", "PC   1000ABCD", "LR   10001235", "CFSR 00008200", "ADDR 40001234",
        "PRESS RESET FOR THE MENU.", NULL});
    const cvkd_stop_t udf = {CVKD_FAULT, 0x20001000u, 0x20000F01u, 0x00010000u, 0, 0x20081F00u, NULL};
    check("an undefined", &udf, "fault pc20001000 cfsr00010000", (const char *const[]){
        "PLUGIN STOPPED", "IT HIT A FAULT.", "PC   20001000", "LR   20000F01", "CFSR 00010000",
        "PRESS RESET FOR THE MENU.", NULL});
    const cvkd_stop_t stack = {CVKD_STACK, 0xA5A5A5A5u, 0xA5A5A5A5u, 0x00100000u, 0, 0x20010000u, NULL};
    check("a stack", &stack, "stack sp20010000 pca5a5a5a5", (const char *const[]){
        "PLUGIN STOPPED", "ITS STACK RAN OUT.", "SP   20010000", "PC   A5A5A5A5", "CFSR 00100000",
        "PRESS RESET FOR THE MENU.", NULL});
    const cvkd_stop_t oom = {CVKD_PANIC, 0x10002001u, 0, 0, 0, 0, "Out of memory: %d bytes\n"};
    check("a panic", &oom, "panic Out of memory: 10002001", (const char *const[]){
        "PLUGIN STOPPED", "IT CALLED PANIC():", "OUT OF MEMORY:", "FROM 10002001", "PRESS RESET FOR THE MENU.", NULL});
    const cvkd_stop_t odd = {CVKD_PANIC, 0x2000ABCDu, 0, 0, 0, 0, "tinyusb {host} said no, at line 9999 of host.c"};
    check("a long panic", &odd, "panic tinyusb {host} 2000abcd", (const char *const[]){
        "PLUGIN STOPPED", "IT CALLED PANIC():", "TINYUSB ?HOST? SAID NO, AT L", "FROM 2000ABCD",
        "PRESS RESET FOR THE MENU.", NULL});
    const cvkd_stop_t none = {CVKD_PANIC, 0x20000123u, 0, 0, 0, 0, NULL};
    check("a bare panic", &none, "panic 20000123", (const char *const[]){
        "PLUGIN STOPPED", "IT CALLED PANIC():", "", "FROM 20000123", "PRESS RESET FOR THE MENU.", NULL});
    const cvkd_stop_t hung = {CVKD_HUNG, 0x20004567u, 0x20004001u, 0, 0, 0x20081E00u, NULL};
    check("a hang", &hung, "hung pc20004567 lr20004001", (const char *const[]){
        "PLUGIN STOPPED", "IT HUNG.", "PC   20004567", "LR   20004001", "PRESS RESET FOR THE MENU.", NULL});
    printf("cvkdiag: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
