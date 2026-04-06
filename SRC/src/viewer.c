/* viewer.c -- Full-screen paged Gemini viewer for DOS (C89)
 *
 * Screen layout (80x25 DOS text mode):
 *   Rows  1-23 : page content  (VIEWER_CONTENT_ROWS lines)
 *   Row   24   : separator bar (dashes)
 *   Row   25   : status / input bar
 */

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>
#include <conio.h>
#include <i86.h>
#include "viewer.h"
#include "render.h"

/* Screen geometry */
#define VIEWER_CONTENT_ROWS 23
#define VIEWER_SEP_ROW      24
#define VIEWER_STATUS_ROW   25

/* Extended key scan codes (returned after 0x00 or 0xE0 prefix) */
#define SCAN_UP    0x48
#define SCAN_DOWN  0x50
#define SCAN_PGUP  0x49
#define SCAN_PGDN  0x51
#define SCAN_HOME  0x47
#define SCAN_END   0x4F

/* Input modes */
#define MODE_NORMAL 0
#define MODE_NUMBER 1
#define MODE_URL    2

/* ---------------------------------------------------------------------------
 * DOS BIOS screen helpers (INT 10h -- no dependency on graph.h)
 * ------------------------------------------------------------------------- */

/* Set cursor position. row and col are 1-based. */
static void dos_gotoxy(int row, int col)
{
    union REGS r;
    r.h.ah = 0x02;
    r.h.bh = 0x00;
    r.h.dh = (unsigned char)(row - 1);
    r.h.dl = (unsigned char)(col - 1);
    int86(0x10, &r, &r);
}

/* Clear entire screen and home cursor. */
static void dos_cls(void)
{
    union REGS r;
    /* Scroll window: AH=06, AL=0 (blank), BH=attr, CX=top-left, DX=bottom-right */
    r.h.ah = 0x06;
    r.h.al = 0x00;
    r.h.bh = 0x07; /* white on black */
    r.h.ch = 0x00;
    r.h.cl = 0x00;
    r.h.dh = 24;
    r.h.dl = 79;
    int86(0x10, &r, &r);
    /* Home cursor */
    dos_gotoxy(1, 1);
}

/* ---------------------------------------------------------------------------
 * Internal drawing helpers
 * ------------------------------------------------------------------------- */

/* Write exactly 80 chars at current cursor position, padding with spaces. */
static void draw_row(const char *text)
{
    unsigned int j;
    unsigned int len = text ? (unsigned int)strlen(text) : 0;
    for (j = 0; j < 80; j++) {
        putch(j < len ? (unsigned char)text[j] : ' ');
    }
}

static void draw_content(const nos_page_buf_t *page, unsigned int top)
{
    unsigned int row;
    unsigned int li;

    for (row = 1; row <= VIEWER_CONTENT_ROWS; row++) {
        li = top + (row - 1);
        dos_gotoxy((int)row, 1);
        if (li < page->count) {
            draw_row(page->lines[li]);
        } else {
            draw_row("");
        }
    }
}

static void draw_separator(void)
{
    unsigned int j;
    dos_gotoxy(VIEWER_SEP_ROW, 1);
    for (j = 0; j < 80; j++) putch('-');
}

