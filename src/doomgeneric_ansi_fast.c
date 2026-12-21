#include "doomgeneric.h"
#include "doomkeys.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/time.h>
#include <termios.h>
#include <unistd.h>

/*
 * Fast 24-bit TrueColor ANSI half-block renderer for DOOM-OS (TL-MR3020 v1)
 * - Native 320x200 internal resolution (4x faster than 640x400)
 * - Precomputed X/Y scaling LUTs (zero division in inner loop)
 * - Emits 1-byte space when top & bottom pixels match (saves ~35% bandwidth)
 * - Optional DOOM_COLS / DOOM_ROWS cap
 */

static struct termios orig_termios;
static int term_saved = 0;
static int term_w = 120;
static int term_h = 36;
static int tty_fd = 1;
static int first_frame = 1;
static uint64_t start_ms = 0;
static uint32_t last_draw_ms = 0;

static char frame_buf[512 * 1024];

#define MAX_COLS 240
#define MAX_ROWS 80
static uint32_t prev_p1[MAX_ROWS][MAX_COLS];
static uint32_t prev_p2[MAX_ROWS][MAX_COLS];
static int sx_lut[MAX_COLS];
static int sy1_lut[MAX_ROWS];
static int sy2_lut[MAX_ROWS];
static int lut_w = 0, lut_h = 0;

static void rebuild_luts(int cols, int rows) {
    int pix_h = rows * 2;
    for (int c = 0; c < cols; c++) {
        int sx = (c * DOOMGENERIC_RESX) / cols;
        if (sx >= DOOMGENERIC_RESX) sx = DOOMGENERIC_RESX - 1;
        sx_lut[c] = sx;
    }
    for (int r = 0; r < rows; r++) {
        int y1 = ((r * 2) * DOOMGENERIC_RESY) / pix_h;
        int y2 = ((r * 2 + 1) * DOOMGENERIC_RESY) / pix_h;
        if (y1 >= DOOMGENERIC_RESY) y1 = DOOMGENERIC_RESY - 1;
        if (y2 >= DOOMGENERIC_RESY) y2 = DOOMGENERIC_RESY - 1;
        sy1_lut[r] = y1;
        sy2_lut[r] = y2;
    }
    lut_w = cols;
    lut_h = rows;
}

typedef struct {
    unsigned char key;
    uint32_t release_ms;
    int active;
} KeyHold;

#define MAX_HOLDS 16
static KeyHold holds[MAX_HOLDS];

typedef struct {
    int pressed;
    unsigned char key;
} KeyEvt;

#define Q_CAP 64
static KeyEvt kq[Q_CAP];
static int q_head = 0, q_tail = 0;

static void q_push(int pressed, unsigned char key) {
    int nxt = (q_tail + 1) % Q_CAP;
    if (nxt == q_head) return;
    kq[q_tail].pressed = pressed;
    kq[q_tail].key = key;
    q_tail = nxt;
}

static uint64_t now_ms(void) {
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (uint64_t)tv.tv_sec * 1000ULL + (uint64_t)(tv.tv_usec / 1000ULL);
}

static void restore_term(void) {
    if (term_saved) {
        tcsetattr(0, TCSANOW, &orig_termios);
    }
    const char *rst = "\033[0m\033[?25h\n";
    (void)write(tty_fd, rst, strlen(rst));
}

void DG_Init(void) {
    start_ms = now_ms();
    tty_fd = dup(1);
    if (tty_fd < 0) tty_fd = 1;

    if (tcgetattr(0, &orig_termios) == 0) {
        term_saved = 1;
        atexit(restore_term);
        struct termios raw = orig_termios;
        raw.c_lflag &= ~(ICANON | ECHO | ISIG);
        raw.c_iflag &= ~(IXON | ICRNL);
        raw.c_cc[VMIN] = 0;
        raw.c_cc[VTIME] = 0;
        tcsetattr(0, TCSANOW, &raw);
    }
    int flags = fcntl(0, F_GETFL, 0);
    if (flags >= 0) fcntl(0, F_SETFL, flags | O_NONBLOCK);

    struct winsize ws;
    if (ioctl(tty_fd, TIOCGWINSZ, &ws) == 0 && ws.ws_col >= 40 && ws.ws_row >= 16) {
        term_w = ws.ws_col > MAX_COLS ? MAX_COLS : ws.ws_col;
        term_h = (ws.ws_row - 1) > MAX_ROWS ? MAX_ROWS : (ws.ws_row - 1);
    }
    rebuild_luts(term_w, term_h);

    freopen("/dev/null", "w", stdout);

    const char *init_seq = "\033[?25l\033[2J\033[H";
    (void)write(tty_fd, init_seq, strlen(init_seq));
}

