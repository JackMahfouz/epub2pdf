//
// Created by jackisaac on 12/18/26.
//
// the rendered files are read as a stream, block by block, and go through three small stages:
//   scan_*   a state machine that tells the markup from the text, byte by byte, so a tag or an utf-8
//            character cut by the end of a block is simply continued by the next one
//   word_*   the text is cut in words and the words are put on lines of the width of the page
//   pdf_*    the lines are written to the content stream of the page, and the pages to the file
// nothing keeps more than one page in memory, whatever the size of the book
//

#include <pdf.h>
#include <common/encoding.h>
#include <common/html_ops.h>
#include <common/macros.h>
#include <common/memory_ops.h>
#include <epub.h>
#include <ctype.h>
#include <dirent.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* A4 in points, the text is kept inside the margin */
#define PAGE_WIDTH 595
#define PAGE_HEIGHT 842
#define MARGIN 56
#define TEXT_WIDTH (PAGE_WIDTH - 2 * MARGIN)

#define BODY_SIZE 11

/* the content stream of a page is built in memory, its length has to be written before it */
#define PAGE_BUF_BYTES (64 * 1024)

#define TAG_NAME_MAX 32
#define ENTITY_MAX 12
#define WORD_MAX 256
#define LINE_BYTES 512
#define DIR_DEPTH_MAX 32

static_assert(LINE_BYTES > WORD_MAX, "a word must always fit on an empty line");

/* object numbers: the fonts, the pages tree and the catalog have fixed ones,
 * the content stream and the page object of page i follow each other after them */
#define OBJ_CATALOG 1
#define OBJ_PAGES 2
#define OBJ_FONT 3          /* regular, then bold */
#define OBJ_FIRST_PAGE 5
#define CONTENT_OBJ(i) ((size_t)OBJ_FIRST_PAGE + 2 * (i))
#define PAGE_OBJ(i) (CONTENT_OBJ(i) + 1)

enum { FONT_REGULAR, FONT_BOLD };

static const char *const font_names[] = {"Helvetica", "Helvetica-Bold"};

/* advance width of the codes 32 to 255 of WinAnsiEncoding, in thousandths of the font size.
 * taken from the Adobe core font metrics of Helvetica and Helvetica-Bold, 0 is a code without a glyph */
static const unsigned short widths[2][224] = {
    {
         278,  278,  355,  556,  556,  889,  667,  191,  333,  333,  389,  584,  278,  333,  278,  278,
         556,  556,  556,  556,  556,  556,  556,  556,  556,  556,  278,  278,  584,  584,  584,  556,
        1015,  667,  667,  722,  722,  667,  611,  778,  722,  278,  500,  667,  556,  833,  722,  778,
         667,  778,  722,  667,  611,  722,  667,  944,  667,  667,  611,  278,  278,  278,  469,  556,
         333,  556,  556,  500,  556,  556,  278,  556,  556,  222,  222,  500,  222,  833,  556,  556,
         556,  556,  333,  500,  278,  556,  500,  722,  500,  500,  500,  334,  260,  334,  584,    0,
         556,    0,  222,  556,  333, 1000,  556,  556,  333, 1000,  667,  333, 1000,    0,  611,    0,
           0,  222,  222,  333,  333,  350,  556, 1000,  333, 1000,  500,  333,  944,    0,  500,  667,
         278,  333,  556,  556,  556,  556,  260,  556,  333,  737,  370,  556,  584,  333,  737,  333,
         400,  584,  333,  333,  333,  556,  537,  278,  333,  333,  365,  556,  834,  834,  834,  611,
         667,  667,  667,  667,  667,  667, 1000,  722,  667,  667,  667,  667,  278,  278,  278,  278,
         722,  722,  778,  778,  778,  778,  778,  584,  778,  722,  722,  722,  722,  667,  667,  611,
         556,  556,  556,  556,  556,  556,  889,  500,  556,  556,  556,  556,  278,  278,  278,  278,
         556,  556,  556,  556,  556,  556,  556,  584,  611,  556,  556,  556,  556,  500,  556,  500,
    },
    {
         278,  333,  474,  556,  556,  889,  722,  238,  333,  333,  389,  584,  278,  333,  278,  278,
         556,  556,  556,  556,  556,  556,  556,  556,  556,  556,  333,  333,  584,  584,  584,  611,
         975,  722,  722,  722,  722,  667,  611,  778,  722,  278,  556,  722,  611,  833,  722,  778,
         667,  778,  722,  667,  611,  722,  667,  944,  667,  667,  611,  333,  278,  333,  584,  556,
         333,  556,  611,  556,  611,  556,  333,  611,  611,  278,  278,  556,  278,  889,  611,  611,
         611,  611,  389,  556,  333,  611,  556,  778,  556,  556,  500,  389,  280,  389,  584,    0,
         556,    0,  278,  556,  500, 1000,  556,  556,  333, 1000,  667,  333, 1000,    0,  611,    0,
           0,  278,  278,  500,  500,  350,  556, 1000,  333, 1000,  556,  333,  944,    0,  500,  667,
         278,  333,  556,  556,  556,  556,  280,  556,  333,  737,  370,  556,  584,  333,  737,  333,
         400,  584,  333,  333,  333,  611,  556,  278,  333,  333,  365,  556,  834,  834,  834,  611,
         722,  722,  722,  722,  722,  722, 1000,  722,  667,  667,  667,  667,  278,  278,  278,  278,
         722,  722,  778,  778,  778,  778,  778,  584,  778,  722,  722,  722,  722,  667,  667,  611,
         556,  556,  556,  556,  556,  556,  889,  556,  556,  556,  556,  556,  278,  278,  278,  278,
         611,  611,  611,  611,  611,  611,  611,  584,  611,  611,  611,  611,  611,  556,  611,  556,
    },
};

