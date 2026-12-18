//
// Created by jackisaac on 12/16/26.
//
#define _GNU_SOURCE /* hcreate_r and friends, see content_table */
#include <content_map.h>
#include <common/string_ops.h>
#include <epub.h>
#include <dirent.h>
#include <errno.h>
#include <search.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#define META_DIR "META-INF/"

/* everything known about one content type, the hashtable points at these */
typedef struct {
    char path[PATH_MAX];        /* closest common parent directory of the files */
    content_item_t *head;       /* every file of the type */
    content_item_t *tail;
    content_item_t *cursor;     /* first file not fully served by a chunk yet */
    size_t cursor_offset;       /* bytes of the cursor file already served */
    content_chunk_t chunk;      /* files currently in memory */
} content_entry_t;

/* hashtable keys, hsearch keeps the pointer so they must outlive the table */
static const char *const type_names[CONTENT_TYPE_COUNT] = {
    [CONTENT_META] = "meta",
    [CONTENT_PACKAGE] = "package",
    [CONTENT_XHTML] = "xhtml",
    [CONTENT_CSS] = "css",
    [CONTENT_IMAGE] = "image",
    [CONTENT_FONT] = "font",
};

static const struct {
    const char *ext;
    content_type_t type;
} ext_types[] = {
    {"opf", CONTENT_PACKAGE}, {"ncx", CONTENT_PACKAGE},
    {"xhtml", CONTENT_XHTML}, {"html", CONTENT_XHTML}, {"htm", CONTENT_XHTML},
    {"css", CONTENT_CSS},
    {"jpg", CONTENT_IMAGE}, {"jpeg", CONTENT_IMAGE}, {"png", CONTENT_IMAGE},
    {"gif", CONTENT_IMAGE}, {"svg", CONTENT_IMAGE}, {"webp", CONTENT_IMAGE},
    {"ttf", CONTENT_FONT}, {"otf", CONTENT_FONT}, {"woff", CONTENT_FONT}, {"woff2", CONTENT_FONT},
};

static content_entry_t entries[CONTENT_TYPE_COUNT];

/* the hashtable lives in static storage, not behind the library's hidden hcreate state.
 * it is a GNU extension of search.h (hcreate_r), the POSIX hcreate has no table object.
 * the instance is private to this file, which is the only one in the program, so the
 * other files share it through the functions of content_map.h */
static struct hsearch_data content_table;
static bool map_ready = false;

static _Noreturn void panic(const char *reason) {
    fprintf(stderr, "content map panic: %s\n", reason);
    clear_content_map();
    exit(EXIT_FAILURE);
}

static bool classify(const char *rel_path, content_type_t *type) {
    if (strncmp(rel_path, META_DIR, sizeof(META_DIR) - 1) == 0) {
        *type = CONTENT_META;
        return true;
    }

    const char *ext = strrchr(rel_path, '.');
    const char *slash = strrchr(rel_path, '/');
    if (ext == NULL || (slash != NULL && ext < slash)) {
        return false;
    }
    ext++;

    for (size_t i = 0; i < sizeof(ext_types) / sizeof(ext_types[0]); i++) {
        if (strcasecmp(ext, ext_types[i].ext) == 0) {
            *type = ext_types[i].type;
            return true;
        }
    }
    return false;
}

/* cuts common down to the deepest directory that is also a parent of dir (or dir itself) */
static void narrow_to_common_dir(char *common, const char *dir) {
    size_t i = 0;
    size_t last_sep = 0;
    while (common[i] != '\0' && common[i] == dir[i]) {
        if (common[i] == '/') {
            last_sep = i;
        }
        i++;
    }

    bool common_ends = common[i] == '\0' || common[i] == '/';
    bool dir_ends = dir[i] == '\0' || dir[i] == '/';
    common[(common_ends && dir_ends) ? i : last_sep] = '\0';
}

static bool add_item(content_type_t type, const char *path, size_t size) {
    content_entry_t *entry = &entries[type];
    size_t len = strlen(path);

    content_item_t *item = calloc(1, sizeof(*item) + len + 1);
    if (!item) {
        perror("calloc");
        return false;
    }
    memcpy(item->path, path, len + 1);
    item->size = size;

    /* path is always "<root>/<name>" and shorter than PATH_MAX, see scan_tree */
    char dir[PATH_MAX];
    memcpy(dir, path, len + 1);
    *strrchr(dir, '/') = '\0';

    if (entry->head == NULL) {
        memcpy(entry->path, dir, strlen(dir) + 1);
        entry->head = item;
        entry->cursor = item;
    } else {
        narrow_to_common_dir(entry->path, dir);
        entry->tail->next = item;
    }
    entry->tail = item;
    return true;
}

