//
// Created by jackisaac on 12/17/26.
//
#define _GNU_SOURCE /* memmem */
#include <render.h>
#include <content_map.h>
#include <css_map.h>
#include <epub.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#define MAX_ATTRS 32
#define TOKEN_MAX 128
#define KEY_MAX 256
#define BASE64_BLOCK (3 * 1024)

typedef struct {
    const char *name;
    size_t name_len;
    const char *value;          /* NULL when the attribute has no value */
    size_t value_len;
} attr_t;

/* a start tag read in place, nothing is copied from the document */
typedef struct {
    const char *name;
    size_t name_len;
    attr_t attrs[MAX_ATTRS];
    size_t attr_count;
    bool self_closing;
    const char *end;            /* first byte after the '>' */
} tag_t;

typedef struct {
    char *data;
    size_t len;
    size_t cap;
} sbuf_t;

static const struct {
    const char *ext;
    const char *mime;
} image_mimes[] = {
    {"jpg", "image/jpeg"}, {"jpeg", "image/jpeg"}, {"png", "image/png"},
    {"gif", "image/gif"}, {"svg", "image/svg+xml"}, {"webp", "image/webp"},
};

/* constructs copied as they are, up to their closing sequence */
static const struct {
    const char *open;
    const char *close;
} verbatim_spans[] = {
    {"<!--", "-->"}, {"<![CDATA[", "]]>"}, {"<?", "?>"}, {"<!", ">"}, {"</", ">"},
};

/* elements that are never drawn, a style attribute on them is only noise */
static const char *const non_visual[] = {"head", "title", "meta", "link", "script", "style", "base"};