static_assert(ARRAY_LEN(widths[0]) == 256 - 32, "the widths are those of the codes 32 to 255");

/* sizes of the headings h1 to h6, they are written in bold */
static const int heading_sizes[] = {20, 17, 15, 13, 12, 11};

/* characters outside of Latin-1 that WinAnsiEncoding has, unicode code point and code */
static const struct {
    unsigned cp;
    unsigned char code;
} winansi_extra[] = {
    {0x20AC, 0x80}, {0x201A, 0x82}, {0x0192, 0x83}, {0x201E, 0x84}, {0x2026, 0x85}, {0x2020, 0x86}, {0x2021, 0x87},
    {0x02C6, 0x88}, {0x2030, 0x89}, {0x0160, 0x8A}, {0x2039, 0x8B}, {0x0152, 0x8C}, {0x017D, 0x8E}, {0x2018, 0x91},
    {0x2019, 0x92}, {0x201C, 0x93}, {0x201D, 0x94}, {0x2022, 0x95}, {0x2013, 0x96}, {0x2014, 0x97}, {0x02DC, 0x98},
    {0x2122, 0x99}, {0x0161, 0x9A}, {0x203A, 0x9B}, {0x0153, 0x9C}, {0x017E, 0x9E}, {0x0178, 0x9F},
};

/* the named entities worth knowing, the xml ones and the ones a typical ebook uses. every character can also be
 * written in utf-8 or as a numeric reference, those are always understood */
static const struct {
    const char *name;
    unsigned cp;
} entities[] = {
    {"amp", '&'}, {"lt", '<'}, {"gt", '>'}, {"quot", '"'}, {"apos", '\''}, {"nbsp", 0xA0}, {"shy", 0xAD},
    {"ndash", 0x2013}, {"mdash", 0x2014}, {"lsquo", 0x2018}, {"rsquo", 0x2019}, {"ldquo", 0x201C},
    {"rdquo", 0x201D}, {"hellip", 0x2026}, {"bull", 0x2022}, {"middot", 0xB7}, {"copy", 0xA9}, {"reg", 0xAE},
    {"trade", 0x2122}, {"laquo", 0xAB}, {"raquo", 0xBB}, {"deg", 0xB0}, {"times", 0xD7}, {"euro", 0x20AC},
    {"pound", 0xA3}, {"ensp", 0x2002}, {"emsp", 0x2003}, {"thinsp", 0x2009},
};

typedef enum {
    BLOCK_NONE,     /* inline element, the text goes on */
    BLOCK_LINE,     /* the text goes on a new line */
    BLOCK_PARA,     /* a new line, and some space around */
    BLOCK_CELL      /* a table cell, the text goes on next to the previous one */
} block_t;

