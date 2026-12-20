//
// Created by jackisaac on 12/17/26.
//
#define _GNU_SOURCE /* memmem */
#include <render.h>
#include <common/css_ops.h>
#include <common/encoding.h>
#include <common/html_ops.h>
#include <common/image_ops.h>
#include <common/macros.h>
#include <common/signal_ops.h>
#include <common/string_ops.h>
#include <common/text_ops.h>
#include <content_map.h>
#include <css_map.h>
#include <draw_ops.h>
#include <epub.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

#define TOKEN_MAX 128
#define KEY_MAX 256

/* the inline style built for one element is never larger than this: a few hundred bytes is normal,
 * more means a class list repeated over a big rule, and it would only eat the memory */
#define SBUF_MAX_BYTES (1024 * 1024)

typedef struct {
    char *data;
    size_t len;
    size_t cap;
} sbuf_t;

/* constructs copied as they are, up to their closing sequence */
static const struct {
    const char *open;
    const char *close;
} verbatim_spans[] = {
    {"<!--", "-->"}, {"<![CDATA[", "]]>"}, {"<?", "?>"}, {"<!", ">"}, {"</", ">"},
};

/* appends n bytes of text and keeps the buffer '\0' terminated. false if the buffer would pass
 * SBUF_MAX_BYTES or the memory runs out, the buffer is then left as it was */
static bool sbuf_append(sbuf_t *sb, const char *text, size_t n) {
    /* len never passes SBUF_MAX_BYTES, so this subtraction cannot wrap and, once it is passed, the
     * sums below (at most SBUF_MAX_BYTES + 1, and twice that when doubling) cannot wrap either */
    if (n > SBUF_MAX_BYTES - sb->len) {
        fprintf(stderr, "inline style over %d bytes, the document is not rendered\n", SBUF_MAX_BYTES);
        return false;
    }

    if (sb->len + n + 1 > sb->cap) {
        size_t cap = sb->cap ? sb->cap : 128;
        while (cap < sb->len + n + 1) {
            cap *= 2;
        }
        char *grown = realloc(sb->data, cap);
        if (!grown) {
            perror("realloc");
            return false;
        }
        sb->data = grown;
        sb->cap = cap;
    }

    memcpy(sb->data + sb->len, text, n);
    sb->len += n;
    sb->data[sb->len] = '\0';
    return true;
}

/* reads the start tag at p (a '<') in place. false if it is malformed or has more than
 * MAX_ATTRS attributes, the caller then keeps the text as it is */
static bool parse_start_tag(const char *p, const char *end, tag_t *tag) {
    p++;
    tag->name = p;
    while (p < end && !isspace((unsigned char)*p) && *p != '/' && *p != '>') {
        p++;
    }
    tag->name_len = (size_t)(p - tag->name);
    tag->attr_count = 0;
    tag->self_closing = false;
    if (tag->name_len == 0) {
        return false;
    }

    for (;;) {
        while (p < end && isspace((unsigned char)*p)) {
            p++;
        }
        if (p >= end) {
            return false;
        }

        if (*p == '>') {
            p++;
            break;
        }
        if (*p == '/') {
            if (p + 1 < end && p[1] == '>') {
                tag->self_closing = true;
                p += 2;
                break;
            }
            p++;
            continue;
        }

        if (tag->attr_count == MAX_ATTRS) {
            return false;
        }
        attr_t *attr = &tag->attrs[tag->attr_count++];
        attr->name = p;
        while (p < end && !isspace((unsigned char)*p) && *p != '=' && *p != '/' && *p != '>') {
            p++;
        }
        attr->name_len = (size_t)(p - attr->name);
        attr->value = NULL;
        attr->value_len = 0;

        const char *q = p;
        while (q < end && isspace((unsigned char)*q)) {
            q++;
        }
        if (q < end && *q == '=') {
            q++;
            while (q < end && isspace((unsigned char)*q)) {
                q++;
            }
            if (q >= end) {
                return false;
            }

            if (*q == '"' || *q == '\'') {
                const char *close = memchr(q + 1, *q, (size_t)(end - q - 1));
                if (!close) {
                    return false;
                }
                attr->value = q + 1;
                attr->value_len = (size_t)(close - q - 1);
                p = close + 1;
            } else {
                attr->value = q;
                while (q < end && !isspace((unsigned char)*q) && *q != '>') {
                    q++;
                }
                attr->value_len = (size_t)(q - attr->value);
                p = q;
            }
        }
    }

    tag->end = p;
    return true;
}