static void draw_status(const char *url, unsigned int top, unsigned int total,
                        unsigned int link_count, int mode,
                        const char *ibuf)
{
    char line[81];
    unsigned int url_len;

    line[0] = '\0';

    if (mode == MODE_NUMBER) {
        sprintf(line, " Link: %s  [Enter=follow  Esc=cancel]", ibuf);
    } else if (mode == MODE_URL) {
        /* Truncate displayed URL to fit in 80 cols */
        unsigned int plen = (unsigned int)strlen(" URL: ") +
                            (unsigned int)strlen(ibuf) + 1;
        if (plen <= 80) {
            sprintf(line, " URL: %s_", ibuf);
        } else {
            /* Show tail of input */
            unsigned int tail = 80 - 8; /* " URL: ..._" */
            unsigned int ilen = (unsigned int)strlen(ibuf);
            sprintf(line, " URL: ...%s_", ibuf + ilen - tail);
        }
    } else {
        char pos[12];
        char upart[36];

        /* Scroll position */
        if (total == 0) {
            strcpy(pos, "   0/0  ");
        } else {
            unsigned int bot = top + VIEWER_CONTENT_ROWS;
            if (bot > total) bot = total;
            sprintf(pos, "%4u/%-4u", bot, total);
        }

        /* Truncate URL from the left if too long */
        url_len = url ? (unsigned int)strlen(url) : 0;
        if (url_len > 35) {
            /* Show last 35 chars with ellipsis */
            sprintf(upart, "...%s", url + url_len - 32);
        } else if (url) {
            strcpy(upart, url);
        } else {
            upart[0] = '\0';
        }

        if (link_count > 0) {
            sprintf(line, " %-35s %s  %2u lnk  b u r q",
                    upart, pos, link_count);
        } else {
            sprintf(line, " %-35s %s         b u r q",
                    upart, pos);
        }
    }

    dos_gotoxy(VIEWER_STATUS_ROW, 1);
    draw_row(line);
}

/* ---------------------------------------------------------------------------
 * Full redraw
 * ------------------------------------------------------------------------- */

static void redraw(const nos_page_buf_t *page, unsigned int top,
                   const char *url, unsigned int link_count,
                   int mode, const char *ibuf)
{
    draw_content(page, top);
    draw_separator();
    draw_status(url, top, page->count, link_count, mode, ibuf);
}

/* ---------------------------------------------------------------------------
 * Public entry point
 * ------------------------------------------------------------------------- */