static const struct {
    const char *name;
    block_t kind;
} blocks[] = {
    {"p", BLOCK_PARA}, {"blockquote", BLOCK_PARA}, {"ul", BLOCK_PARA}, {"ol", BLOCK_PARA}, {"dl", BLOCK_PARA},
    {"table", BLOCK_PARA}, {"pre", BLOCK_PARA}, {"figure", BLOCK_PARA}, {"hr", BLOCK_PARA},
    {"br", BLOCK_LINE}, {"div", BLOCK_LINE}, {"li", BLOCK_LINE}, {"tr", BLOCK_LINE}, {"dt", BLOCK_LINE},
    {"dd", BLOCK_LINE}, {"section", BLOCK_LINE}, {"article", BLOCK_LINE}, {"aside", BLOCK_LINE},
    {"header", BLOCK_LINE}, {"footer", BLOCK_LINE}, {"nav", BLOCK_LINE}, {"main", BLOCK_LINE},
    {"body", BLOCK_LINE}, {"html", BLOCK_LINE}, {"address", BLOCK_LINE}, {"caption", BLOCK_LINE},
    {"figcaption", BLOCK_LINE}, {"form", BLOCK_LINE}, {"fieldset", BLOCK_LINE},
    {"td", BLOCK_CELL}, {"th", BLOCK_CELL},
};


/* the pdf being written */
typedef struct {
    FILE *out;
    bool ok;                /* false after the first error, nothing is written any more */
    size_t written;         /* bytes written to out, so the offset of what comes next */
    size_t *offsets;        /* offset of every object, by object number, for the xref table */
    size_t offsets_cap;
    size_t pages;           /* pages written */
    bool page_open;         /* a page is being filled in page[] */
    int y;                  /* baseline of the last line of the open page */
    size_t page_len;
    char page[PAGE_BUF_BYTES];
} pdf_t;

typedef enum {
    ST_TEXT,        /* between the tags */
    ST_ENTITY,      /* after a '&' */
    ST_LT,          /* after a '<', the next byte tells what comes */
    ST_TAG_NAME,    /* reading the name of a tag */
    ST_TAG,         /* inside a tag, its attributes are not needed */
    ST_QUOTE,       /* inside the value of an attribute, it can hold a '>' or a whole base64 image */
    ST_BANG,        /* after "<!", a comment or a declaration */
    ST_DECL,        /* a declaration or "<?xml ?>", up to the '>' */
    ST_COMMENT      /* a comment, up to the "-->" */
} scan_state_t;

/* the reading of one document, and the line being built from its text */
typedef struct {
    pdf_t *pdf;
    scan_state_t state;

    char name[TAG_NAME_MAX];    /* lower case name of the tag being read */
    size_t name_len;
    bool closing;               /* </name> */
    bool slash;                 /* the tag ends with "/>" */
    char quote;
    int dashes;
    char skip[TAG_NAME_MAX];    /* element whose content is not drawn (head, script, ...), empty if none */

    char entity[ENTITY_MAX];
    size_t entity_len;

    unsigned cp;                /* utf-8 character being decoded */
    unsigned cp_min;            /* the smallest value its length can stand for, a smaller one is not valid */
    int cp_left;                /* continuation bytes it still needs */

    int pre_depth;              /* inside <pre>, the white space is kept */
    int font;
    int size;

    unsigned char word[WORD_MAX];
    size_t word_len;
    int word_w;
    unsigned char line[LINE_BYTES];
    size_t line_len;
    int line_w;
    bool gap;                   /* leave some space before the next line */
} scan_t;

/* pdf output */

static void pdf_write(pdf_t *pdf, const void *data, size_t n) {
    if (!pdf->ok) {
        return;
    }
    if (fwrite(data, 1, n, pdf->out) != n) {
        perror("write pdf");
        pdf->ok = false;
        return;
    }
    pdf->written += n;
}

__attribute__((format(printf, 2, 3)))
static void pdf_printf(pdf_t *pdf, const char *fmt, ...) {
    char text[256];
    va_list args;
    va_start(args, fmt);
    int n = vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);
    if (n < 0 || (size_t)n >= sizeof(text)) {
        fprintf(stderr, "pdf: internal text too long\n");
        pdf->ok = false;
        return;
    }
    pdf_write(pdf, text, (size_t)n);
}

/* opens the object num, remembering where it starts */
static void pdf_begin_object(pdf_t *pdf, size_t num) {
    if (!pdf->ok) {
        return;
    }
    if (num >= pdf->offsets_cap) {
        size_t cap = pdf->offsets_cap ? pdf->offsets_cap : 64;
        while (cap <= num) {
            cap *= 2;
        }
        size_t *grown = realloc_zeroed(pdf->offsets, pdf->offsets_cap, cap, sizeof(*grown));
        if (!grown) {
            perror("realloc");
            pdf->ok = false;
            return;
        }
        pdf->offsets = grown;
        pdf->offsets_cap = cap;
    }
    pdf->offsets[num] = pdf->written;
    pdf_printf(pdf, "%zu 0 obj\n", num);
}