/* appends the declarations mapped to the selector, if there are any */
static bool append_rule(sbuf_t *sb, const char *selector) {
    const char *decls = lookup_css_rule(selector);
    if (!decls) {
        return true;
    }
    if (sb->len > 0 && !sbuf_append(sb, "; ", 2)) {
        return false;
    }
    return sbuf_append(sb, decls, strlen(decls));
}

/* gathers the rules matching the element from the least to the most specific, the way
 * css_map keeps them: *, tag, .class, tag.class, #id, tag#id. later declarations win */
static bool collect_style(sbuf_t *sb, const tag_t *tag, const attr_t *cls, const attr_t *id) {
    char name[TOKEN_MAX];
    if (tag->name_len >= sizeof(name)) {
        return true;
    }
    for (size_t i = 0; i < tag->name_len; i++) {
        name[i] = (char)tolower((unsigned char)tag->name[i]);
    }
    name[tag->name_len] = '\0';

    char key[KEY_MAX];
    if (!append_rule(sb, "*") || !append_rule(sb, name)) {
        return false;
    }

    for (int with_tag = 0; with_tag < 2; with_tag++) {
        const char *p = (cls && cls->value) ? cls->value : NULL;
        const char *end = p ? p + cls->value_len : NULL;
        while (p != NULL && p < end) {
            while (p < end && isspace((unsigned char)*p)) {
                p++;
            }
            const char *start = p;
            while (p < end && !isspace((unsigned char)*p)) {
                p++;
            }
            if (p == start) {
                break;
            }

            int n = snprintf(key, sizeof(key), "%s.%.*s", with_tag ? name : "", (int)(p - start), start);
            if (n > 0 && (size_t)n < sizeof(key) && !append_rule(sb, key)) {
                return false;
            }
        }
    }

    if (id && id->value) {
        for (int with_tag = 0; with_tag < 2; with_tag++) {
            int n = snprintf(key, sizeof(key), "%s#%.*s", with_tag ? name : "", (int)id->value_len, id->value);
            if (n > 0 && (size_t)n < sizeof(key) && !append_rule(sb, key)) {
                return false;
            }
        }
    }
    return true;
}

/* writes text inside a double quoted attribute. the document's own text is already escaped, only
 * a quote that came from a single quoted value needs care; text from the css file (from_css) is not */
static void put_escaped(FILE *out, const char *text, size_t n, bool from_css) {
    size_t run = 0;
    for (size_t i = 0; i < n; i++) {
        const char *replacement = NULL;
        if (text[i] == '"') {
            replacement = "&quot;";
        } else if (from_css && text[i] == '&') {
            replacement = "&amp;";
        } else if (from_css && text[i] == '<') {
            replacement = "&lt;";
        }

        if (replacement) {
            fwrite(text + run, 1, i - run, out);
            fputs(replacement, out);
            run = i + 1;
        }
    }
    fwrite(text + run, 1, n - run, out);
}
/* writes the start tag with its style merged and its image embedded.
 * false only on a failure that makes the whole output unusable */
static bool emit_start_tag(const tag_t *tag, const char *src_path, FILE *out) {
    const attr_t *cls = find_attr(tag, "class");
    const attr_t *id = find_attr(tag, "id");
    const attr_t *style = find_attr(tag, "style");
    if (style && !style->value) {
        style = NULL;
    }

    sbuf_t css = {0};
    if (!is_non_visual(tag) && !collect_style(&css, tag, cls, id)) {
        free(css.data);
        return false;
    }

    const attr_t *ref = NULL;
    if (is_tag(tag, "img")) {
        ref = find_attr(tag, "src");
    } else if (is_tag(tag, "image")) {
        ref = find_attr(tag, "xlink:href");
        if (!ref) {
            ref = find_attr(tag, "href");
        }
    }

    const char *mime = NULL;
    FILE *img = (ref && ref->value) ? open_image(src_path, ref, &mime) : NULL;

    bool ok = true;
    fputc('<', out);
    fwrite(tag->name, 1, tag->name_len, out);
    for (size_t i = 0; i < tag->attr_count; i++) {
        const attr_t *attr = &tag->attrs[i];
        if (attr->name_len == 0 || attr == style) {
            continue;
        }

        fputc(' ', out);
        fwrite(attr->name, 1, attr->name_len, out);
        if (!attr->value) {
            continue;
        }

        fputs("=\"", out);
        if (attr == ref && img) {
            fprintf(out, "data:%s;base64,", mime);
            PUT_BASE64_FILE(img, out, ok);
            fclose(img);
            img = NULL;
        } else {
            put_escaped(out, attr->value, attr->value_len, false);
        }
        fputc('"', out);
    }
    if (img) {
        fclose(img);
    }

    if (css.len > 0 || (style && style->value_len > 0)) {
        fputs(" style=\"", out);
        if (css.len > 0) {
            put_escaped(out, css.data, css.len, true);
        }
        if (style && style->value_len > 0) {
            if (css.len > 0) {
                fputs("; ", out);
            }
            put_escaped(out, style->value, style->value_len, false);
        }
        fputc('"', out);
    }
    fputs(tag->self_closing ? " />" : ">", out);

    free(css.data);
    return ok;
}