void nos_viewer_run(const nos_page_buf_t *page,
                   const nos_render_ctx_t *links,
                   const char *url,
                   nos_view_result_t *result)
{
    unsigned int top = 0;
    unsigned int max_top;
    unsigned int link_count;
    int mode = MODE_NORMAL;
    char ibuf[512];
    unsigned int ilen = 0;
    int running = 1;

    ibuf[0] = '\0';

    if (result == NULL) return;
    result->action   = NOS_VIEW_QUIT;
    result->link_num = 0;
    result->url[0]   = '\0';

    if (page == NULL) return;

    link_count = (links != NULL) ? links->link_count : 0;

    if (page->count > VIEWER_CONTENT_ROWS) {
        max_top = page->count - VIEWER_CONTENT_ROWS;
    } else {
        max_top = 0;
    }

    dos_cls();
    redraw(page, top, url, link_count, mode, ibuf);

    while (running) {
        int c = getch();

        /* Extended key (arrow keys, PgUp/Dn, Home/End) */
        if (c == 0 || c == 0xE0) {
            int sc = getch();
            switch (sc) {
                case SCAN_UP:
                    if (top > 0) { top--; redraw(page, top, url, link_count, mode, ibuf); }
                    break;
                case SCAN_DOWN:
                    if (top < max_top) { top++; redraw(page, top, url, link_count, mode, ibuf); }
                    break;
                case SCAN_PGUP:
                    if (top >= VIEWER_CONTENT_ROWS) top -= VIEWER_CONTENT_ROWS;
                    else top = 0;
                    redraw(page, top, url, link_count, mode, ibuf);
                    break;
                case SCAN_PGDN:
                    top += VIEWER_CONTENT_ROWS;
                    if (top > max_top) top = max_top;
                    redraw(page, top, url, link_count, mode, ibuf);
                    break;
                case SCAN_HOME:
                    top = 0;
                    redraw(page, top, url, link_count, mode, ibuf);
                    break;
                case SCAN_END:
                    top = max_top;
                    redraw(page, top, url, link_count, mode, ibuf);
                    break;
                default:
                    break;
            }
            continue;
        }

        /* URL input mode */
        if (mode == MODE_URL) {
            if (c == 27) { /* Escape -- cancel */
                mode = MODE_NORMAL;
                ibuf[0] = '\0';
                ilen = 0;
                redraw(page, top, url, link_count, mode, ibuf);
            } else if (c == '\r' || c == '\n') {
                if (ilen > 0) {
                    char tmp[512];
                    if (strncmp(ibuf, "gemini://", 9) == 0) {
                        strncpy(result->url, ibuf, sizeof(result->url) - 1);
                        result->url[sizeof(result->url) - 1] = '\0';
                    } else if (strstr(ibuf, "://") != NULL) {
                        /* unsupported scheme -- cancel */
                        mode = MODE_NORMAL;
                        ibuf[0] = '\0';
                        ilen = 0;
                        redraw(page, top, url, link_count, mode, ibuf);
                        continue;
                    } else {
                        strcpy(tmp, "gemini://");
                        strncat(tmp, ibuf, sizeof(tmp) - 10);
                        tmp[sizeof(tmp) - 1] = '\0';
                        strncpy(result->url, tmp, sizeof(result->url) - 1);
                        result->url[sizeof(result->url) - 1] = '\0';
                    }
                    result->action = NOS_VIEW_URL;
                    running = 0;
                } else {
                    mode = MODE_NORMAL;
                    ilen = 0;
                    redraw(page, top, url, link_count, mode, ibuf);
                }
            } else if (c == '\b' || c == 127) {
                if (ilen > 0) {
                    ibuf[--ilen] = '\0';
                    redraw(page, top, url, link_count, mode, ibuf);
                }
            } else if (c >= 32 && c < 127 && ilen < (unsigned int)sizeof(ibuf) - 1) {
                ibuf[ilen++] = (char)c;
                ibuf[ilen]   = '\0';
                redraw(page, top, url, link_count, mode, ibuf);
            }
            continue;
        }

        /* Number (link) input mode */
        if (mode == MODE_NUMBER) {
            if (c == 27) { /* Escape -- cancel */
                mode = MODE_NORMAL;
                ibuf[0] = '\0';
                ilen = 0;
                redraw(page, top, url, link_count, mode, ibuf);
            } else if (c == '\r' || c == '\n') {
                if (ilen > 0) {
                    unsigned int num = (unsigned int)atoi(ibuf);
                    if (links != NULL && num >= 1 && num <= links->link_count) {
                        result->action   = NOS_VIEW_LINK;
                        result->link_num = num;
                        running = 0;
                    } else {
                        /* Invalid -- cancel */
                        mode = MODE_NORMAL;
                        ibuf[0] = '\0';
                        ilen = 0;
                        redraw(page, top, url, link_count, mode, ibuf);
                    }
                } else {
                    mode = MODE_NORMAL;
                    redraw(page, top, url, link_count, mode, ibuf);
                }
            } else if (c == '\b' || c == 127) {
                if (ilen > 0) {
                    ibuf[--ilen] = '\0';
                    redraw(page, top, url, link_count, mode, ibuf);
                }
                if (ilen == 0) {
                    mode = MODE_NORMAL;
                    redraw(page, top, url, link_count, mode, ibuf);
                }
            } else if (c >= '0' && c <= '9' && ilen < 4) {
                ibuf[ilen++] = (char)c;
                ibuf[ilen]   = '\0';
                redraw(page, top, url, link_count, mode, ibuf);
            }
            continue;
        }

        /* Normal mode */
        switch (tolower(c)) {
            case 'q':
                result->action = NOS_VIEW_QUIT;
                running = 0;
                break;
            case 'b':
                result->action = NOS_VIEW_BACK;
                running = 0;
                break;
            case 'r':
                result->action = NOS_VIEW_RELOAD;
                running = 0;
                break;
            case 'a':
                result->action = NOS_VIEW_BOOKMARK;
                running = 0;
                break;
            case 'u':
                mode = MODE_URL;
                ibuf[0] = '\0';
                ilen = 0;
                redraw(page, top, url, link_count, mode, ibuf);
                break;
            default:
                if (c >= '1' && c <= '9') {
                    mode = MODE_NORMAL; /* ensure clean state */
                    mode = MODE_NUMBER;
                    ibuf[0] = (char)c;
                    ibuf[1] = '\0';
                    ilen = 1;
                    redraw(page, top, url, link_count, mode, ibuf);
                }
                break;
        }
    }

    dos_cls();
}
