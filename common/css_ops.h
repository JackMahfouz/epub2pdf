//
// Created by jackisaac on 12/18/26.
//
// private: shared by the sources of this program, it is not part of the public API in include/
//

#ifndef EPUB2PDF_COMMON_CSS_OPS_H
#define EPUB2PDF_COMMON_CSS_OPS_H

#include <stdbool.h>

/* the smallest and the largest font size that is drawn, in points */
#define CSS_FONT_MIN_PT 6
#define CSS_FONT_MAX_PT 36

/* both functions read a list of declarations the way css_map gives it ("color: red; font-weight: bold"),
 * the property name is matched whatever its case, and when it is declared several times the last one counts */

/* the font-weight of the declarations: normal and lighter are not bold, bold and bolder are, so are the
 * numbers from 600 up. false, and *bold untouched, if it is not declared or has a value that is not understood */
bool css_font_weight(const char *decls, bool *bold);

/* the font-size of the declarations in points, between CSS_FONT_MIN_PT and CSS_FONT_MAX_PT.
 * pt and px (3/4 of a point) are absolute, em and % follow parent_pt, rem and the keywords (small, large, ...)
 * follow root_pt, smaller and larger are a step away from parent_pt. false, and *size_pt untouched,
 * if it is not declared or has a value that is not understood */
bool css_font_size(const char *decls, int parent_pt, int root_pt, int *size_pt);

#endif //EPUB2PDF_COMMON_CSS_OPS_H