/* copies the content of a script or style element untouched: its '<' is not markup.
 * returns the position of its closing tag */
static const char *copy_raw_text(const char *p, const char *end, const char *name, FILE *out) {
    size_t n = strlen(name);
    const char *q = p;

    while (q < end) {
        const char *lt = memchr(q, '<', (size_t)(end - q));
        if (!lt) {
            break;
        }
        if ((size_t)(end - lt) > n + 1 && lt[1] == '/' && strncasecmp(lt + 2, name, n) == 0) {
            fwrite(p, 1, (size_t)(lt - p), out);
            return lt;
        }
        q = lt + 1;
    }

    fwrite(p, 1, (size_t)(end - p), out);
    return end;
}

static bool render_buffer(const char *html, size_t len, const char *src_path, FILE *out) {
    const char *p = html;
    const char *end = html + len;

    while (p < end) {
        const char *lt = memchr(p, '<', (size_t)(end - p));
        if (!lt) {
            fwrite(p, 1, (size_t)(end - p), out);
            break;
        }
        fwrite(p, 1, (size_t)(lt - p), out);
        p = lt;

        bool verbatim = false;
        for (size_t i = 0; i < ARRAY_LEN(verbatim_spans); i++) {
            if (!starts_with(p, end, verbatim_spans[i].open)) {
                continue;
            }

            const char *from = p + strlen(verbatim_spans[i].open);
            const char *close = memmem(from, (size_t)(end - from), verbatim_spans[i].close, strlen(verbatim_spans[i].close));
            const char *stop = close ? close + strlen(verbatim_spans[i].close) : end;
            fwrite(p, 1, (size_t)(stop - p), out);
            p = stop;
            verbatim = true;
            break;
        }
        if (verbatim) {
            continue;
        }

        /* a '<' that does not start a tag, like the one in "a < b" */
        if (p + 1 >= end || !(isalpha((unsigned char)p[1]) || p[1] == '_' || p[1] == ':')) {
            fputc('<', out);
            p++;
            continue;
        }

        tag_t tag;
        if (!parse_start_tag(p, end, &tag)) {
            const char *gt = memchr(p, '>', (size_t)(end - p));
            const char *stop = gt ? gt + 1 : end;
            fwrite(p, 1, (size_t)(stop - p), out);
            p = stop;
            continue;
        }

        /* the rules of the stylesheet are inlined, a link to it would only dangle */
        if (is_stylesheet_link(&tag)) {
            p = tag.end;
            continue;
        }

        if (!emit_start_tag(&tag, src_path, out)) {
            return false;
        }
        p = tag.end;

        if (!tag.self_closing && (is_tag(&tag, "script") || is_tag(&tag, "style"))) {
            p = copy_raw_text(p, end, is_tag(&tag, "script") ? "script" : "style", out);
        }
    }
    return true;
}

static bool render_to_file(const char *html, size_t len, const char *src_path, const char *out_path) {
    if (ensure_parent_dirs(out_path) != 0) {
        return false;
    }

    FILE *out = fopen(out_path, "wb");
    if (!out) {
        perror("fopen output");
        return false;
    }

    bool ok = render_buffer(html, len, src_path, out);
    if (ferror(out)) {
        fprintf(stderr, "failed to write %s\n", out_path);
        ok = false;
    }
    if (fclose(out) != 0) {
        perror("fclose output");
        ok = false;
    }

    if (!ok) {
        unlink(out_path);
    }
    return ok;
}

