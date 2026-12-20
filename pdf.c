//
// Created by jackisaac on 12/18/26.
//
// the consumer of the ops queue: render sends what to draw (draw_ops.h), this file decides how and writes the pdf.
//   handle_op   one op after the other from the queue, the other thread produces them while this one writes
//   word_*      the text is cut in words and the words are put on lines of the width of the page
//   pdf_*       the lines are written to the content stream of the page, and the pages to the file
// nothing keeps more than one page in memory, whatever the size of the book
//

#include <pdf.h>
#include <common/macros.h>
#include <common/memory_ops.h>
#include <common/signal_ops.h>
#include <draw_ops.h>
#include <limits.h>
#include <stdalign.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* A4 in points, the text is kept inside the margin */
#define PAGE_WIDTH 595
#define PAGE_HEIGHT 842
#define MARGIN 56
#define TEXT_WIDTH (PAGE_WIDTH - 2 * MARGIN)

/* the sizes a style can ask for, anything else is brought back in. the line width is computed from the size */
#define SIZE_MIN 4
#define SIZE_MAX_PT 72

/* the content stream of a page is built in memory, its length has to be written before it */
#define PAGE_BUF_BYTES (64 * 1024)

#define WORD_MAX 256
#define LINE_BYTES 512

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

/* the layout of one document: the line being built from its text, and the style it is drawn in */
typedef struct {
    pdf_t *pdf;

    bool pre;                   /* the white space of the text counts */
    int font;
    int size;

    unsigned char word[WORD_MAX];
    size_t word_len;
    int word_w;
    unsigned char line[LINE_BYTES];
    size_t line_len;
    int line_w;
    bool gap;                   /* leave some space before the next line */
} layout_t;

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
static int max_line_width(const layout_t *s) {
    return TEXT_WIDTH * 1000 / s->size;
}

/* writes the line to the page as one text object, a line that does not fit under the previous one
 * (or in what is left of the page buffer) opens a new page */