static inline int u8_dec(char *dst, int v) {
    if (v >= 100) {
        dst[0] = (char)('0' + (v / 100));
        dst[1] = (char)('0' + ((v / 10) % 10));
        dst[2] = (char)('0' + (v % 10));
        return 3;
    } else if (v >= 10) {
        dst[0] = (char)('0' + (v / 10));
        dst[1] = (char)('0' + (v % 10));
        return 2;
    }
    dst[0] = (char)('0' + v);
    return 1;
}

void DG_DrawFrame(void) {
    if (!DG_ScreenBuffer) return;

    uint32_t now = DG_GetTicksMs();
    if (!first_frame && (now - last_draw_ms) < 40) return; /* Cap ~25 FPS */
    last_draw_ms = now;

    int cols = term_w;
    int rows = term_h;
    struct winsize ws;
    if (ioctl(tty_fd, TIOCGWINSZ, &ws) == 0 && ws.ws_col >= 40 && ws.ws_row >= 16) {
        int nw = ws.ws_col > MAX_COLS ? MAX_COLS : ws.ws_col;
        int nh = (ws.ws_row - 1) > MAX_ROWS ? MAX_ROWS : (ws.ws_row - 1);
        if (nw != term_w || nh != term_h) {
            term_w = nw;
            term_h = nh;
            cols = nw;
            rows = nh;
            rebuild_luts(cols, rows);
            first_frame = 1;
        }
    }
    if (lut_w != cols || lut_h != rows) rebuild_luts(cols, rows);

    int pos = 0;
    int full_redraw = first_frame;
    if (first_frame) {
        first_frame = 0;
        memcpy(frame_buf + pos, "\033[2J\033[H", 7);
        pos += 7;
    }

    uint32_t last_fg = 0xFFFFFFFFu;
    uint32_t last_bg = 0xFFFFFFFFu;
    int cur_r = -1, cur_c = -1;

    for (int r = 0; r < rows; r++) {
        const pixel_t *row1 = DG_ScreenBuffer + sy1_lut[r] * DOOMGENERIC_RESX;
        const pixel_t *row2 = DG_ScreenBuffer + sy2_lut[r] * DOOMGENERIC_RESX;
        uint32_t *pp1 = prev_p1[r];
        uint32_t *pp2 = prev_p2[r];

        for (int c = 0; c < cols; c++) {
            int sx = sx_lut[c];
            uint32_t p1 = row1[sx] & 0x00F8F8F8u;
            uint32_t p2 = row2[sx] & 0x00F8F8F8u;

            if (!full_redraw && pp1[c] == p1 && pp2[c] == p2) {
                continue;
            }
            pp1[c] = p1;
            pp2[c] = p2;

            if (cur_r != r || cur_c != c) {
                frame_buf[pos++] = '\033';
                frame_buf[pos++] = '[';
                pos += u8_dec(frame_buf + pos, r + 1);
                frame_buf[pos++] = ';';
                pos += u8_dec(frame_buf + pos, c + 1);
                frame_buf[pos++] = 'H';
            }

            if (p1 == p2) {
                if (p1 != last_bg) {
                    last_bg = p1;
                    memcpy(frame_buf + pos, "\033[48;2;", 7); pos += 7;
                    pos += u8_dec(frame_buf + pos, (p1 >> 16) & 0xFF);
                    frame_buf[pos++] = ';';
                    pos += u8_dec(frame_buf + pos, (p1 >> 8) & 0xFF);
                    frame_buf[pos++] = ';';
                    pos += u8_dec(frame_buf + pos, p1 & 0xFF);
                    frame_buf[pos++] = 'm';
                }
                frame_buf[pos++] = ' ';
            } else {
                if (p1 != last_fg) {
                    last_fg = p1;
                    memcpy(frame_buf + pos, "\033[38;2;", 7); pos += 7;
                    pos += u8_dec(frame_buf + pos, (p1 >> 16) & 0xFF);
                    frame_buf[pos++] = ';';
                    pos += u8_dec(frame_buf + pos, (p1 >> 8) & 0xFF);
                    frame_buf[pos++] = ';';
                    pos += u8_dec(frame_buf + pos, p1 & 0xFF);
                    frame_buf[pos++] = 'm';
                }
                if (p2 != last_bg) {
                    last_bg = p2;
                    memcpy(frame_buf + pos, "\033[48;2;", 7); pos += 7;
                    pos += u8_dec(frame_buf + pos, (p2 >> 16) & 0xFF);
                    frame_buf[pos++] = ';';
                    pos += u8_dec(frame_buf + pos, (p2 >> 8) & 0xFF);
                    frame_buf[pos++] = ';';
                    pos += u8_dec(frame_buf + pos, p2 & 0xFF);
                    frame_buf[pos++] = 'm';
                }
                frame_buf[pos++] = (char)0xE2;
                frame_buf[pos++] = (char)0x96;
                frame_buf[pos++] = (char)0x80;
            }
            cur_r = r;
            cur_c = c + 1;
            if (pos > (int)sizeof(frame_buf) - 64) break;
        }
    }
    if (pos == 0) return;
    memcpy(frame_buf + pos, "\033[0m", 4);
    pos += 4;

    int off = 0;
    while (off < pos) {
        ssize_t w = write(tty_fd, frame_buf + off, (size_t)(pos - off));
        if (w < 0) {
            if (errno == EAGAIN || errno == EINTR) {
                usleep(500);
                continue;
            }
            break;
        }
        if (w == 0) break;
        off += (int)w;
    }
}