bool render_xhtml(const char *xhtml_path, const char *out_path) {
    size_t len = 0;
    char *html = read_epub_file(xhtml_path, RENDER_MAX_BYTES, &len);
    if (!html) {
        return false;
    }

    bool ok = render_to_file(html, len, xhtml_path, out_path);
    free(html);
    return ok;
}

/* the document as drawing ops (see draw_ops.h): the same walk over the document as render_buffer, but
 * instead of a copy of the markup the queue gets what pdf needs to draw it, the text, its blocks and
 * its style. the style of a block is the one of the browser for the element (a heading is bold and larger),
 * then what the css map and the style attribute of the element say about font-weight and font-size */

#define STYLE_DEPTH_MAX 64
#define ENTITY_LOOKAHEAD 12

typedef struct {
    const char *name;
    block_kind_t kind;
    bool is_void;       /* no end tag, nothing to close */
    bool bold;          /* the browser makes it bold */
    int size_pt;        /* the browser gives it this size, 0 keeps the size of its parent */
} block_info_t;

#define PARA(n) {.name = n, .kind = BLOCK_PARA}
#define LINE(n) {.name = n, .kind = BLOCK_LINE}
#define CELL(n) {.name = n, .kind = BLOCK_CELL}
#define VOID_LINE(n) {.name = n, .kind = BLOCK_LINE, .is_void = true}
#define HEADING(n, pt) {.name = n, .kind = BLOCK_PARA, .bold = true, .size_pt = pt}

static const block_info_t blocks[] = {
    PARA("p"), PARA("blockquote"), PARA("ul"), PARA("ol"), PARA("dl"), PARA("table"), PARA("pre"), PARA("figure"),
    {.name = "hr", .kind = BLOCK_PARA, .is_void = true},
    HEADING("h1", 20), HEADING("h2", 17), HEADING("h3", 15), HEADING("h4", 13), HEADING("h5", 12), HEADING("h6", 11),
    VOID_LINE("br"), LINE("div"), LINE("li"), LINE("tr"), LINE("dt"), LINE("dd"), LINE("section"), LINE("article"),
    LINE("aside"), LINE("header"), LINE("footer"), LINE("nav"), LINE("main"), LINE("body"), LINE("html"),
    LINE("address"), LINE("caption"), LINE("figcaption"), LINE("form"), LINE("fieldset"),
    CELL("td"), CELL("th"),
};

#undef PARA
#undef LINE
#undef CELL
#undef VOID_LINE
#undef HEADING

typedef struct {
    ops_queue_t *queue;
    const char *src_path;
    bool ok;                    /* false after the first failure, nothing more is sent */

    uint32_t text[OPS_TEXT_MAX];    /* text not sent yet, the ops that are not text wait for it to go first */
    size_t text_len;

    int pre_depth;

    /* the style pdf has at this point of the stream */
    bool bold;
    int size_pt;

    /* the block elements that are open, with the style to go back to when they close. what is opened
     * past STYLE_DEPTH_MAX only gets counted: it has no style, and it is the first to close */
    struct {
        const char *name;       /* the name in blocks[], so the names can be compared as pointers */
        bool bold;
        int size_pt;
    } open[STYLE_DEPTH_MAX];
    size_t open_count;
    size_t open_overflow;
} emitter_t;

static void send_op(emitter_t *em, op_type_t type, const void *payload, size_t len) {
    if (em->ok && !ops_queue_send(em->queue, type, payload, len)) {
        em->ok = false;
    }
}

static void flush_text(emitter_t *em) {
    if (em->text_len > 0) {
        send_op(em, OP_TEXT, em->text, em->text_len * sizeof(em->text[0]));
        em->text_len = 0;
    }
}

/* every op but the text itself goes through here, the text that came before it is sent first */
static void put_op(emitter_t *em, op_type_t type, const void *payload, size_t len) {
    flush_text(em);
    send_op(em, type, payload, len);
}

static void put_text(emitter_t *em, unsigned cp) {
    if (em->text_len == OPS_TEXT_MAX) {
        flush_text(em);
    }
    em->text[em->text_len++] = cp;
}

static void put_block(emitter_t *em, block_kind_t kind) {
    const uint8_t payload = (uint8_t)kind;
    put_op(em, OP_BLOCK, &payload, sizeof(payload));
}

