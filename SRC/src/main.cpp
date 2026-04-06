/* main.cpp -- Entry point and browser loop for NOSgem (C89)
 *
 * Flow:
 *   1. Initialise mTCP stack and WolfSSL
 *   2. Loop:
 *      a. Fetch current URL into page buffer
 *      b. Run full-screen viewer (arrow-key scrolling)
 *      c. Handle viewer result (follow link / navigate / back / quit)
 */

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <malloc.h>
#include <conio.h>

#include "arp.h"
#include "dns.h"
#include "packet.h"
#include "tcp.h"
#include "tcpsockm.h"
#include "timer.h"
#include "utils.h"

#include "url.h"
#include "gemini.h"
#include "render.h"
#include "viewer.h"
#include "nav.h"
#include "ui.h"
#include "config.h"
#include "bookmarks.h"
extern "C" {
#include "tls_io.h"
}
extern "C" {
#include <wolfssl/ssl.h>
}

static volatile int userAbort = 0;
static void __interrupt __far ctrlBreakHandler( void ) { userAbort = 1; }

static void shutdown_stack( int rc ) {
    Utils::endStack();
    exit( rc );
}

static int is_gemtext( const char *meta ) {
    if ( meta == NULL ) return 0;
    return ( strncmp( meta, "text/gemini", 11 ) == 0 );
}

/* ---------------------------------------------------------------------------
 * Body callback state
 * ------------------------------------------------------------------------- */

typedef struct {
    const nos_gemini_resp_t *resp;
    int decided;
    int is_gem;
    nos_render_ctx_t *rctx;
    nos_render_stream_t *rstream;
    /* Raw (non-gemtext) line accumulator for buffer mode */
    char raw_line[81];
    unsigned int raw_col;
} nos_body_state_t;

static nos_render_ctx_t g_links;
static nos_render_stream_t g_stream;
/* g_page is heap-allocated to avoid DGROUP overflow (large model 64KB limit) */
static nos_page_buf_t *g_page_ptr = NULL;

/* ---------------------------------------------------------------------------
 * Streaming body callback -- routes chunks into page buffer or stdout
 * ------------------------------------------------------------------------- */

static int body_cb( const char *chunk, unsigned int len, void *user ) {
    nos_body_state_t *st = (nos_body_state_t *)user;
    unsigned int i;

    if ( st == NULL || st->resp == NULL ) return -1;

    if ( !st->decided ) {
        st->decided = 1;
        st->is_gem  = is_gemtext( st->resp->meta );
        if ( st->is_gem ) {
            nos_render_stream_init( st->rstream, st->rctx );
        }
    }

    if ( st->is_gem ) {
        return nos_render_stream_feed( st->rstream, chunk, len );
    }

    /* Non-gemtext: buffer line-by-line if in buf mode, else raw stdout */
    if ( st->rctx && st->rctx->buf ) {
        for ( i = 0; i < len; i++ ) {
            char c = chunk[i];
            if ( c == '\r' ) continue;
            if ( c == '\n' ) {
                nos_page_buf_add_line( st->rctx->buf, st->raw_line );
                st->raw_col = 0;
                st->raw_line[0] = '\0';
            } else if ( st->raw_col < 80 ) {
                st->raw_line[st->raw_col++] = c;
                st->raw_line[st->raw_col]   = '\0';
            }
        }
    } else {
        if ( fwrite( chunk, 1, len, stdout ) != len ) return -1;
    }
    return 0;
}

/* ---------------------------------------------------------------------------
 * Fetch a remote Gemini URL into g_page / g_links
 * ------------------------------------------------------------------------- */

