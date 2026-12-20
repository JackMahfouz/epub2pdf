//
// Created by jinix-c-machine on 12/13/26.
//
#include <epub.h>
#include <common/signal_ops.h>
#include <libgen.h>
#include <stdio.h>
#include <sys/stat.h>
#include <zip.h>
#include <unistd.h>
#include <string.h>
#include <errno.h>
#include <dirent.h>
#include <stdlib.h>

char temp_epub_dir[PATH_MAX];
char clean_epub_dir[PATH_MAX];

static size_t file_size(const char *path) {
    printf("opening %s\n", path);
    int err = 0;
    zip_t *za = zip_open(path, ZIP_RDONLY, &err);
    if (!za) {
        zip_error_t zerr;
        zip_error_init_with_code(&zerr, err);
        fprintf(stderr, "cannot open zip archive %s: %s\n", path, zip_error_strerror(&zerr));
        zip_error_fini(&zerr);
        return 0;
    }

    size_t total_size = 0;
    zip_int64_t num_entries = zip_get_num_entries(za, 0);
    for (zip_uint64_t i = 0; i < (zip_uint64_t)num_entries; i++) {
        zip_stat_t st;
        zip_stat_init(&st);
        if (zip_stat_index(za, i, 0, &st) == 0 && (st.valid & ZIP_STAT_SIZE)) {
            total_size += (size_t)st.size;
        }
    }

    zip_close(za);
    printf("total uncompressed size=%zu\n", total_size);
    return total_size;
}
//
bool create_epub_temp(char* epub_file) {
    printf("epub_path in create_epub_temp  %s\n", epub_file);
    char* name = basename(epub_file);
    printf("epub basename %s\n", name);
    /* the name comes from the command line, so it can be longer than the buffer */
    int n = snprintf(temp_epub_dir, sizeof(temp_epub_dir), "%s%s", TEMPDIR, name);
    if (n < 0 || (size_t)n >= sizeof(temp_epub_dir)) {
        fprintf(stderr, "epub file name too long: %s\n", name);
        temp_epub_dir[0] = '\0';
        return false;
    }
    printf("temp_epub_dir %s\n", temp_epub_dir);
    if (mkdir(temp_epub_dir, S_IRWXU)) {
        fprintf(stderr, "cannot create directory %s: %s\n", temp_epub_dir, strerror(errno));
        /* the path is forgotten, delete_epub_dir must never remove a directory we did not create,
         * for example the one an earlier run left behind */
        temp_epub_dir[0] = '\0';
        return false;
    }
    return true;
}

int ensure_parent_dirs(const char *full_path) {
    char tmp[PATH_MAX];
    size_t len = strlen(full_path);
    if (len == 0 || len >= sizeof(tmp)) {
        return -1;
    }
    memcpy(tmp, full_path, len + 1);

    for (char *p = tmp + 1; *p != '\0'; p++) {
        if (*p == '/') {
            *p = '\0';
            if (mkdir(tmp, S_IRWXU) != 0 && errno != EEXIST) {
                perror("mkdir");
                return -1;
            }
            *p = '/';
        }
    }
    return 0;
}

bool extract_epub(const char *epub_path) {
    printf("extracting.... %s\n", epub_path);
    size_t size = file_size(epub_path);
    printf("uncompressed size of entries %zu\n", size);

    int err = 0;
    zip_t *za = zip_open(epub_path, ZIP_RDONLY, &err);
    if (!za) {
        zip_error_t zerr;
        zip_error_init_with_code(&zerr, err);
        fprintf(stderr, "zip_open failed for %s: %s\n", epub_path, zip_error_strerror(&zerr));
        zip_error_fini(&zerr);
        return false;
    }

    bool ok = true;
    zip_int64_t num_entries = zip_get_num_entries(za, 0);
    char buf[8192];

    for (zip_uint64_t i = 0; i < (zip_uint64_t)num_entries; i++) {
        if (stop_requested()) {
            fprintf(stderr, "stopped by a signal, the epub is not fully extracted\n");
            ok = false;
            break;
        }
        zip_stat_t st;
        zip_stat_init(&st);
        if (zip_stat_index(za, i, 0, &st) != 0 || !(st.valid & ZIP_STAT_NAME)) {
            fprintf(stderr, "zip_stat_index failed at entry %llu\n", (unsigned long long)i);
            ok = false;
            break;
        }

        if (strstr(st.name, "..") != NULL) {
            fprintf(stderr, "skipping unsafe entry path: %s\n", st.name);
            continue;
        }

        char out_path[PATH_MAX];
        int written = snprintf(out_path, sizeof(out_path), "%s/%s", temp_epub_dir, st.name);
        if (written < 0 || (size_t)written >= sizeof(out_path)) {
            fprintf(stderr, "output path too long for entry %s\n", st.name);
            ok = false;
            break;
        }

        size_t name_len = strlen(st.name);
        if (name_len > 0 && st.name[name_len - 1] == '/') {
            if (ensure_parent_dirs(out_path) != 0 ||
                (mkdir(out_path, S_IRWXU) != 0 && errno != EEXIST)) {
                perror("mkdir entry");
                ok = false;
                break;
            }
            continue;
        }

        if (ensure_parent_dirs(out_path) != 0) {
            ok = false;
            break;
        }

        zip_file_t *zf = zip_fopen_index(za, i, 0);
        if (!zf) {
            fprintf(stderr, "zip_fopen_index failed for %s: %s\n", st.name, zip_strerror(za));
            ok = false;
            break;
        }

        FILE *out = fopen(out_path, "wb");
        if (!out) {
            perror("fopen output");
            zip_fclose(zf);
            ok = false;
            break;
        }

        zip_int64_t nbytes;
        while ((nbytes = zip_fread(zf, buf, sizeof(buf))) > 0) {
            if (fwrite(buf, 1, (size_t)nbytes, out) != (size_t)nbytes) {
                perror("fwrite");
                ok = false;
                break;
            }
        }

        if (nbytes < 0) {
            fprintf(stderr, "zip_fread failed for %s\n", st.name);
            ok = false;
        }

        fclose(out);
        zip_fclose(zf);

        if (!ok) {
            break;
        }
    }

    zip_close(za);
    return ok;
}