/* the header and the two fonts, the only objects that do not depend on the text */
static void pdf_start(pdf_t *pdf) {
    const char header[] = "%PDF-1.4\n%\xE2\xE3\xCF\xD3\n";
    pdf_write(pdf, header, sizeof(header) - 1);
    for (size_t f = 0; f < ARRAY_LEN(font_names); f++) {
        pdf_begin_object(pdf, OBJ_FONT + f);
        pdf_printf(pdf, "<< /Type /Font /Subtype /Type1 /BaseFont /%s /Encoding /WinAnsiEncoding >>\nendobj\n",
                   font_names[f]);
    }
}

static void page_begin(pdf_t *pdf, int size) {
    pdf->page_open = true;
    pdf->page_len = 0;
    pdf->y = PAGE_HEIGHT - MARGIN - size;
}

/* writes the content stream of the open page, then the page itself */
static void page_end(pdf_t *pdf) {
    if (!pdf->page_open) {
        return;
    }
    pdf->page_open = false;

    size_t n = pdf->pages++;
    pdf_begin_object(pdf, CONTENT_OBJ(n));
    pdf_printf(pdf, "<< /Length %zu >>\nstream\n", pdf->page_len);
    pdf_write(pdf, pdf->page, pdf->page_len);
    pdf_write(pdf, "endstream\nendobj\n", strlen("endstream\nendobj\n"));

    pdf_begin_object(pdf, PAGE_OBJ(n));
    pdf_printf(pdf, "<< /Type /Page /Parent %d 0 R /Contents %zu 0 R >>\nendobj\n", OBJ_PAGES, CONTENT_OBJ(n));
}

/* the pages tree, the catalog, the xref table and the trailer */
static void pdf_finish(pdf_t *pdf) {
    pdf_begin_object(pdf, OBJ_PAGES);
    /* the size of the page and the fonts are inherited by every page */
    pdf_printf(pdf, "<< /Type /Pages /Count %zu /MediaBox [0 0 %d %d]\n", pdf->pages, PAGE_WIDTH, PAGE_HEIGHT);
    pdf_printf(pdf, "/Resources << /Font << /F1 %d 0 R /F2 %d 0 R >> >>\n/Kids [", OBJ_FONT, OBJ_FONT + 1);
    for (size_t i = 0; i < pdf->pages; i++) {
        pdf_printf(pdf, "%zu 0 R%c", PAGE_OBJ(i), i % 8 == 7 ? '\n' : ' ');
    }
    pdf_write(pdf, "] >>\nendobj\n", strlen("] >>\nendobj\n"));

    pdf_begin_object(pdf, OBJ_CATALOG);
    pdf_printf(pdf, "<< /Type /Catalog /Pages %d 0 R >>\nendobj\n", OBJ_PAGES);

    if (!pdf->ok) {
        return;
    }
    /* the objects are numbered from 1 to the page object of the last page */
    const size_t count = CONTENT_OBJ(pdf->pages);
    const size_t xref = pdf->written;
    pdf_printf(pdf, "xref\n0 %zu\n", count);
    pdf_write(pdf, "0000000000 65535 f \n", 20);
    for (size_t i = 1; i < count; i++) {
        pdf_printf(pdf, "%010zu 00000 n \n", pdf->offsets[i]);
    }
    pdf_printf(pdf, "trailer\n<< /Size %zu /Root %d 0 R >>\nstartxref\n%zu\n%%%%EOF\n", count, OBJ_CATALOG, xref);
}

/* layout */

static int glyph_width(int font, unsigned char code) {
    return code >= 32 ? widths[font][code - 32] : 0;
}

/* the width of a line in thousandths of the current font size */
static int max_line_width(const scan_t *s) {
    return TEXT_WIDTH * 1000 / s->size;
}

/* writes the line to the page as one text object, a line that does not fit under the previous one
 * (or in what is left of the page buffer) opens a new page */
static void line_flush(scan_t *s) {
    if (s->line_len == 0) {
        return;
    }
    pdf_t *pdf = s->pdf;
    const int leading = s->size + s->size / 4;
    const int dy = leading + (s->gap ? s->size / 2 : 0);
    /* every byte of the line can become \ddd, the rest is the operators */
    const size_t need = 4 * s->line_len + 64;

    if (pdf->page_open && (pdf->y - dy < MARGIN || sizeof(pdf->page) - pdf->page_len < need)) {
        page_end(pdf);
    }
    if (!pdf->page_open) {
        page_begin(pdf, s->size);
    } else {
        pdf->y -= dy;
    }

    char *at = pdf->page + pdf->page_len;
    size_t len = (size_t)snprintf(at, 64, "BT /F%d %d Tf %d %d Td (", s->font + 1, s->size, MARGIN, pdf->y);
    for (size_t i = 0; i < s->line_len; i++) {
        unsigned char b = s->line[i];
        if (b == '(' || b == ')' || b == '\\') {
            at[len++] = '\\';
            at[len++] = (char)b;
        } else if (b < 32 || b > 126) {
            len += (size_t)snprintf(at + len, 5, "\\%03o", b);
        } else {
            at[len++] = (char)b;
        }
    }
    memcpy(at + len, ") Tj ET\n", strlen(") Tj ET\n"));
    pdf->page_len += len + strlen(") Tj ET\n");

    s->line_len = 0;
    s->line_w = 0;
    s->gap = false;
}