static int fetch_to_buf( const nos_url_t *url, nos_render_ctx_t *ctx,
                         nos_page_buf_t *page ) {
    nos_gemini_resp_t resp;
    nos_gemini_err_t  err;
    unsigned int bodyLen = 0;
    nos_body_state_t bodyState;
    char errmsg[128];

    nos_page_buf_init( page );
    nos_render_ctx_init( ctx );
    ctx->buf = page;

    bodyState.resp    = &resp;
    bodyState.decided = 0;
    bodyState.is_gem  = 0;
    bodyState.rctx    = ctx;
    bodyState.rstream = &g_stream;
    bodyState.raw_col = 0;
    bodyState.raw_line[0] = '\0';

    resp.status  = 0;
    resp.meta[0] = '\0';

    if ( nos_gemini_request_stream( url, &resp, body_cb,
                                    &bodyState, &bodyLen, &err ) != 0 ) {
        sprintf( errmsg, "  Error: %s",
                 err.msg[0] ? err.msg : "request failed" );
        nos_page_buf_add_line( page, "" );
        nos_page_buf_add_line( page, errmsg );
        nos_page_buf_add_line( page, "" );
        return -1;
    }

    /* Flush any partial gemtext line */
    if ( bodyState.is_gem ) {
        nos_render_stream_flush( bodyState.rstream );
    }

    /* Flush any partial raw line */
    if ( !bodyState.is_gem && bodyState.raw_col > 0 ) {
        nos_page_buf_add_line( page, bodyState.raw_line );
    }

    /* For non-success status codes, show status in the buffer */
    if ( resp.status < 20 || resp.status >= 30 ) {
        char statusline[128];
        nos_page_buf_add_line( page, "" );
        sprintf( statusline, "  Status: %d", resp.status );
        nos_page_buf_add_line( page, statusline );
        if ( resp.meta[0] ) {
            char metaline[256];
            sprintf( metaline, "  %s", resp.meta );
            nos_page_buf_add_line( page, metaline );
        }
        nos_page_buf_add_line( page, "" );
    }

    return 0;
}

/* ---------------------------------------------------------------------------
 * Load a local .GEM file into the page buffer
 * ------------------------------------------------------------------------- */

static int file_to_buf( const char *path, nos_render_ctx_t *ctx,
                        nos_page_buf_t *page ) {
    FILE *f;
    char buf[512];
    unsigned int nread;
    nos_render_stream_t st;

    if ( path == NULL || ctx == NULL || page == NULL ) return -1;

    nos_page_buf_init( page );
    nos_render_ctx_init( ctx );
    ctx->buf = page;

    f = fopen( path, "r" );
    if ( f == NULL ) {
        nos_page_buf_add_line( page, "" );
        nos_page_buf_add_line( page, "  (file not found)" );
        nos_page_buf_add_line( page, "" );
        return -1;
    }

    nos_render_stream_init( &st, ctx );
    while ( (nread = (unsigned int)fread( buf, 1, sizeof( buf ), f )) > 0 ) {
        if ( nos_render_stream_feed( &st, buf, nread ) != 0 ) break;
    }
    (void)nos_render_stream_flush( &st );
    fclose( f );
    return 0;
}

/* ---------------------------------------------------------------------------
 * Build a printable URL string from a nos_url_t
 * ------------------------------------------------------------------------- */

static void make_url_str( const nos_url_t *url, char *out, unsigned int outMax ) {
    if ( out == NULL || outMax == 0 || url == NULL ) return;
    out[0] = '\0';
    if ( strcmp( url->host, "local" ) == 0 ) {
        strncpy( out, url->path, outMax - 1 );
        out[outMax - 1] = '\0';
        return;
    }
    if ( strlen( "gemini://" ) + strlen( url->host ) +
         strlen( url->path ) + 16 >= outMax ) return;
    strcat( out, "gemini://" );
    strcat( out, url->host );
    if ( url->port != 1965 ) {
        char portbuf[16];
        sprintf( portbuf, ":%u", url->port );
        strcat( out, portbuf );
    }
    strcat( out, url->path );
}

/* ---------------------------------------------------------------------------
 * Heap trace (enabled by NOS_HEAP_TRACE env var)
 * ------------------------------------------------------------------------- */

static void heap_trace( const char *tag ) {
    int rc;
    if ( getenv( "NOS_HEAP_TRACE" ) == NULL ) return;
    rc = _heapchk();
    printf( "Heap %s: %s\n", tag, (rc == _HEAPOK) ? "OK" : "BAD" );
}

/* ---------------------------------------------------------------------------
 * Entry point
 * ------------------------------------------------------------------------- */

