/* render.c -- Gemtext renderer for DOS text mode (C89)
 *
 * Output abstraction: when ctx->buf is non-NULL, output goes into the page
 * line buffer instead of stdout.  The viewer then displays the buffer with
 * arrow-key scrolling.  When ctx->buf is NULL the old stdout path is used.
 */

#include <stdio.h>
#include <string.h>
#include <conio.h>
#include "render.h"
#include "gemtext.h"

#define NOS_WRAP_COLS 79

/* ---------------------------------------------------------------------------
 * Page buffer helpers
 * ------------------------------------------------------------------------- */

void nos_page_buf_init(nos_page_buf_t *buf)
{
    if (buf == NULL) return;
    buf->count = 0;
}

int nos_page_buf_add_line(nos_page_buf_t *buf, const char *line)
{
    unsigned int len;
    if (buf == NULL) return -1;
    if (buf->count >= NOS_PAGE_MAX_LINES) return -1;
    len = line ? (unsigned int)strlen(line) : 0;
    if (len > 80) len = 80;
    if (line) {
        memcpy(buf->lines[buf->count], line, len);
    }
    buf->lines[buf->count][len] = '\0';
    buf->count++;
    return 0;
}

/* ---------------------------------------------------------------------------
 * Output abstraction -- ctx_ helpers
 * When ctx->buf is set, characters accumulate in ctx->cur_line.
 * A newline flushes cur_line into the buffer.
 * ------------------------------------------------------------------------- */

static void ctx_newline(nos_render_ctx_t *ctx)
{
    if (ctx && ctx->buf) {
        ctx->cur_line[ctx->cur_col] = '\0';
        nos_page_buf_add_line(ctx->buf, ctx->cur_line);
        ctx->cur_col = 0;
        ctx->cur_line[0] = '\0';
    } else {
        fputc('\n', stdout);
    }
}

static void ctx_putchar(nos_render_ctx_t *ctx, char c)
{
    if (c == '\n') {
        ctx_newline(ctx);
        return;
    }
    if (ctx && ctx->buf) {
        if (ctx->cur_col < 80) {
            ctx->cur_line[ctx->cur_col++] = c;
        }
    } else {
        fputc(c, stdout);
    }
}

static void ctx_puts(nos_render_ctx_t *ctx, const char *s)
{
    if (s == NULL) return;
    while (*s) {
        ctx_putchar(ctx, *s++);
    }
}

/* ---------------------------------------------------------------------------
 * Paging (stdout mode only -- buffer mode never pauses)
 * ------------------------------------------------------------------------- */

static int default_pause(void *user)
{
    (void)user;
    fputs("\n--- More --- press any key ---", stdout);
    (void)getch();
    fputs("\r                              \r", stdout);
    return 0;
}

static void render_line_break(nos_render_ctx_t *ctx)
{
    if (ctx == NULL) return;
    ctx->lines_printed++;
    /* In buffer mode, never pause -- collect all lines */
    if (ctx->buf) return;
    if (ctx->page_lines > 0 && ctx->lines_printed >= ctx->page_lines) {
        if (ctx->pause_fn) {
            ctx->pause_fn(ctx->pause_user);
        } else {
            default_pause(NULL);
        }
        ctx->lines_printed = 0;
    }
}

/* ---------------------------------------------------------------------------
 * Word-wrapped output
 * ------------------------------------------------------------------------- */

static void print_wrapped(nos_render_ctx_t *ctx, const char *prefix,
                          const char *text)
{
    unsigned int col = 0;
    const char *p = text;
    char word[256];

    if (prefix && *prefix) {
        ctx_puts(ctx, prefix);
        col = (unsigned int)strlen(prefix);
    }

    while (*p) {
        unsigned int wlen;

        while (*p == ' ' || *p == '\t') p++;
        if (*p == '\0') break;

        wlen = 0;
        while (p[wlen] != '\0' && p[wlen] != ' ' && p[wlen] != '\t') {
            if (wlen + 1 < sizeof(word)) word[wlen] = p[wlen];
            wlen++;
        }
        if (wlen >= sizeof(word)) wlen = (unsigned int)sizeof(word) - 1;
        word[wlen] = '\0';

        if (col == 0 && prefix && *prefix) {
            ctx_puts(ctx, prefix);
            col = (unsigned int)strlen(prefix);
        }

        if (col + (col ? 1u : 0u) + wlen > NOS_WRAP_COLS) {
            ctx_newline(ctx);
            render_line_break(ctx);
            if (prefix && *prefix) {
                ctx_puts(ctx, prefix);
                col = (unsigned int)strlen(prefix);
            } else {
                col = 0;
            }
        } else if (col > 0) {
            ctx_putchar(ctx, ' ');
            col++;
        }

        ctx_puts(ctx, word);
        col += wlen;
        p += wlen;
    }
    ctx_newline(ctx);
    render_line_break(ctx);
}

/* ---------------------------------------------------------------------------
 * Link tracking
 * ------------------------------------------------------------------------- */