static void put_style(emitter_t *em, bool bold, int size_pt) {
    if (bold == em->bold && size_pt == em->size_pt) {
        return;
    }
    const op_style_t payload = {.bold = bold, .size_pt = (uint8_t)size_pt};
    put_op(em, OP_STYLE, &payload, sizeof(payload));
    em->bold = bold;
    em->size_pt = size_pt;
}

static void put_pre(emitter_t *em, bool on) {
    const uint8_t payload = on;
    put_op(em, OP_PRE, &payload, sizeof(payload));
}

/* the block entry of an element name, in lower case. NULL for the inline elements */
static const block_info_t *find_block(const char *name) {
    for (size_t i = 0; i < ARRAY_LEN(blocks); i++) {
        if (strcmp(name, blocks[i].name) == 0) {
            return &blocks[i];
        }
    }
    return NULL;
}

static bool lower_name(const char *name, size_t len, char *out, size_t cap) {
    if (len == 0 || len >= cap) {
        return false;
    }
    for (size_t i = 0; i < len; i++) {
        out[i] = (char)tolower((unsigned char)name[i]);
    }
    out[len] = '\0';
    return true;
}

/* the style of a block element that opens: the one of the parent, then the browser's for the element,
 * then the css map and the style attribute of the element, which come last so they win. false if the memory runs out */
static bool block_style(const emitter_t *em, const block_info_t *block, const tag_t *tag, bool *bold, int *size_pt) {
    *bold = block->bold ? true : em->bold;
    *size_pt = block->size_pt ? block->size_pt : em->size_pt;

    sbuf_t css = {0};
    const attr_t *style = find_attr(tag, "style");
    bool ok = collect_style(&css, tag, find_attr(tag, "class"), find_attr(tag, "id"));
    if (ok && style && style->value && style->value_len > 0) {
        ok = (css.len == 0 || sbuf_append(&css, "; ", 2)) && sbuf_append(&css, style->value, style->value_len);
    }
    if (ok && css.len > 0) {
        css_font_weight(css.data, bold);
        css_font_size(css.data, em->size_pt, OPS_BODY_SIZE_PT, size_pt);
    }
    free(css.data);
    return ok;
}

static void open_block(emitter_t *em, const block_info_t *block, const tag_t *tag) {
    put_block(em, block->kind);

    if (block->kind != BLOCK_CELL && !block->is_void && !tag->self_closing) {
        bool bold;
        int size_pt;
        if (!block_style(em, block, tag, &bold, &size_pt)) {
            em->ok = false;
            return;
        }
        if (em->open_count < STYLE_DEPTH_MAX) {
            em->open[em->open_count].name = block->name;
            em->open[em->open_count].bold = em->bold;
            em->open[em->open_count].size_pt = em->size_pt;
            em->open_count++;
            put_style(em, bold, size_pt);
        } else {
            em->open_overflow++;
        }
    }

    if (strcmp(block->name, "pre") == 0 && !tag->self_closing && em->pre_depth++ == 0) {
        put_pre(em, true);
    }
}

static void close_block(emitter_t *em, const block_info_t *block) {
    put_block(em, block->kind);

    if (block->kind != BLOCK_CELL && !block->is_void) {
        if (em->open_overflow > 0) {
            em->open_overflow--;
        } else {
            /* the innermost element of this name, whatever was left open inside of it is closed with it */
            for (size_t i = em->open_count; i > 0; i--) {
                if (em->open[i - 1].name == block->name) {
                    put_style(em, em->open[i - 1].bold, em->open[i - 1].size_pt);
                    em->open_count = i - 1;
                    break;
                }
            }
        }
    }

    if (strcmp(block->name, "pre") == 0 && em->pre_depth > 0 && --em->pre_depth == 0) {
        put_pre(em, false);
    }
}

static void emit_image(emitter_t *em, const tag_t *tag) {
    const attr_t *ref = NULL;
    if (is_tag(tag, "img")) {
        ref = find_attr(tag, "src");
    } else if (is_tag(tag, "image")) {
        ref = find_attr(tag, "xlink:href");
        if (!ref) {
            ref = find_attr(tag, "href");
        }
    }
    if (!ref || !ref->value) {
        return;
    }

    char path[PATH_MAX];
    const char *mime;
    if (!resolve_image(em->src_path, ref, path, sizeof(path), &mime)) {
        return;
    }

    /* the payload of an op_image_t, its path is the end of the structure */
    _Alignas(op_image_t) unsigned char payload[sizeof(op_image_t) + PATH_MAX];
    op_image_t *image = (op_image_t *)payload;
    const size_t path_len = strlen(path) + 1;
    memset(image->mime, 0, sizeof(image->mime));
    snprintf(image->mime, sizeof(image->mime), "%s", mime);
    memcpy(image->path, path, path_len);
    put_op(em, OP_IMAGE, payload, sizeof(op_image_t) + path_len);
}