static int scan_tree(const char *path, size_t root_len) {
    DIR *dir = opendir(path);
    if (!dir) {
        perror("opendir");
        return -1;
    }

    int rc = 0;
    struct dirent *ent;
    while ((ent = readdir(dir)) != NULL) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) {
            continue;
        }

        char child[PATH_MAX];

        int n = snprintf(child, sizeof(child), "%s/%s", path, ent->d_name);
        if (n < 0 || (size_t)n >= sizeof(child)) {
            fprintf(stderr, "path too long while mapping: %s/%s\n", path, ent->d_name);
            rc = -1;
            break;
        }

        struct stat st;
        if (lstat(child, &st) != 0) {
            perror("lstat");
            rc = -1;
            break;
        }

        if (S_ISDIR(st.st_mode)) {
            if (scan_tree(child, root_len) != 0) {
                rc = -1;
                break;
            }
            continue;
        }

        /* symlinks and special files are never followed, same as remove_tree */
        if (!S_ISREG(st.st_mode)) {
            continue;
        }

        content_type_t type;
        if (classify(child + root_len + 1, &type) && !add_item(type, child, (size_t)st.st_size)) {
            rc = -1;
            break;
        }
    }

    closedir(dir);
    return rc;
}

static content_entry_t *find_entry(content_type_t type) {
    if (!map_ready || (int)type < 0 || type >= CONTENT_TYPE_COUNT) {
        return NULL;
    }

    ENTRY query = {.key = (char *)type_names[type], .data = NULL};
    ENTRY *found = NULL;
    if (hsearch_r(query, FIND, &found, &content_table) == 0) {
        return NULL;
    }
    return found->data;
}

/* loads length bytes of the file starting at offset into the item */
static bool read_item(content_item_t *item, size_t offset, size_t length) {
    FILE *in = fopen(item->path, "rb");
    if (!in) {
        perror("fopen content");
        return false;
    }

    unsigned char *data = malloc(length + 1);
    if (!data) {
        perror("malloc");
        fclose(in);
        return false;
    }

    if (fseeko(in, (off_t)offset, SEEK_SET) != 0 || fread(data, 1, length, in) != length) {
        fprintf(stderr, "failed to read %s\n", item->path);
        free(data);
        fclose(in);
        return false;
    }
    fclose(in);

    data[length] = '\0';
    item->data = data;
    item->offset = offset;
    item->length = length;
    return true;
}

static void release_chunk(content_entry_t *entry) {
    content_item_t *item = entry->chunk.first;
    for (size_t i = 0; i < entry->chunk.count && item != NULL; i++, item = item->next) {
        free(item->data);
        item->data = NULL;
        item->offset = 0;
        item->length = 0;
    }
    memset(&entry->chunk, 0, sizeof(entry->chunk));
}

static int compare_items(const void *a, const void *b) {
    const content_item_t *x = *(const content_item_t *const *)a;
    const content_item_t *y = *(const content_item_t *const *)b;
    return natural_compare(x->path, y->path);
}

/* the scan meets the files in the order the file system lists them, which means nothing: the files of
 * the type are chained in the natural order of their paths instead, so they are served (and rendered)
 * in a stable order, and "ch2" comes before "ch10". nothing is served yet, so the cursor starts over */
static bool sort_entry(content_entry_t *entry) {
    size_t count = 0;
    for (content_item_t *item = entry->head; item != NULL; item = item->next) {
        count++;
    }
    if (count < 2) {
        return true;
    }

    content_item_t **items = malloc(count * sizeof(*items));
    if (!items) {
        perror("malloc");
        return false;
    }
    size_t i = 0;
    for (content_item_t *item = entry->head; item != NULL; item = item->next) {
        items[i++] = item;
    }

    qsort(items, count, sizeof(*items), compare_items);

    for (i = 0; i + 1 < count; i++) {
        items[i]->next = items[i + 1];
    }
    items[count - 1]->next = NULL;
    entry->head = items[0];
    entry->tail = items[count - 1];
    entry->cursor = items[0];
    entry->cursor_offset = 0;

    free(items);
    return true;
}

