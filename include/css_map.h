//
// Created by jackisaac on 12/17/26.
//

#ifndef EPUB2PDF_CSS_MAP_H
#define EPUB2PDF_CSS_MAP_H

#include <stdbool.h>

/* a css file larger than this is refused */
#define CSS_MAX_BYTES (4 * 1024 * 1024)  // 4MB

/* parses the css file and adds its rules to the map, it can be called once per css file of the epub.
 * a selector found again gets the new declarations appended, so the last one wins.
 * only the selectors a style attribute can express are kept: *, tag, .class, #id, tag.class and
 * tag#id (a comma separated list is split). everything else is skipped: combinators, pseudo classes
 * and elements, attribute selectors, and every @ rule (@media, @font-face, @import...).
 * returns false if the file cannot be read or the memory runs out */
bool load_css_map(const char *css_path);

/* returns the declarations mapped to the selector, like "color: red; margin: 0" (no trailing ';'),
 * or NULL if there is none. the selector is written the way the map keeps it: the tag lower case,
 * as in "p", ".note", "#top", "p.note", "p#top" or "*".
 * the string is owned by the map and valid until the map changes */
const char *lookup_css_rule(const char *selector);

/* releases every rule and the hashtable, safe to call when nothing is loaded */
void clear_css_map(void);

#endif //EPUB2PDF_CSS_MAP_H