void DG_SleepMs(uint32_t ms) {
    usleep((useconds_t)ms * 1000u);
}

uint32_t DG_GetTicksMs(void) {
    return (uint32_t)(now_ms() - start_ms);
}

static void press_key(unsigned char k, uint32_t now) {
    for (int i = 0; i < MAX_HOLDS; i++) {
        if (holds[i].active && holds[i].key == k) {
            holds[i].release_ms = now + 130;
            return;
        }
    }
    q_push(1, k);
    for (int i = 0; i < MAX_HOLDS; i++) {
        if (!holds[i].active) {
            holds[i].active = 1;
            holds[i].key = k;
            holds[i].release_ms = now + 130;
            return;
        }
    }
}

static void poll_stdin(void) {
    uint8_t buf[64];
    ssize_t n = read(0, buf, sizeof(buf));
    if (n <= 0) return;

    uint32_t now = DG_GetTicksMs();
    for (ssize_t i = 0; i < n; i++) {
        uint8_t ch = buf[i];
        if (ch == 3) exit(0);
        if (ch == 27) {
            if (i + 2 < n && buf[i + 1] == '[') {
                uint8_t code = buf[i + 2];
                if (code == 'A') press_key(KEY_UPARROW, now);
                else if (code == 'B') press_key(KEY_DOWNARROW, now);
                else if (code == 'C') press_key(KEY_RIGHTARROW, now);
                else if (code == 'D') press_key(KEY_LEFTARROW, now);
                i += 2;
                continue;
            }
            press_key(KEY_ESCAPE, now);
            continue;
        }
        if (ch == '\r' || ch == '\n') { press_key(KEY_ENTER, now); continue; }
        if (ch == '\t') { press_key(KEY_TAB, now); continue; }
        if (ch == 127 || ch == 8) { press_key(KEY_BACKSPACE, now); continue; }

        char lo = (char)tolower(ch);
        if (lo == 'w') press_key(KEY_UPARROW, now);
        else if (lo == 's') press_key(KEY_DOWNARROW, now);
        else if (lo == 'a') press_key(KEY_STRAFE_L, now);
        else if (lo == 'd') press_key(KEY_STRAFE_R, now);
        else if (lo == 'f' || lo == 'j' || lo == 'z') press_key(KEY_FIRE, now);
        else if (lo == 'e' || lo == ' ') press_key(KEY_USE, now);
        else press_key((unsigned char)lo, now);
    }
}

int DG_GetKey(int *pressed, unsigned char *doomKey) {
    poll_stdin();
    uint32_t now = DG_GetTicksMs();
    for (int i = 0; i < MAX_HOLDS; i++) {
        if (holds[i].active && (int32_t)(now - holds[i].release_ms) >= 0) {
            holds[i].active = 0;
            q_push(0, holds[i].key);
        }
    }
    if (q_head == q_tail) return 0;
    *pressed = kq[q_head].pressed;
    *doomKey = kq[q_head].key;
    q_head = (q_head + 1) % Q_CAP;
    return 1;
}

void DG_SetWindowTitle(const char *title) { (void)title; }

int main(int argc, char **argv) {
    doomgeneric_Create(argc, argv);
    for (;;) {
        doomgeneric_Tick();
    }
    return 0;
}
