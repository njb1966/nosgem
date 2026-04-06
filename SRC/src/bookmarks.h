/* bookmarks.h -- simple bookmarks file (C89)
 */

#ifndef NOS_BOOKMARKS_H
#define NOS_BOOKMARKS_H

#define NOS_BOOKMARKS_PATH "C:\\NOSGEM\\BOOKMARKS.GEM"

#ifdef __cplusplus
extern "C" {
#endif

int nos_bookmarks_add(const char *url, const char *label);

#ifdef __cplusplus
}
#endif

#endif /* NOS_BOOKMARKS_H */