static void add_link(nos_render_ctx_t *ctx, const char *url, const char *label)
{
    if (ctx == NULL) return;
    if (ctx->link_count >= NOS_MAX_LINKS) return;

    strncpy(ctx->links[ctx->link_count].url, url,
            sizeof(ctx->links[ctx->link_count].url) - 1);
    ctx->links[ctx->link_count].url[sizeof(ctx->links[ctx->link_count].url) - 1]
        = '\0';

    strncpy(ctx->links[ctx->link_count].label, label,
            sizeof(ctx->links[ctx->link_count].label) - 1);
    ctx->links[ctx->link_count].label[sizeof(ctx->links[ctx->link_count].label) - 1]
        = '\0';

    ctx->link_count++;
}

/* ---------------------------------------------------------------------------
 * Line renderer
 * ------------------------------------------------------------------------- */

static int render_parsed(const nos_gemtext_line_t *parsed, nos_render_ctx_t *ctx)
{
    switch (parsed->type) {
        case NOS_GEMTEXT_H1:
            /* Blank line before H1 only if we have already printed content */
            if (ctx && ctx->lines_printed > 0) {
                ctx_newline(ctx);
                render_line_break(ctx);
            }
            print_wrapped(ctx, "# ", parsed->text);
            break;

        case NOS_GEMTEXT_H2:
            print_wrapped(ctx, "## ", parsed->text);
            break;

        case NOS_GEMTEXT_H3:
            print_wrapped(ctx, "### ", parsed->text);
            break;

        case NOS_GEMTEXT_LINK: {
            char label[NOS_MAX_LABEL];
            char prefix[16];
            if (parsed->text[0]) {
                strncpy(label, parsed->text, sizeof(label) - 1);
                label[sizeof(label) - 1] = '\0';
            } else {
                strncpy(label, parsed->url, sizeof(label) - 1);
                label[sizeof(label) - 1] = '\0';
            }
            add_link(ctx, parsed->url, label);
            sprintf(prefix, "[%u] ", ctx->link_count);
            print_wrapped(ctx, prefix, label);
            break;
        }

        case NOS_GEMTEXT_LIST:
            print_wrapped(ctx, "* ", parsed->text);
            break;

        case NOS_GEMTEXT_QUOTE:
            print_wrapped(ctx, "> ", parsed->text);
            break;

        case NOS_GEMTEXT_PREFORMAT:
            if (parsed->text[0] == '\0') {
                ctx_newline(ctx);
                render_line_break(ctx);
            } else {
                ctx_puts(ctx, parsed->text);
                ctx_newline(ctx);
                render_line_break(ctx);
            }
            break;

        case NOS_GEMTEXT_TEXT:
        default:
            print_wrapped(ctx, "", parsed->text);
            break;
    }
    return 0;
}

/* ---------------------------------------------------------------------------
 * Public API
 * ------------------------------------------------------------------------- */

void nos_render_ctx_init(nos_render_ctx_t *ctx)
{
    if (ctx == NULL) return;
    ctx->link_count   = 0;
    ctx->lines_printed = 0;
    ctx->page_lines   = 0;
    ctx->pause_fn     = NULL;
    ctx->pause_user   = NULL;
    ctx->buf          = NULL;
    ctx->cur_col      = 0;
    ctx->cur_line[0]  = '\0';
}

void nos_render_stream_init(nos_render_stream_t *st, nos_render_ctx_t *ctx)
{
    if (st == NULL) return;
    st->ctx      = ctx;
    st->in_pre   = 0;
    st->line_len = 0;
    if (ctx) {
        ctx->link_count    = 0;
        ctx->lines_printed = 0;
        ctx->cur_col       = 0;
        ctx->cur_line[0]   = '\0';
    }
}

int nos_render_stream_feed(nos_render_stream_t *st, const char *data,
                           unsigned int len)
{
    unsigned int i;
    nos_gemtext_line_t parsed;

    if (st == NULL || data == NULL || st->ctx == NULL) return -1;

    for (i = 0; i < len; i++) {
        char c = data[i];
        if (c == '\r') continue;
        if (c == '\n') {
            st->line[st->line_len] = '\0';
            if (nos_gemtext_parse_line(st->line, &st->in_pre, &parsed) != 0)
                return -1;
            if (render_parsed(&parsed, st->ctx) != 0) return -1;
            st->line_len = 0;
        } else {
            if (st->line_len + 1 >= sizeof(st->line)) return -1;
            st->line[st->line_len++] = c;
        }
    }
    return 0;
}

int nos_render_stream_flush(nos_render_stream_t *st)
{
    nos_gemtext_line_t parsed;

    if (st == NULL || st->ctx == NULL) return -1;
    if (st->line_len == 0) return 0;

    st->line[st->line_len] = '\0';
    if (nos_gemtext_parse_line(st->line, &st->in_pre, &parsed) != 0) return -1;
    if (render_parsed(&parsed, st->ctx) != 0) return -1;

    /* Flush any partial line remaining in cur_line (buf mode) */
    if (st->ctx->buf && st->ctx->cur_col > 0) {
        ctx_newline(st->ctx);
    }

    st->line_len = 0;
    return 0;
}

int nos_render_gemtext(const char *body, unsigned int len, nos_render_ctx_t *ctx)
{
    nos_render_stream_t st;
    if (body == NULL || ctx == NULL) return -1;
    nos_render_stream_init(&st, ctx);
    if (nos_render_stream_feed(&st, body, len) != 0) return -1;
    return nos_render_stream_flush(&st);
}
