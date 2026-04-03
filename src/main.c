#include "config.h"
#include "formatter.h"

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

static char *read_stream(FILE *stream)
{
    char chunk[4096];
    char *data = NULL;
    size_t len = 0;
    size_t cap = 0;

    while (!feof(stream)) {
        size_t n = fread(chunk, 1, sizeof(chunk), stream);
        if (n == 0) {
            if (ferror(stream)) {
                free(data);
                return NULL;
            }
            break;
        }

        if (len + n + 1 > cap) {
            size_t next_cap = cap ? cap * 2 : 8192;
            char *next;

            while (next_cap < len + n + 1) {
                next_cap *= 2;
            }

            next = realloc(data, next_cap);
            if (!next) {
                free(data);
                return NULL;
            }
            data = next;
            cap = next_cap;
        }

        memcpy(data + len, chunk, n);
        len += n;
    }

    if (!data) {
        data = malloc(1);
        if (!data) {
            return NULL;
        }
    }
    data[len] = '\0';
    return data;
}

static char *read_file(const char *path)
{
    FILE *file;
    char *data;

    file = fopen(path, "rb");
    if (!file) {
        return NULL;
    }

    data = read_stream(file);
    fclose(file);
    return data;
}

static int write_file(const char *path, const char *contents)
{
    FILE *file = fopen(path, "wb");
    size_t len;

    if (!file) {
        return 0;
    }

    len = strlen(contents);
    if (fwrite(contents, 1, len, file) != len) {
        fclose(file);
        return 0;
    }

    if (fclose(file) != 0) {
        return 0;
    }

    return 1;
}

static void usage(FILE *stream)
{
    fprintf(stream, "usage: dtsformat [--in-place] [--config PATH] [FILE ...]\n");
}

int main(int argc, char **argv)
{
    const char *config_override = NULL;
    int in_place = 0;
    int argi = 1;
    int file_start;

    while (argi < argc) {
        if (strcmp(argv[argi], "--in-place") == 0 || strcmp(argv[argi], "-i") == 0) {
            in_place = 1;
            argi++;
        } else if (strcmp(argv[argi], "--config") == 0) {
            argi++;
            if (argi >= argc) {
                usage(stderr);
                return 2;
            }
            config_override = argv[argi++];
        } else if (strcmp(argv[argi], "--help") == 0 || strcmp(argv[argi], "-h") == 0) {
            usage(stdout);
            return 0;
        } else {
            break;
        }
    }

    file_start = argi;
    if (in_place && file_start >= argc) {
        fprintf(stderr, "--in-place requires at least one file\n");
        return 2;
    }

    if (file_start >= argc) {
        FormatConfig config;
        char config_path[PATH_MAX];
        char error[256];
        char *input;
        char *formatted;

        if (config_override) {
            config_set_defaults(&config);
            if (config_load_file(&config, config_override) <= 0) {
                fprintf(stderr, "failed to load config: %s\n", config_override);
                return 1;
            }
        } else {
            (void)config_load_for_path(&config, "-", config_path, sizeof(config_path));
        }

        input = read_stream(stdin);
        if (!input) {
            perror("stdin");
            return 1;
        }

        formatted = format_dts_text(input, &config, error, sizeof(error));
        free(input);
        if (!formatted) {
            fprintf(stderr, "format error: %s\n", error);
            return 1;
        }

        fputs(formatted, stdout);
        free(formatted);
        return 0;
    }

    for (; argi < argc; argi++) {
        const char *path = argv[argi];
        FormatConfig config;
        char config_path[PATH_MAX];
        char error[256];
        char *input;
        char *formatted;

        if (config_override) {
            config_set_defaults(&config);
            if (config_load_file(&config, config_override) <= 0) {
                fprintf(stderr, "failed to load config: %s\n", config_override);
                return 1;
            }
        } else {
            int config_rc = config_load_for_path(&config, path, config_path, sizeof(config_path));
            if (config_rc < 0) {
                fprintf(stderr, "invalid config in %s (line %d)\n", config_path, -config_rc);
                return 1;
            }
            if (config_rc == 0) {
                config_set_defaults(&config);
            }
        }

        input = read_file(path);
        if (!input) {
            fprintf(stderr, "failed to read %s: %s\n", path, strerror(errno));
            return 1;
        }

        formatted = format_dts_text(input, &config, error, sizeof(error));
        free(input);
        if (!formatted) {
            fprintf(stderr, "format error in %s: %s\n", path, error);
            return 1;
        }

        if (in_place) {
            if (!write_file(path, formatted)) {
                fprintf(stderr, "failed to write %s: %s\n", path, strerror(errno));
                free(formatted);
                return 1;
            }
        } else {
            fputs(formatted, stdout);
        }

        free(formatted);
    }

    return 0;
}