/* skips an element whose content is never drawn (head, script, style, title): up to and
 * including its closing tag, found by name since a script can hold a '<' that is not markup */
static const char *skip_element(const char *p, const char *end, const char *name) {
    const size_t n = strlen(name);
    while (p < end) {
        const char *lt = memchr(p, '<', (size_t)(end - p));
        if (!lt) {
            return end;
        }
        if ((size_t)(end - lt) > n + 1 && lt[1] == '/' && strncasecmp(lt + 2, name, n) == 0) {
            const char *gt = memchr(lt, '>', (size_t)(end - lt));
            return gt ? gt + 1 : end;
        }
        p = lt + 1;
    }
    return end;
}

/* the place after the first close in [from, end), or end if there is none */
static const char *skip_past(const char *from, const char *end, const char *close) {
    const char *found = memmem(from, (size_t)(end - from), close, strlen(close));
    return found ? found + strlen(close) : end;
}

/* a character data section is text, only its '<' and '&' are not markup */
static const char *emit_cdata(emitter_t *em, const char *p, const char *end) {
    const char *stop = memmem(p, (size_t)(end - p), "]]>", 3);
    const char *section_end = stop ? stop : end;
    while (p < section_end && em->ok) {
        unsigned cp;
        p += utf8_decode(p, section_end, &cp);
        put_text(em, cp);
    }
    return stop ? stop + 3 : end;
}

static const char *emit_end_tag(emitter_t *em, const char *p, const char *end) {
    const char *gt = memchr(p, '>', (size_t)(end - p));
    const char *stop = gt ? gt + 1 : end;

    const char *name = p + 2;
    const char *name_end = name;
    while (name_end < stop && !isspace((unsigned char)*name_end) && *name_end != '>') {
        name_end++;
    }
    char lower[TOKEN_MAX];
    if (lower_name(name, (size_t)(name_end - name), lower, sizeof(lower))) {
        const block_info_t *block = find_block(lower);
        if (block) {
            close_block(em, block);
        }
    }
    return stop;
}

static const char *emit_start_tag_ops(emitter_t *em, const char *p, const char *end) {
    tag_t tag;
    if (!parse_start_tag(p, end, &tag)) {
        const char *gt = memchr(p, '>', (size_t)(end - p));
        return gt ? gt + 1 : end;
    }

    char lower[TOKEN_MAX];
    if (!lower_name(tag.name, tag.name_len, lower, sizeof(lower))) {
        return tag.end;
    }

    if (is_non_visual(&tag)) {
        /* meta, link and base have no content, the others hold something that is not text */
        if (tag.self_closing || is_tag(&tag, "meta") || is_tag(&tag, "link") || is_tag(&tag, "base")) {
            return tag.end;
        }
        return skip_element(tag.end, end, lower);
    }

    emit_image(em, &tag);

    const block_info_t *block = find_block(lower);
    if (block) {
        open_block(em, block, &tag);
    }
    return tag.end;
}

/* the entity at p (a '&') or, if it is not one, the '&' alone: puts the character in *cp and
 * returns the number of bytes it took */
static size_t entity_at(const char *p, const char *end, unsigned *cp) {
    size_t n = 0;
    const char *q = p + 1;
    while (q < end && n < ENTITY_LOOKAHEAD && (isalnum((unsigned char)*q) || (*q == '#' && n == 0))) {
        q++;
        n++;
    }
    if (n > 0 && q < end && *q == ';') {
        *cp = entity_codepoint(p + 1, n);
        return n + 2;
    }
    *cp = '&';
    return 1;
}

/* sends the document to the queue: its start, its ops, its end. false if the queue was aborted
 * (the pdf side failed) or the memory ran out */
