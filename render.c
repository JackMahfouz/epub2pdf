//
// Created by jackisaac on 12/17/26.
//
#define _GNU_SOURCE /* memmem */
#include <render.h>
#include <common/encoding.h>
#include <common/html_ops.h>
#include <common/image_ops.h>
#include <common/macros.h>
#include <common/string_ops.h>
#include <content_map.h>
#include <css_map.h>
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

static bool render_item(const content_item_t *item) {
    /* same place inside the clean directory as inside the temp directory */
    const char *rel = item->path + strlen(temp_epub_dir) + 1;
    char out_path[PATH_MAX];
    int n = snprintf(out_path, sizeof(out_path), "%s/%s", clean_epub_dir, rel);
    if (n < 0 || (size_t)n >= sizeof(out_path)) {
        fprintf(stderr, "output path too long for %s\n", item->path);
        return false;
    }

    printf("rendering %s\n", item->path);
    if (item->length == item->size) {
        return render_to_file((const char *)item->data, item->length, item->path, out_path);
    }
    /* larger than a chunk: the chunk only holds a piece, the whole document is needed */
    return render_xhtml(item->path, out_path);
}

static bool render_all_xhtml(void) {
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
            if (!render_item(item) || !remove_content_item(CONTENT_XHTML, item)) {
                return false;
            }
            item = next;
        }
    }
}

bool render_epub(void) {
    if (!load_content_map()) {
        return false;
    }

    if (lookup_content_path(CONTENT_XHTML) == NULL) {
        fprintf(stderr, "no xhtml content to render in %s\n", temp_epub_dir);
        clear_content_map();
        return false;
    }

    bool ok = create_clean_dir() && load_all_css() && render_all_xhtml();
    if (!ok) {
        delete_clean_dir();
    }

    /* the only place the css map is cleared: the rendering is over, whether it worked or not */
    clear_css_map();
    warm_css_files = 0;
    clear_content_map();
    return ok;
}