static void line_flush(layout_t *s) {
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
static void word_end(layout_t *s) {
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

static void word_put(layout_t *s, unsigned char code) {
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
static void block_break(layout_t *s, bool paragraph) {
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

static void put_space(layout_t *s, unsigned c) {
    if (!s->pre) {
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
static void put_cp(layout_t *s, unsigned cp) {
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

/* the ops */

static void layout_start(layout_t *s, pdf_t *pdf) {
    memset(s, 0, sizeof(*s));
    s->pdf = pdf;
    s->font = FONT_REGULAR;
    s->size = OPS_BODY_SIZE_PT;
}

/* a line is drawn in a single style, so a new style ends the line in progress */
static void set_style(layout_t *s, const op_style_t *style) {
    word_end(s);
    line_flush(s);
    s->font = style->bold ? FONT_BOLD : FONT_REGULAR;
    s->size = style->size_pt < SIZE_MIN ? SIZE_MIN : style->size_pt > SIZE_MAX_PT ? SIZE_MAX_PT : style->size_pt;
}

static bool protocol_error(const char *what, uint32_t type) {
    fprintf(stderr, "bad stream of ops: %s (op %u)\n", what, type);
    return false;
}

/* does what the op says. in_doc tells if a document is open, *done is set by the end of the stream.
 * false if the op is not valid where it is: the stream is broken */
static bool handle_op(layout_t *s, bool *in_doc, bool *done, uint32_t type, const unsigned char *payload,
                      size_t len) {
    if (type != OP_DOC_BEGIN && type != OP_END && !*in_doc) {
        return protocol_error("an op outside of a document", type);
    }

    switch (type) {
    case OP_DOC_BEGIN:
        if (*in_doc || len == 0 || payload[len - 1] != '\0') {
            return protocol_error("a document begins inside of another, or its path is not a string", type);
        }
        printf("writing %s\n", (const char *)payload);
        layout_start(s, s->pdf);
        *in_doc = true;
        return true;

    case OP_DOC_END:
        if (len != 0) {
            return protocol_error("the end of a document has a payload", type);
        }
        block_break(s, false);
        page_end(s->pdf);
        *in_doc = false;
        return true;

    case OP_BLOCK:
        if (len != 1) {
            return protocol_error("a block has not one byte of payload", type);
        }
        switch (payload[0]) {
        case BLOCK_LINE:
            block_break(s, false);
            return true;
        case BLOCK_PARA:
            block_break(s, true);
            return true;
        case BLOCK_CELL:
            word_end(s);
            return true;
        default:
            return protocol_error("unknown kind of block", type);
        }

    case OP_STYLE: {
        if (len != sizeof(op_style_t)) {
            return protocol_error("a style of the wrong size", type);
        }
        op_style_t style;
        memcpy(&style, payload, sizeof(style));
        set_style(s, &style);
        return true;
    }

    case OP_PRE:
        if (len != 1) {
            return protocol_error("a pre mode has not one byte of payload", type);
        }
        word_end(s);
        s->pre = payload[0] != 0;
        return true;

    case OP_TEXT:
        if (len % sizeof(uint32_t) != 0) {
            return protocol_error("a text that is not made of code points", type);
        }
        for (size_t i = 0; i < len; i += sizeof(uint32_t)) {
            uint32_t cp;
            memcpy(&cp, payload + i, sizeof(cp));
            put_cp(s, cp);
        }
        return true;

    case OP_IMAGE:
        /* the images are not drawn yet, render checked them and left it to us to use them */
        if (len < sizeof(op_image_t) + 1) {
            return protocol_error("an image without a path", type);
        }
        return true;

    case OP_END:
        if (*in_doc || len != 0) {
            return protocol_error("the stream ends inside of a document", type);
        }
        *done = true;
        return true;

    default:
        return protocol_error("unknown op", type);
    }
}

/* the .part file being written, for pdf_discard_partial: a process that ends in the middle of the pdf (exit
 * called from another thread) never reaches the unlink at the end of write_stream. the path is stored before
 * the flag is raised and is only read while it is up, so the two threads never touch it at the same time */
static char open_part_path[PATH_MAX];
static atomic_bool open_part = false;

void pdf_discard_partial(void) {
    if (atomic_load_explicit(&open_part, memory_order_acquire)) {
        unlink(open_part_path);
        atomic_store_explicit(&open_part, false, memory_order_release);
    }
}

/* reads the stream to its end and writes the pdf, false if it fails or is broken */
static bool write_stream(ops_queue_t *in, const char *pdf_path) {
    if (pdf_path == NULL || pdf_path[0] == '\0') {
        fprintf(stderr, "no path to write the pdf to\n");
        return false;
    }

    char part_path[PATH_MAX];
    int n = snprintf(part_path, sizeof(part_path), "%s.part", pdf_path);
    if (n < 0 || (size_t)n >= sizeof(part_path)) {
        fprintf(stderr, "pdf path too long: %s\n", pdf_path);
        return false;
    }

    pdf_t *pdf = calloc(1, sizeof(*pdf));
    if (!pdf) {
        perror("calloc");
        return false;
    }
    pdf->out = fopen(part_path, "wb");
    if (!pdf->out) {
        perror(part_path);
        free(pdf);
        return false;
    }
    pdf->ok = true;
    memcpy(open_part_path, part_path, (size_t)n + 1);
    atomic_store_explicit(&open_part, true, memory_order_release);

    printf("writing pdf %s\n", pdf_path);
    pdf_start(pdf);

    layout_t layout;
    layout_start(&layout, pdf);
    alignas(8) unsigned char payload[OPS_MSG_MAX];
    bool in_doc = false;
    bool done = false;
    bool ok = true;

    while (ok && !done) {
        uint32_t type;
        size_t len;
        if (stop_requested()) {
            fprintf(stderr, "stopped by a signal, no pdf written\n");
            ok = false;
            break;
        }
        if (!ops_queue_receive(in, &type, payload, sizeof(payload), &len)) {
            fprintf(stderr, "the stream of ops was broken, no pdf written\n");
            ok = false;
            break;
        }
        ok = handle_op(&layout, &in_doc, &done, type, payload, len) && pdf->ok;
    }

    if (ok && pdf->pages == 0) {
        fprintf(stderr, "no text found, no pdf written\n");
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
    }
    atomic_store_explicit(&open_part, false, memory_order_release);
    if (ok) {
        printf("pdf written: %zu pages\n", pdf->pages);
    }

    free(pdf->offsets);
    free(pdf);
    return ok;
}

bool write_pdf(ops_queue_t *in, const char *pdf_path) {
    if (in == NULL) {
        fprintf(stderr, "no stream of ops to write the pdf from\n");
        return false;
    }
    const bool ok = write_stream(in, pdf_path);
    if (!ok) {
        /* the other thread may be waiting for room in the queue: tell it to stop */
        ops_queue_abort(in);
    }
    return ok;
}