bool load_content_map(void) {
    if (temp_epub_dir[0] == '\0') {
        panic("temp_epub_dir is empty, create_epub_temp must run before the content map is loaded");
    }

    /* hcreate_r cannot be called twice without hdestroy_r, so a reload starts clean */
    clear_content_map();

    printf("mapping %s\n", temp_epub_dir);
    if (scan_tree(temp_epub_dir, strlen(temp_epub_dir)) != 0) {
        clear_content_map();
        return false;
    }

    for (int t = 0; t < CONTENT_TYPE_COUNT; t++) {
        if (!sort_entry(&entries[t])) {
            clear_content_map();
            return false;
        }
    }

    if (hcreate_r(CONTENT_TYPE_COUNT * 2, &content_table) == 0) {
        perror("hcreate_r");
        clear_content_map();
        return false;
    }
    map_ready = true;

    for (int t = 0; t < CONTENT_TYPE_COUNT; t++) {
        if (entries[t].head == NULL) {
            continue;
        }

        ENTRY item = {.key = (char *)type_names[t], .data = &entries[t]};
        ENTRY *stored = NULL;
        if (hsearch_r(item, ENTER, &stored, &content_table) == 0) {
            perror("hsearch_r");
            clear_content_map();
            return false;
        }
    }
    return true;
}

const char *lookup_content_path(content_type_t type) {
    content_entry_t *entry = find_entry(type);
    /* the hashtable cannot drop a key, a type whose files were all removed is reported as empty here */
    return (entry && entry->head) ? entry->path : NULL;
}

const content_item_t *first_content_item(content_type_t type) {
    content_entry_t *entry = find_entry(type);
    return entry ? entry->head : NULL;
}

bool remove_content_item(content_type_t type, content_item_t *item) {
    content_entry_t *entry = find_entry(type);
    if (!entry || !item) {
        return false;
    }

    content_item_t *prev = NULL;
    content_item_t *cur = entry->head;
    while (cur != NULL && cur != item) {
        prev = cur;
        cur = cur->next;
    }
    if (cur == NULL) {
        return false;
    }

    /* the file goes first, if it cannot be deleted the map still matches the disk */
    if (unlink(item->path) != 0 && errno != ENOENT) {
        perror("unlink");
        return false;
    }

    if (prev) {
        prev->next = item->next;
    } else {
        entry->head = item->next;
    }
    if (entry->tail == item) {
        entry->tail = prev;
    }

    /* the remaining pieces of a file removed halfway through its chunks are skipped */
    if (entry->cursor == item) {
        entry->cursor = item->next;
        entry->cursor_offset = 0;
    }

    /* an item holding data is part of the chunk in memory */
    if (item->data != NULL) {
        entry->chunk.count--;
        entry->chunk.bytes -= item->length;
        if (entry->chunk.first == item) {
            entry->chunk.first = entry->chunk.count > 0 ? item->next : NULL;
        }
    }

    free(item->data);
    free(item);
    return true;
}

bool next_content_chunk(content_type_t type, const content_chunk_t **chunk) {
    *chunk = NULL;

    content_entry_t *entry = find_entry(type);
    if (!entry) {
        return false;
    }

    /* only one chunk per type is kept in memory */
    release_chunk(entry);

    content_chunk_t *loaded = &entry->chunk;
    size_t start_offset = entry->cursor_offset;
    loaded->first = entry->cursor;
    while (entry->cursor != NULL && loaded->count < CONTENT_CHUNK_MAX_ITEMS) {
        content_item_t *item = entry->cursor;
        size_t remaining = item->size - entry->cursor_offset;
        size_t room = CONTENT_CHUNK_MAX_BYTES - loaded->bytes;
        size_t length = remaining;

        if (remaining > room) {
            /* does not fit next to what is already loaded, it opens the next chunk */
            if (loaded->count > 0) {
                break;
            }
            /* larger than a whole chunk, it is chunked: served one chunk of bytes at a time */
            length = CONTENT_CHUNK_MAX_BYTES;
        }

        if (!read_item(item, entry->cursor_offset, length)) {
            entry->cursor = loaded->first;
            entry->cursor_offset = start_offset;
            release_chunk(entry);
            return false;
        }
        loaded->count++;
        loaded->bytes += length;

        if (length == remaining) {
            entry->cursor = item->next;
            entry->cursor_offset = 0;
        } else {
            entry->cursor_offset += length;
        }
    }

    if (loaded->count > 0) {
        *chunk = loaded;
    }
    return true;
}

void clear_content_chunk(content_type_t type) {
    content_entry_t *entry = find_entry(type);
    if (entry) {
        release_chunk(entry);
    }
}

void clear_content_map(void) {
    for (int t = 0; t < CONTENT_TYPE_COUNT; t++) {
        content_item_t *item = entries[t].head;
        while (item != NULL) {
            content_item_t *next = item->next;
            free(item->data);
            free(item);
            item = next;
        }
        memset(&entries[t], 0, sizeof(entries[t]));
    }

    if (map_ready) {
        hdestroy_r(&content_table);
        map_ready = false;
    }
}