int main( int argc, char *argv[] ) {
    nos_url_t    current;
    nos_url_t    next;
    nos_nav_t   *history;
    nos_config_t cfg;
    int          running = 1;

    (void)argc;
    (void)argv;

    if ( Utils::parseEnv() != 0 ) {
        fprintf( stderr, "Failed to read mTCP config (MTCPCFG not set?)\n" );
        return 1;
    }

    if ( Utils::initStack( 1, TCP_SOCKET_RING_SIZE,
                           ctrlBreakHandler, ctrlBreakHandler ) ) {
        fprintf( stderr, "Failed to initialise TCP/IP stack\n" );
        return 1;
    }

    heap_trace( "after initStack" );

    nos_config_defaults( &cfg );
    (void)nos_config_load( &cfg );

    if ( nos_url_parse( cfg.home, &current ) != 0 ) {
        /* Fall back to a safe local home page */
        memset( &current, 0, sizeof( current ) );
        strcpy( current.host, "local" );
        strcpy( current.path, "/homepage" );
        current.port = 0;
    }

    if ( nos_tls_init() != 0 ) {
        fprintf( stderr, "Failed to initialise WolfSSL\n" );
        shutdown_stack( 1 );
    }
    heap_trace( "after tls init" );

    history = (nos_nav_t *)malloc( sizeof( *history ) );
    if ( history == NULL ) {
        fprintf( stderr, "Out of memory (history)\n" );
        shutdown_stack( 1 );
    }
    nos_nav_init( history );

    g_page_ptr = (nos_page_buf_t *)malloc( sizeof( nos_page_buf_t ) );
    if ( g_page_ptr == NULL ) {
        fprintf( stderr, "Out of memory (page buffer)\n" );
        shutdown_stack( 1 );
    }

    /* -----------------------------------------------------------------------
     * Main browser loop
     * --------------------------------------------------------------------- */

    while ( running ) {
        char url_str[600];
        nos_view_result_t vres;
        int is_local;

        userAbort = 0;

        make_url_str( &current, url_str, sizeof( url_str ) );

        is_local = ( strcmp( current.host, "local" ) == 0 );

        /* Show loading indicator */
        if ( is_local ) {
            printf( "Loading %s...\n", url_str );
            file_to_buf( current.path[1] == 'h' ?  /* /homepage vs /bookmarks */
                         NOS_HOMEPAGE_PATH : NOS_BOOKMARKS_PATH,
                         &g_links, g_page_ptr );
        } else {
            printf( "Connecting to %s...\n", current.host );
            fetch_to_buf( &current, &g_links, g_page_ptr );
        }

        heap_trace( "after fetch" );

        /* Run viewer */
        nos_viewer_run( g_page_ptr, &g_links, url_str, &vres );

        /* Handle result */
        switch ( vres.action ) {

            case NOS_VIEW_QUIT:
                running = 0;
                break;

            case NOS_VIEW_BACK:
                if ( nos_nav_pop( history, &next ) == 0 ) {
                    current = next;
                }
                break;

            case NOS_VIEW_RELOAD:
                /* Re-fetch the same URL -- just continue the loop */
                break;

            case NOS_VIEW_LINK: {
                unsigned int idx = vres.link_num;
                if ( idx >= 1 && idx <= g_links.link_count ) {
                    if ( nos_url_resolve( &current,
                                         g_links.links[idx - 1].url,
                                         &next ) == 0 ) {
                        nos_nav_push( history, &current );
                        current = next;
                    }
                }
                break;
            }

            case NOS_VIEW_URL: {
                nos_url_t parsed;
                int ok = nos_url_parse( vres.url, &parsed );
                if ( ok != 0 ) {
                    /* Try prepending gemini:// */
                    char tmp[520];
                    strcpy( tmp, "gemini://" );
                    strncat( tmp, vres.url, sizeof( tmp ) - 10 );
                    tmp[sizeof( tmp ) - 1] = '\0';
                    ok = nos_url_parse( tmp, &parsed );
                }
                if ( ok == 0 ) {
                    nos_nav_push( history, &current );
                    current = parsed;
                }
                break;
            }

            case NOS_VIEW_BOOKMARK: {
                char label[128];
                /* Prompt for label */
                printf( "\nURL: %s\n", url_str );
                if ( nos_ui_prompt( "Label (optional): ",
                                    label, sizeof( label ) ) == 0 ) {
                    if ( nos_bookmarks_add( url_str, label ) == 0 ) {
                        printf( "Bookmarked.\n" );
                    } else {
                        printf( "Failed to write bookmarks file.\n" );
                    }
                }
                printf( "Press any key...\n" );
                (void)getch();
                break;
            }
        }
    }

    /* Cleanup */
    heap_trace( "before cleanup" );

    if ( getenv( "NOS_SKIP_WOLFSSL_CLEANUP" ) == NULL ) {
        wolfSSL_Cleanup();
    }

    heap_trace( "before endStack" );
    shutdown_stack( 0 );
    return 0;
}