/* puts the word on the line, on a new one if it does not fit */
static void word_end(scan_t *s) {
    if (s->word_len == 0) {
        return;
    }
    const int space = glyph_width(s->font, ' ');
    if (s->line_len > 0 &&
        (s->line_w + space + s->word_w > max_line_width(s) || s->line_len + 1 + s->word_len > LINE_BYTES)) {
        line_flush(s);
    }
    if (s->line_len > 0) {
        s->line[s->line_len++] = ' ';
        s->line_w += space;
    }
    memcpy(s->line + s->line_len, s->word, s->word_len);
    s->line_len += s->word_len;
    s->line_w += s->word_w;
    s->word_len = 0;
    s->word_w = 0;
}

static void word_put(scan_t *s, unsigned char code) {
    const int w = glyph_width(s->font, code);
    if (s->word_len == WORD_MAX || s->word_w + w > max_line_width(s)) {
        /* a word longer than a line (an address, text without spaces) is cut where the line ends */
        word_end(s);
        line_flush(s);
    }
    s->word[s->word_len++] = code;
    s->word_w += w;
}

/* the end of a block: the line is complete, a paragraph also leaves some space before the next one */
static void block_break(scan_t *s, bool paragraph) {
    word_end(s);
    line_flush(s);
    if (paragraph) {
        s->gap = true;
    }
}

/* text */

static unsigned char winansi(unsigned cp) {
    if ((cp >= 0x20 && cp < 0x7F) || (cp >= 0xA0 && cp <= 0xFF)) {
        return (unsigned char)cp;
    }
    for (size_t i = 0; i < ARRAY_LEN(winansi_extra); i++) {
        if (winansi_extra[i].cp == cp) {
            return winansi_extra[i].code;
        }
    }
    return '?';
}

static void put_space(scan_t *s, unsigned c) {
    if (s->pre_depth == 0) {
        word_end(s);
    } else if (c == '\n') {
        block_break(s, false);
    } else if (c == '\t') {
        for (int i = 0; i < 4; i++) {
            word_put(s, ' ');
        }
    } else if (c == ' ') {
        word_put(s, ' ');
    }
}

/* one character of the text of the document */
static void put_cp(scan_t *s, unsigned cp) {
    if (s->skip[0] != '\0') {
        /* inside of head, script, style: the text is not drawn */
        return;
    }
    if (cp == ' ' || cp == '\t' || cp == '\n' || cp == '\r' || cp == '\f') {
        put_space(s, cp);
    } else if (cp >= 0x2002 && cp <= 0x200A) {
        put_space(s, ' ');
    } else if (cp < 0x20 || (cp >= 0x7F && cp < 0xA0) || cp == 0xAD || cp == 0xFEFF ||
               (cp >= 0x200B && cp <= 0x200D)) {
        /* control characters, soft hyphen and zero width characters draw nothing */
    } else {
        word_put(s, winansi(cp));
    }
}

/* an utf-8 sequence cut short by a tag or an entity is a broken character */
static void utf8_break(scan_t *s) {
    if (s->cp_left > 0) {
        s->cp_left = 0;
        put_cp(s, '?');
    }
}

static void utf8_byte(scan_t *s, unsigned char c) {
    if (s->cp_left > 0) {
        if ((c & 0xC0) == 0x80) {
            s->cp = (s->cp << 6) | (c & 0x3F);
            if (--s->cp_left == 0) {
                put_cp(s, s->cp >= s->cp_min ? s->cp : '?');
            }
            return;
        }
        utf8_break(s);
    }
    if (c < 0x80) {
        put_cp(s, c);
    } else if ((c & 0xE0) == 0xC0) {
        s->cp = c & 0x1F;
        s->cp_min = 0x80;
        s->cp_left = 1;
    } else if ((c & 0xF0) == 0xE0) {
        s->cp = c & 0x0F;
        s->cp_min = 0x800;
        s->cp_left = 2;
    } else if ((c & 0xF8) == 0xF0) {
        s->cp = c & 0x07;
        s->cp_min = 0x10000;
        s->cp_left = 3;
    } else {
        put_cp(s, '?');
    }
}

