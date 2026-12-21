#include "doomgeneric.h"
#include "doomkeys.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

/*
 * Native 320x200 RGB565 TCP framebuffer server for TL-MR3020 v1 (DOOM-OS)
 * Streams raw 320x200 RGB565_LE frames (128 KB/frame) on TCP port 6666
 * Receives 2-byte [pressed, doomKey] events from laptop viewer
 */

#define NET_PORT 6666
#define FB_PIXELS (DOOMGENERIC_RESX * DOOMGENERIC_RESY)

static int listen_fd = -1;
static int client_fd = -1;
static uint64_t start_ms = 0;

/* 4-byte magic "DMFB" + 320*200*2 bytes RGB565_LE */
static uint8_t pkt_buf[4 + FB_PIXELS * 2];

typedef struct {
    int pressed;
    unsigned char key;
} KeyEvt;

#define Q_CAP 128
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

static void close_client(void) {
    if (client_fd >= 0) {
        close(client_fd);
        client_fd = -1;
        fprintf(stderr, "[doom-net] Viewer disconnected. Waiting on port %d...\n", NET_PORT);
    }
}

static void accept_viewer_nonblock(void) {
    if (client_fd >= 0 || listen_fd < 0) return;
    struct sockaddr_in cli;
    socklen_t clen = sizeof(cli);
    int fd = accept(listen_fd, (struct sockaddr *)&cli, &clen);
    if (fd >= 0) {
        int one = 1;
        setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
        int sndbuf = 256 * 1024;
        setsockopt(fd, SOL_SOCKET, SO_SNDBUF, &sndbuf, sizeof(sndbuf));
        int fl = fcntl(fd, F_GETFL, 0);
        if (fl >= 0) fcntl(fd, F_SETFL, fl | O_NONBLOCK);
        client_fd = fd;
        fprintf(stderr, "[doom-net] Viewer connected from %s:%d\n",
                inet_ntoa(cli.sin_addr), ntohs(cli.sin_port));
    }
}

void DG_Init(void) {
    signal(SIGPIPE, SIG_IGN);
    start_ms = now_ms();

    pkt_buf[0] = 'D';
    pkt_buf[1] = 'M';
    pkt_buf[2] = 'F';
    pkt_buf[3] = 'B';

    const char *port_env = getenv("DOOM_PORT");
    int port = (port_env && *port_env) ? atoi(port_env) : NET_PORT;

    listen_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (listen_fd < 0) {
        perror("socket");
        exit(1);
    }
    int one = 1;
    setsockopt(listen_fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons((uint16_t)port);

    if (bind(listen_fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("bind");
        exit(1);
    }
    if (listen(listen_fd, 2) < 0) {
        perror("listen");
        exit(1);
    }
    int fl = fcntl(listen_fd, F_GETFL, 0);
    if (fl >= 0) fcntl(listen_fd, F_SETFL, fl | O_NONBLOCK);

    fprintf(stderr, "[doom-net] Listening on TCP port %d (320x200 RGB565)...\n", port);
}

static int send_all(int fd, const uint8_t *buf, size_t len) {
    size_t off = 0;
    int retries = 0;
    while (off < len) {
        ssize_t w = send(fd, buf + off, len - off, 0);
        if (w < 0) {
            if (errno == EINTR) continue;
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                if (++retries > 400) return -1; /* >200ms stalled */
                usleep(500);
                continue;
            }
            return -1;
        }
        if (w == 0) return -1;
        off += (size_t)w;
        retries = 0;
    }
    return 0;
}

void DG_DrawFrame(void) {
    if (!DG_ScreenBuffer) return;
    accept_viewer_nonblock();
    if (client_fd < 0) return;

    const pixel_t *src = DG_ScreenBuffer;
    uint8_t *dst = pkt_buf + 4;
    for (int i = 0; i < FB_PIXELS; i++) {
        uint32_t px = src[i];
        uint16_t rgb565 = (uint16_t)(((px >> 8) & 0xF800u) |
                                     ((px >> 5) & 0x07E0u) |
                                     ((px >> 3) & 0x001Fu));
        dst[i * 2]     = (uint8_t)(rgb565 & 0xFF);
        dst[i * 2 + 1] = (uint8_t)(rgb565 >> 8);
    }

    if (send_all(client_fd, pkt_buf, sizeof(pkt_buf)) < 0) {
        close_client();
    }
}

void DG_SleepMs(uint32_t ms) {
    usleep((useconds_t)ms * 1000u);
}

uint32_t DG_GetTicksMs(void) {
    return (uint32_t)(now_ms() - start_ms);
}

static void poll_net_keys(void) {
    accept_viewer_nonblock();
    if (client_fd < 0) return;

    uint8_t buf[128];
    ssize_t n = recv(client_fd, buf, sizeof(buf), 0);
    if (n == 0) {
        close_client();
        return;
    }
    if (n < 0) {
        if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
            close_client();
        }
        return;
    }
    for (ssize_t i = 0; i + 1 < n; i += 2) {
        q_push(buf[i] ? 1 : 0, buf[i + 1]);
    }
}

int DG_GetKey(int *pressed, unsigned char *doomKey) {
    poll_net_keys();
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
