/* viewer.h -- Full-screen paged Gemini viewer for DOS (C89)
 *
 * Displays a nos_page_buf_t with arrow-key scrolling.
 * Returns a nos_view_result_t describing what the user wants to do next.
 *
 * Key bindings inside the viewer:
 *   Arrow Up / Down   -- scroll one line
 *   Page Up / Down    -- scroll one screen
 *   Home / End        -- jump to top / bottom
 *   1-9 then Enter    -- follow link by number
 *   Backspace         -- cancel number entry
 *   u                 -- enter a URL to navigate to
 *   b                 -- go back
 *   r                 -- reload current page
 *   a                 -- bookmark current page
 *   q                 -- quit
 */

#ifndef NOS_VIEWER_H
#define NOS_VIEWER_H

#include "render.h"
#include "url.h"

typedef enum {
    NOS_VIEW_QUIT     = 0,
    NOS_VIEW_BACK     = 1,
    NOS_VIEW_RELOAD   = 2,
    NOS_VIEW_LINK     = 3,  /* follow link; .link_num is 1-based index */
    NOS_VIEW_URL      = 4,  /* navigate to URL in .url */
    NOS_VIEW_BOOKMARK = 5   /* bookmark current page */
} nos_view_action_t;

typedef struct {
    nos_view_action_t action;
    unsigned int link_num;  /* NOS_VIEW_LINK only */
    char url[512];          /* NOS_VIEW_URL only */
} nos_view_result_t;

#ifdef __cplusplus
extern "C" {
#endif

/*
 * nos_viewer_run -- enter the full-screen viewer.
 * Blocks until the user takes an action, then fills result and returns.
 *
 *   page    -- the buffered page to display
 *   links   -- render context holding the link table
 *   url     -- current URL string (for status bar display)
 *   result  -- filled on return
 */
void nos_viewer_run(const nos_page_buf_t *page,
                   const nos_render_ctx_t *links,
                   const char *url,
                   nos_view_result_t *result);

#ifdef __cplusplus
}
#endif

#endif /* NOS_VIEWER_H */