/* the character of the entity read so far (what is between the '&' and the ';'), '?' if it is unknown */
static unsigned entity_cp(const scan_t *s) {
    char text[ENTITY_MAX + 1];
    memcpy(text, s->entity, s->entity_len);
    text[s->entity_len] = '\0';

    if (text[0] == '#') {
        const char *p = text + 1;
        int base = 10;
        if (*p == 'x' || *p == 'X') {
            base = 16;
            p++;
        }
        if (*p == '\0') {
            return '?';
        }
        unsigned long value = 0;
        for (; *p != '\0'; p++) {
            const int digit = HEX_VALUE(*p);
            if (digit < 0 || digit >= base) {
                return '?';
            }
            value = value * (unsigned long)base + (unsigned long)digit;
            if (value > 0x10FFFF) {
                return '?';
            }
        }
        return (unsigned)value;
    }

    for (size_t i = 0; i < ARRAY_LEN(entities); i++) {
        if (strcmp(text, entities[i].name) == 0) {
            return entities[i].cp;
        }
    }
    return '?';
}

/* what followed a '&' was not an entity, so all of it is text */
static void entity_replay(scan_t *s) {
    put_cp(s, '&');
    for (size_t i = 0; i < s->entity_len; i++) {
        put_cp(s, (unsigned char)s->entity[i]);
    }
    s->entity_len = 0;
}

/* tags */

static block_t block_kind(const char *name) {
    for (size_t i = 0; i < ARRAY_LEN(blocks); i++) {
        if (strcmp(name, blocks[i].name) == 0) {
            return blocks[i].kind;
        }
    }
    return BLOCK_NONE;
}

/* a complete tag has been read: s->name, closing and self_closing describe it */
static void tag_event(scan_t *s, bool self_closing) {
    if (s->name_len == 0) {
        return;
    }

    if (s->skip[0] != '\0') {
        if (s->closing && strcmp(s->name, s->skip) == 0) {
            s->skip[0] = '\0';
        }
        return;
    }

    const tag_t tag = {.name = s->name, .name_len = s->name_len};
    if (is_non_visual(&tag)) {
        /* head, title, script and style hold their content, meta, link and base have none */
        if (!s->closing && !self_closing && !is_tag(&tag, "meta") && !is_tag(&tag, "link") &&
            !is_tag(&tag, "base")) {
            memcpy(s->skip, s->name, s->name_len + 1);
        }
        return;
    }

    if (s->name[0] == 'h' && s->name[1] >= '1' && s->name[1] <= '6' && s->name[2] == '\0') {
        block_break(s, true);
        const bool open = !s->closing && !self_closing;
        s->size = open ? heading_sizes[s->name[1] - '1'] : BODY_SIZE;
        s->font = open ? FONT_BOLD : FONT_REGULAR;
        return;
    }

    switch (block_kind(s->name)) {
    case BLOCK_PARA:
        block_break(s, true);
        break;
    case BLOCK_LINE:
        block_break(s, false);
        break;
    case BLOCK_CELL:
        word_end(s);
        break;
    case BLOCK_NONE:
        break;
    }

    if (strcmp(s->name, "pre") == 0 && !self_closing) {
        s->pre_depth += s->closing ? (s->pre_depth > 0 ? -1 : 0) : 1;
    }
}

/* the scanner */

static void scan_start(scan_t *s, pdf_t *pdf) {
    memset(s, 0, sizeof(*s));
    s->pdf = pdf;
    s->state = ST_TEXT;
    s->font = FONT_REGULAR;
    s->size = BODY_SIZE;
}