static bool emit_document(const char *html, size_t len, const char *src_path, ops_queue_t *queue) {
    emitter_t em = {.queue = queue, .src_path = src_path, .ok = true, .size_pt = OPS_BODY_SIZE_PT};

    put_op(&em, OP_DOC_BEGIN, src_path, strlen(src_path) + 1);

    const char *p = html;
    const char *end = html + len;
    while (p < end && em.ok) {
        if (*p == '<') {
            if (starts_with(p, end, "<!--")) {
                p = skip_past(p + 4, end, "-->");
            } else if (starts_with(p, end, "<![CDATA[")) {
                p = emit_cdata(&em, p + 9, end);
            } else if (starts_with(p, end, "<?")) {
                p = skip_past(p + 2, end, "?>");
            } else if (starts_with(p, end, "<!")) {
                p = skip_past(p + 2, end, ">");
            } else if (starts_with(p, end, "</")) {
                p = emit_end_tag(&em, p, end);
            } else if (p + 1 < end && (isalpha((unsigned char)p[1]) || p[1] == '_' || p[1] == ':')) {
                p = emit_start_tag_ops(&em, p, end);
            } else {
                /* a '<' that does not start a tag, like the one in "a < b" */
                put_text(&em, '<');
                p++;
            }
            continue;
        }

        unsigned cp;
        p += (*p == '&') ? entity_at(p, end, &cp) : utf8_decode(p, end, &cp);
        put_text(&em, cp);
    }

    put_op(&em, OP_DOC_END, NULL, 0);
    return em.ok;
}

/* css files whose rules the css map holds right now, only load_all_css sets it, render_epub resets it */
static size_t warm_css_files;

static size_t count_css_files(void) {
    size_t count = 0;
    for (const content_item_t *item = first_content_item(CONTENT_CSS); item != NULL; item = item->next) {
        count++;
    }
    return count;
}

/* IMPORTANT: css loaded in memory must be always warm in process memory until the rendering finishes
 * every stylesheet is mapped here, once, before the first xhtml file is rendered, and the map is only
 * cleared by render_epub after the last one. the rules are heap memory of the process, so rendering
 * never reads a css file again and no document can be rendered while a stylesheet is missing from the
 * map. render_all_xhtml checks this (warm_css_files) and refuses to start if it does not hold */
static bool load_all_css(void) {
    warm_css_files = 0;
    for (const content_item_t *item = first_content_item(CONTENT_CSS); item != NULL; item = item->next) {
        printf("mapping css %s\n", item->path);
        if (!load_css_map(item->path)) {
            return false;
        }
        warm_css_files++;
    }
    return true;
}

static bool render_item(const content_item_t *item, ops_queue_t *out) {
    if (stop_requested()) {
        fprintf(stderr, "stopped by a signal, %s and the documents after it are not rendered\n", item->path);
        return false;
    }
    printf("rendering %s\n", item->path);

    if (item->length == item->size) {
        return emit_document((const char *)item->data, item->length, item->path, out);
    }

    /* larger than a chunk: the chunk only holds a piece, the whole document is needed */
    size_t len = 0;
    char *html = read_epub_file(item->path, RENDER_MAX_BYTES, &len);
    if (!html) {
        return false;
    }
    bool ok = emit_document(html, len, item->path, out);
    free(html);
    return ok;
}

static bool render_all_xhtml(ops_queue_t *out) {
    if (warm_css_files != count_css_files()) {
        fprintf(stderr, "the css files are not all mapped, refusing to render unstyled documents\n");
        return false;
    }

    const content_chunk_t *chunk = NULL;

    for (;;) {
        if (!next_content_chunk(CONTENT_XHTML, &chunk)) {
            return false;
        }
        if (chunk == NULL) {
            return true;
        }

        /* removing an item changes the chunk, so walk it with copies */
        content_item_t *item = chunk->first;
        size_t count = chunk->count;
        for (size_t i = 0; i < count; i++) {
            content_item_t *next = item->next;
            if (!render_item(item, out) || !remove_content_item(CONTENT_XHTML, item)) {
                return false;
            }
            item = next;
        }
    }
}

bool render_epub(ops_queue_t *out) {
    if (!load_content_map()) {
        return false;
    }

    if (lookup_content_path(CONTENT_XHTML) == NULL) {
        fprintf(stderr, "no xhtml content to render in %s\n", temp_epub_dir);
        clear_content_map();
        return false;
    }

    bool ok = load_all_css() && render_all_xhtml(out) && ops_queue_send(out, OP_END, NULL, 0);

    /* the only place the css map is cleared: the rendering is over, whether it worked or not */
    clear_css_map();
    warm_css_files = 0;
    clear_content_map();
    return ok;
}
