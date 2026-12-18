//
// Created by jackisaac on 12/17/26.
//
#include <common/image_ops.h>
#include <common/encoding.h>
#include <common/macros.h>
#include <epub.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

static const struct {
    const char *ext;
    const char *mime;
} image_mimes[] = {
    {"jpg", "image/jpeg"}, {"jpeg", "image/jpeg"}, {"png", "image/png"},
    {"gif", "image/gif"}, {"svg", "image/svg+xml"}, {"webp", "image/webp"},
};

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

const char *image_mime(const char *path) {
    const char *ext = strrchr(path, '.');
    if (!ext) {
        return NULL;
    }
    ext++;

    for (size_t i = 0; i < ARRAY_LEN(image_mimes); i++) {
        if (strcasecmp(ext, image_mimes[i].ext) == 0) {
            return image_mimes[i].mime;
        }
    }
    return NULL;
}

FILE *open_image(const char *src_path, const attr_t *attr, const char **mime) {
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
        if (c == '%' && i + 2 < attr->value_len && HEX_VALUE(attr->value[i + 1]) >= 0 &&
            HEX_VALUE(attr->value[i + 2]) >= 0) {
            c = (char)(HEX_VALUE(attr->value[i + 1]) * 16 + HEX_VALUE(attr->value[i + 2]));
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