static void scan_byte(scan_t *s, unsigned char c) {
    switch (s->state) {
    case ST_TEXT:
        if (c == '<') {
            utf8_break(s);
            s->state = ST_LT;
        } else if (c == '&') {
            utf8_break(s);
            s->entity_len = 0;
            s->state = ST_ENTITY;
        } else {
            utf8_byte(s, c);
        }
        break;

    case ST_ENTITY:
        if (c == ';') {
            put_cp(s, entity_cp(s));
            s->state = ST_TEXT;
        } else if ((isalnum(c) || (c == '#' && s->entity_len == 0)) && s->entity_len < ENTITY_MAX) {
            s->entity[s->entity_len++] = (char)c;
        } else {
            entity_replay(s);
            s->state = ST_TEXT;
            scan_byte(s, c);
        }
        break;

    case ST_LT:
        s->name_len = 0;
        s->name[0] = '\0';
        s->closing = false;
        s->slash = false;
        if (c == '/') {
            s->closing = true;
            s->state = ST_TAG_NAME;
        } else if (isalpha(c)) {
            s->state = ST_TAG_NAME;
            scan_byte(s, c);
        } else if (c == '!') {
            s->dashes = 0;
            s->state = ST_BANG;
        } else if (c == '?') {
            s->state = ST_DECL;
        } else {
            /* a '<' that opens no tag is text */
            put_cp(s, '<');
            s->state = ST_TEXT;
            scan_byte(s, c);
        }
        break;

    case ST_TAG_NAME:
        if (isalnum(c) || c == ':' || c == '-' || c == '_' || c == '.') {
            if (s->name_len < TAG_NAME_MAX - 1) {
                s->name[s->name_len++] = (char)tolower(c);
                s->name[s->name_len] = '\0';
            }
        } else {
            s->state = ST_TAG;
            scan_byte(s, c);
        }
        break;

    case ST_TAG:
        if (c == '>') {
            s->state = ST_TEXT;
            tag_event(s, s->slash);
        } else if (c == '"' || c == '\'') {
            s->quote = (char)c;
            s->slash = false;
            s->state = ST_QUOTE;
        } else if (c == '/') {
            s->slash = true;
        } else if (!isspace(c)) {
            s->slash = false;
        }
        break;

    case ST_QUOTE:
        if (c == (unsigned char)s->quote) {
            s->state = ST_TAG;
        }
        break;

    case ST_BANG:
        if (c == '-') {
            if (++s->dashes == 2) {
                s->dashes = 0;
                s->state = ST_COMMENT;
            }
        } else {
            s->state = c == '>' ? ST_TEXT : ST_DECL;
        }
        break;

    case ST_DECL:
        if (c == '>') {
            s->state = ST_TEXT;
        }
        break;

    case ST_COMMENT:
        if (c == '-') {
            if (s->dashes < 2) {
                s->dashes++;
            }
        } else {
            if (c == '>' && s->dashes >= 2) {
                s->state = ST_TEXT;
            }
            s->dashes = 0;
        }
        break;
    }
}

static void scan_bytes(scan_t *s, const unsigned char *data, size_t n) {
    for (size_t i = 0; i < n && s->pdf->ok; i++) {
        scan_byte(s, data[i]);
    }
}

/* the document is over: whatever is pending is written, and the next document starts on a new page */
static void scan_finish(scan_t *s) {
    if (s->state == ST_ENTITY) {
        entity_replay(s);
    }
    utf8_break(s);
    block_break(s, false);
    page_end(s->pdf);
}

/* the rendered files */

/* reads the file as a stream and writes its text to the pdf */
static bool convert_file(pdf_t *pdf, scan_t *scan, const char *path) {
    FILE *in = fopen(path, "rb");
    if (!in) {
        perror(path);
        return false;
    }

    printf("writing %s\n", path);
    scan_start(scan, pdf);

    unsigned char block[PDF_READ_BLOCK];
    size_t n;
    while (pdf->ok && (n = fread(block, 1, sizeof(block), in)) > 0) {
        scan_bytes(scan, block, n);
    }
    const bool read_ok = !ferror(in);
    fclose(in);
    if (!read_ok) {
        fprintf(stderr, "cannot read %s\n", path);
        return false;
    }

    scan_finish(scan);
    return pdf->ok;
}

typedef struct {
    char **paths;
    size_t count;
    size_t cap;
} file_list_t;

static bool list_add(file_list_t *list, const char *path) {
    if (list->count == list->cap) {
        size_t cap = list->cap ? list->cap * 2 : 32;
        char **grown = realloc(list->paths, cap * sizeof(*grown));
        if (!grown) {
            perror("realloc");
            return false;
        }
        list->paths = grown;
        list->cap = cap;
    }
    char *copy = strdup(path);
    if (!copy) {
        perror("strdup");
        return false;
    }
    list->paths[list->count++] = copy;
    return true;
}

static void list_free(file_list_t *list) {
    for (size_t i = 0; i < list->count; i++) {
        free(list->paths[i]);
    }
    free(list->paths);
    *list = (file_list_t){0};
}

