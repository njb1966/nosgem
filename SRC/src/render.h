/* render.h -- Gemtext renderer for DOS text mode (C89)
 */

#ifndef NOS_RENDER_H
#define NOS_RENDER_H

#define NOS_MAX_LINKS  24
#define NOS_MAX_URL    256
#define NOS_MAX_LABEL  128

/* Page line buffer -- filled during fetch, displayed by viewer */
#define NOS_PAGE_MAX_LINES 300

typedef struct {
    char lines[NOS_PAGE_MAX_LINES][81];
    unsigned int count;
} nos_page_buf_t;

typedef struct {
    char url[NOS_MAX_URL];
    char label[NOS_MAX_LABEL];
} nos_link_t;

typedef struct {
    nos_link_t links[NOS_MAX_LINKS];
    unsigned int link_count;
    unsigned int lines_printed;
    unsigned int page_lines;
    int (*pause_fn)(void *user);
    void *pause_user;
    /* Buffer output mode -- if non-NULL, output goes here instead of stdout */
    nos_page_buf_t *buf;
    char cur_line[81];
    unsigned int cur_col;
} nos_render_ctx_t;

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    nos_render_ctx_t *ctx;
    int in_pre;
    char line[1024];
    unsigned int line_len;
} nos_render_stream_t;

void nos_page_buf_init(nos_page_buf_t *buf);
int  nos_page_buf_add_line(nos_page_buf_t *buf, const char *line);

void nos_render_ctx_init(nos_render_ctx_t *ctx);
void nos_render_stream_init(nos_render_stream_t *st, nos_render_ctx_t *ctx);
int  nos_render_stream_feed(nos_render_stream_t *st, const char *data, unsigned int len);
int  nos_render_stream_flush(nos_render_stream_t *st);
int  nos_render_gemtext(const char *body, unsigned int len, nos_render_ctx_t *ctx);

#ifdef __cplusplus
}
#endif

#endif /* NOS_RENDER_H */