static bool sbuf_append(sbuf_t *sb, const char *text, size_t n) {
    if (sb->len + n + 1 > sb->cap) {
        size_t cap = sb->cap ? sb->cap : 128;
        while (cap < sb->len + n + 1) {
            cap *= 2;// TODO: add memory boundary checking to avoid buffer over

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

// TODO: mover starts_with for strings to a new c file in common/ named string_ops which is private
static bool starts_with(const char *p, const char *end, const char *prefix) {
    size_t n = strlen(prefix);
    return (size_t)(end - p) >= n && memcmp(p, prefix, n) == 0;
}
//TODO move is_tag(), find_attrs(), is_stylesheet_link() to a new c file in common/ named html_ops which is private
static bool is_tag(const tag_t *tag, const char *name) {
    size_t n = strlen(name);
    return tag->name_len == n && strncasecmp(tag->name, name, n) == 0;
}

static const attr_t *find_attr(const tag_t *tag, const char *name) {
    size_t n = strlen(name);
    for (size_t i = 0; i < tag->attr_count; i++) {
        const attr_t *attr = &tag->attrs[i];
        if (attr->name_len == n && strncasecmp(attr->name, name, n) == 0) {
            return attr;
        }
    }
    return NULL;
}

static bool is_stylesheet_link(const tag_t *tag) {
    const attr_t *rel = find_attr(tag, "rel");
    if (!is_tag(tag, "link") || !rel || !rel->value) {
        return false;
    }

    const size_t n = strlen("stylesheet");
    for (size_t i = 0; i + n <= rel->value_len; i++) {
        if (strncasecmp(rel->value + i, "stylesheet", n) == 0) {
            return true;
        }
    }
    return false;
}
// TODO: add to html ops, also move the tag_t and its dependacies to html_ops
static bool is_non_visual(const tag_t *tag) {
    //TODO: move this "sizeof(non_visual) / sizeof(non_visual[0])" as #define macro for readablity
    for (size_t i = 0; i < sizeof(non_visual) / sizeof(non_visual[0]); i++) {
        if (is_tag(tag, non_visual[i])) {
            return true;
        }
    }
    return false;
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
//TODO move put_base64() in common/ named encoding, define it as multiline macro, do the same for put_base_64_file
static void put_base64(const unsigned char *in, size_t n, FILE *out) {
    static const char table[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

    for (size_t i = 0; i < n; i += 3) {
        size_t left = n - i;
        unsigned v = (unsigned)in[i] << 16;
        if (left > 1) {
            v |= (unsigned)in[i + 1] << 8;
        }
        if (left > 2) {
            v |= in[i + 2];
        }

        char quad[4] = {
            table[(v >> 18) & 63],
            table[(v >> 12) & 63],
            left > 1 ? table[(v >> 6) & 63] : '=',
            left > 2 ? table[v & 63] : '=',
        };
        fwrite(quad, 1, sizeof(quad), out);
    }
}

/* streams the file as base64, one block at a time: an image is never held in memory.
 * every block but the last is a multiple of 3 bytes, so the padding only lands at the end */
static bool put_base64_file(FILE *in, FILE *out) {
    unsigned char block[BASE64_BLOCK];
    size_t n;

    while ((n = fread(block, 1, sizeof(block), in)) > 0) {
        put_base64(block, n, out);
    }
    return !ferror(in);
}

//TODO: move function as macro in the encoding header file
static int hex_value(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

/* removes "." and ".." segments and repeated '/' in place, false if the path climbs above its start */
static bool normalize_rel(char *path) {
    char *w = path;
    const char *r = path;

    while (*r != '\0') {
        while (*r == '/') {
            r++;
        }
        if (*r == '\0') {
            break;
        }

        const char *seg = r;
        while (*r != '\0' && *r != '/') {
            r++;
        }
        size_t n = (size_t)(r - seg);

        if (n == 1 && seg[0] == '.') {
            continue;
        }
        if (n == 2 && seg[0] == '.' && seg[1] == '.') {
            if (w == path) {
                return false;
            }
            char *start = w;
            while (start > path && start[-1] != '/') {
                start--;
            }
            w = (start == path) ? path : start - 1;
            continue;
        }

        if (w != path) {
            *w++ = '/';
        }
        memmove(w, seg, n);
        w += n;
    }

    *w = '\0';
    return w != path;
}

//TODO move to common/ as image_ops -> functions image_mime(), open_image()
static const char *image_mime(const char *path) {
    const char *ext = strrchr(path, '.');
    if (!ext) {
        return NULL;
    }
    ext++;

    for (size_t i = 0; i < sizeof(image_mimes) / sizeof(image_mimes[0]); i++) {
        if (strcasecmp(ext, image_mimes[i].ext) == 0) {
            return image_mimes[i].mime;
        }
    }
    return NULL;
}

/* opens the image the attribute points at, NULL if it is not one we embed: an external or data:
 * uri, an unknown type, a file that is not there, or a path that leaves temp_epub_dir.
 * the reference is relative to the xhtml file (or to the epub root when it starts with '/') */
static FILE *open_image(const char *src_path, const attr_t *attr, const char **mime) {
    size_t root_len = strlen(temp_epub_dir);
    if (root_len == 0) {
        return NULL;
    }

    char ref[PATH_MAX];
    size_t n = 0;
    for (size_t i = 0; i < attr->value_len; i++) {
        char c = attr->value[i];
        if (c == '?' || c == '#') {
            break;
        }
        if (c == '%' && i + 2 < attr->value_len && hex_value(attr->value[i + 1]) >= 0 &&
            hex_value(attr->value[i + 2]) >= 0) {
            c = (char)(hex_value(attr->value[i + 1]) * 16 + hex_value(attr->value[i + 2]));
            i += 2;
        }
        if (c == '\0' || n + 1 >= sizeof(ref)) {
            return NULL;
        }
        ref[n++] = c;
    }
    ref[n] = '\0';

    /* "http:", "data:"... the scheme ends before any '/', and "//host/..." is external too */
    if (n == 0 || ref[strcspn(ref, ":/")] == ':' || (ref[0] == '/' && ref[1] == '/')) {
        return NULL;
    }

    char rel[PATH_MAX];
    if (ref[0] == '/') {
        snprintf(rel, sizeof(rel), "%s", ref + 1);
    } else {
        if (strncmp(src_path, temp_epub_dir, root_len) != 0 || src_path[root_len] != '/') {
            return NULL;
        }
        const char *src_rel = src_path + root_len + 1;
        const char *slash = strrchr(src_rel, '/');
        int w = snprintf(rel, sizeof(rel), "%.*s%s%s", slash ? (int)(slash - src_rel) : 0, src_rel, slash ? "/" : "", ref);
        if (w < 0 || (size_t)w >= sizeof(rel)) {
            return NULL;
        }
    }

    char full[PATH_MAX];
    if (!normalize_rel(rel)) {
        fprintf(stderr, "image outside of the epub, left as it is: %.*s\n", (int)attr->value_len, attr->value);
        return NULL;
    }
    int w = snprintf(full, sizeof(full), "%s/%s", temp_epub_dir, rel);
    if (w < 0 || (size_t)w >= sizeof(full)) {
        return NULL;
    }

    *mime = image_mime(full);
    if (!*mime) {
        return NULL;
    }

    struct stat st;
    if (lstat(full, &st) != 0 || !S_ISREG(st.st_mode)) {
        fprintf(stderr, "image not found, left as it is: %s\n", full);
        return NULL;
    }
    return fopen(full, "rb");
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
            ok = put_base64_file(img, out) && ok;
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
        for (size_t i = 0; i < sizeof(verbatim_spans) / sizeof(verbatim_spans[0]); i++) {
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

//IMPORTANT: css loaded in memory must be always warm in process memory until the rendering finishes
static bool load_all_css(void) {
    for (const content_item_t *item = first_content_item(CONTENT_CSS); item != NULL; item = item->next) {
        printf("mapping css %s\n", item->path);
        if (!load_css_map(item->path)) {
            return false;
        }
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

    clear_css_map();
    clear_content_map();
    return ok;
}