/* adds every regular file under dir_path, symbolic links are not followed */
static bool collect_files(const char *dir_path, file_list_t *list, int depth) {
    if (depth > DIR_DEPTH_MAX) {
        fprintf(stderr, "directories nested too deep in %s\n", dir_path);
        return false;
    }
    DIR *dir = opendir(dir_path);
    if (!dir) {
        perror(dir_path);
        return false;
    }

    bool ok = true;
    struct dirent *ent;
    while (ok && (ent = readdir(dir)) != NULL) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) {
            continue;
        }

        char path[PATH_MAX];
        int n = snprintf(path, sizeof(path), "%s/%s", dir_path, ent->d_name);
        if (n < 0 || (size_t)n >= sizeof(path)) {
            fprintf(stderr, "path too long: %s/%s\n", dir_path, ent->d_name);
            ok = false;
            break;
        }

        struct stat st;
        if (lstat(path, &st) != 0) {
            perror(path);
            ok = false;
        } else if (S_ISDIR(st.st_mode)) {
            ok = collect_files(path, list, depth + 1);
        } else if (S_ISREG(st.st_mode)) {
            ok = list_add(list, path);
        }
    }
    closedir(dir);
    return ok;
}

/* compares paths so that "ch2.xhtml" comes before "ch10.xhtml": the digits of both are read as numbers */
static int natural_cmp(const void *pa, const void *pb) {
    const char *a = *(const char *const *)pa;
    const char *b = *(const char *const *)pb;
    const char *x = a;
    const char *y = b;

    while (*x != '\0' && *y != '\0') {
        if (isdigit((unsigned char)*x) && isdigit((unsigned char)*y)) {
            while (*x == '0') {
                x++;
            }
            while (*y == '0') {
                y++;
            }
            size_t lx = 0;
            size_t ly = 0;
            while (isdigit((unsigned char)x[lx])) {
                lx++;
            }
            while (isdigit((unsigned char)y[ly])) {
                ly++;
            }
            if (lx != ly) {
                return lx < ly ? -1 : 1;
            }
            const int diff = memcmp(x, y, lx);
            if (diff != 0) {
                return diff;
            }
            x += lx;
            y += ly;
        } else {
            if (*x != *y) {
                return (unsigned char)*x - (unsigned char)*y;
            }
            x++;
            y++;
        }
    }
    if (*x != *y) {
        return (unsigned char)*x - (unsigned char)*y;
    }
    /* same name but for the zeros in front of a number */
    return strcmp(a, b);
}

bool write_pdf(const char *pdf_path) {
    if (pdf_path == NULL || pdf_path[0] == '\0') {
        fprintf(stderr, "no path to write the pdf to\n");
        return false;
    }
    if (clean_epub_dir[0] == '\0') {
        fprintf(stderr, "nothing to write: the clean directory is not created (see render_epub)\n");
        return false;
    }

    char part_path[PATH_MAX];
    int n = snprintf(part_path, sizeof(part_path), "%s.part", pdf_path);
    if (n < 0 || (size_t)n >= sizeof(part_path)) {
        fprintf(stderr, "pdf path too long: %s\n", pdf_path);
        return false;
    }

    /* the list is made before the pdf exists, so a pdf written inside the clean directory is not read */
    file_list_t files = {0};
    if (!collect_files(clean_epub_dir, &files, 0)) {
        list_free(&files);
        return false;
    }
    if (files.count == 0) {
        fprintf(stderr, "no rendered file in %s\n", clean_epub_dir);
        list_free(&files);
        return false;
    }
    qsort(files.paths, files.count, sizeof(*files.paths), natural_cmp);

    pdf_t *pdf = calloc(1, sizeof(*pdf));
    if (!pdf) {
        perror("calloc");
        list_free(&files);
        return false;
    }
    pdf->out = fopen(part_path, "wb");
    if (!pdf->out) {
        perror(part_path);
        free(pdf);
        list_free(&files);
        return false;
    }
    pdf->ok = true;

    printf("writing pdf %s\n", pdf_path);
    pdf_start(pdf);

    scan_t scan;
    bool ok = true;
    for (size_t i = 0; ok && i < files.count; i++) {
        ok = convert_file(pdf, &scan, files.paths[i]);
    }
    if (ok && pdf->pages == 0) {
        fprintf(stderr, "no text found in %s, no pdf written\n", clean_epub_dir);
        ok = false;
    }
    if (ok) {
        pdf_finish(pdf);
        ok = pdf->ok;
    }
    if (fclose(pdf->out) != 0) {
        perror(part_path);
        ok = false;
    }
    if (ok && rename(part_path, pdf_path) != 0) {
        perror(pdf_path);
        ok = false;
    }
    if (!ok) {
        unlink(part_path);
    } else {
        printf("pdf written: %zu pages\n", pdf->pages);
    }

    free(pdf->offsets);
    free(pdf);
    list_free(&files);
    return ok;
}