static int remove_tree(const char *path) {
    struct stat st;
    if (lstat(path, &st) != 0) {
        if (errno == ENOENT) {
            return 0;
        }
        perror("lstat");
        return -1;
    }

    /* Remove symlinks or non-directories directly without following links */
    if (S_ISLNK(st.st_mode) || !S_ISDIR(st.st_mode)) {
        if (unlink(path) != 0) {
            perror("unlink");
            return -1;
        }
        return 0;
    }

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
            fprintf(stderr, "path too long while deleting: %s/%s\n", path, ent->d_name);
            rc = -1;
            break;
        }

        if (remove_tree(child) != 0) {
            rc = -1;
            break;
        }
    }

    closedir(dir);

    if (rc == 0 && rmdir(path) != 0) {
        perror("rmdir");
        rc = -1;
    }

    return rc;
}

bool delete_epub_dir(void) {
    if (temp_epub_dir[0] == '\0') {
        return false;
    }
    printf("delete_epub %s\n", temp_epub_dir);
    if (remove_tree(temp_epub_dir) != 0) {
        return false;
    }
    /* gone: a second call has nothing to do, and the path must not be used for anything else */
    temp_epub_dir[0] = '\0';
    return true;
}

bool create_clean_dir(void) {
    if (temp_epub_dir[0] == '\0') {
        return false;
    }

    int n = snprintf(clean_epub_dir, sizeof(clean_epub_dir), "%s%s", temp_epub_dir, CLEAN_SUFFIX);
    if (n < 0 || (size_t)n >= sizeof(clean_epub_dir)) {
        fprintf(stderr, "clean directory path too long for %s\n", temp_epub_dir);
        clean_epub_dir[0] = '\0';
        return false;
    }

    /* on failure the path is forgotten, delete_clean_dir must never remove a directory we did not create */
    if (mkdir(clean_epub_dir, S_IRWXU) != 0) {
        fprintf(stderr, "cannot create directory %s\n", clean_epub_dir);
        clean_epub_dir[0] = '\0';
        return false;
    }
    return true;
}

bool delete_clean_dir(void) {
    if (clean_epub_dir[0] == '\0') {
        return false;
    }
    printf("delete_clean %s\n", clean_epub_dir);
    if (remove_tree(clean_epub_dir) != 0) {
        return false;
    }
    clean_epub_dir[0] = '\0';
    return true;
}

char *read_epub_file(const char *path, size_t max_size, size_t *size) {
    FILE *in = fopen(path, "rb");
    if (!in) {
        perror("fopen");
        return NULL;
    }

    struct stat st;
    if (fstat(fileno(in), &st) != 0 || !S_ISREG(st.st_mode)) {
        fprintf(stderr, "not a regular file: %s\n", path);
        fclose(in);
        return NULL;
    }
    if ((size_t)st.st_size > max_size) {
        fprintf(stderr, "file too large (%lld bytes, limit %zu): %s\n", (long long)st.st_size, max_size, path);
        fclose(in);
        return NULL;
    }

    size_t len = (size_t)st.st_size;
    char *data = malloc(len + 1);
    if (!data) {
        perror("malloc");
        fclose(in);
        return NULL;
    }

    if (fread(data, 1, len, in) != len) {
        fprintf(stderr, "failed to read %s\n", path);
        free(data);
        fclose(in);
        return NULL;
    }
    fclose(in);

    data[len] = '\0';
    *size = len;
    return data;
}
