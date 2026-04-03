#include "config.h"

#include <ctype.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

static void trim(char *text)
{
    char *start;
    char *end;

    start = text;
    while (*start && isspace((unsigned char)*start)) {
        start++;
    }

    if (start != text) {
        memmove(text, start, strlen(start) + 1);
    }

    end = text + strlen(text);
    while (end > text && isspace((unsigned char)end[-1])) {
        end--;
    }
    *end = '\0';
}

static int file_exists(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

static int parse_use_tab(FormatConfig *config, const char *value)
{
    if (strcmp(value, "Always") == 0 || strcmp(value, "true") == 0 || strcmp(value, "True") == 0) {
        config->use_tab = USE_TAB_ALWAYS;
        return 1;
    }

    if (strcmp(value, "Never") == 0 || strcmp(value, "false") == 0 || strcmp(value, "False") == 0) {
        config->use_tab = USE_TAB_NEVER;
        return 1;
    }

    return 0;
}

static int parse_positive_int(int *out, const char *value)
{
    char *end;
    long parsed;

    parsed = strtol(value, &end, 10);
    if (*value == '\0' || *end != '\0' || parsed <= 0 || parsed > INT_MAX) {
        return 0;
    }

    *out = (int)parsed;
    return 1;
}

void config_set_defaults(FormatConfig *config)
{
    config->use_tab = USE_TAB_NEVER;
    config->indent_width = 4;
    config->column_limit = 100;
}

int config_load_file(FormatConfig *config, const char *path)
{
    char line[1024];
    FILE *file;
    int line_no;

    file = fopen(path, "r");
    if (!file) {
        return 0;
    }

    line_no = 0;
    while (fgets(line, sizeof(line), file)) {
        char *colon;
        char *key;
        char *value;

        line_no++;
        trim(line);
        if (line[0] == '\0' || line[0] == '#') {
            continue;
        }

        colon = strchr(line, ':');
        if (!colon) {
            fclose(file);
            return -line_no;
        }

        *colon = '\0';
        key = line;
        value = colon + 1;
        trim(key);
        trim(value);

        if (strcmp(key, "UseTab") == 0) {
            if (!parse_use_tab(config, value)) {
                fclose(file);
                return -line_no;
            }
        } else if (strcmp(key, "IndentWidth") == 0) {
            if (!parse_positive_int(&config->indent_width, value)) {
                fclose(file);
                return -line_no;
            }
        } else if (strcmp(key, "ColumnLimit") == 0) {
            if (!parse_positive_int(&config->column_limit, value)) {
                fclose(file);
                return -line_no;
            }
        } else {
            fclose(file);
            return -line_no;
        }
    }

    fclose(file);
    return 1;
}

static int dirname_from_path(const char *path, char *dir, size_t dir_size)
{
    const char *slash;
    size_t len;

    slash = strrchr(path, '/');
    if (!slash) {
        if (dir_size < 2) {
            return 0;
        }
        dir[0] = '.';
        dir[1] = '\0';
        return 1;
    }

    len = (size_t)(slash - path);
    if (len == 0) {
        len = 1;
    }

    if (len + 1 > dir_size) {
        return 0;
    }

    memcpy(dir, path, len);
    dir[len] = '\0';
    return 1;
}

static int search_upwards(FormatConfig *config, const char *start_dir, char *resolved_path, size_t resolved_path_size)
{
    char current[PATH_MAX];

    if (strlen(start_dir) >= sizeof(current)) {
        return 0;
    }

    strcpy(current, start_dir);
    while (1) {
        char candidate[PATH_MAX];
        char *slash;
        int rc;

        rc = snprintf(candidate, sizeof(candidate), "%s/.dtsformat", current);
        if (rc < 0 || (size_t)rc >= sizeof(candidate)) {
            return 0;
        }

        if (file_exists(candidate)) {
            int load_rc = config_load_file(config, candidate);
            if (load_rc <= 0) {
                return load_rc;
            }

            if (resolved_path && resolved_path_size > 0) {
                strncpy(resolved_path, candidate, resolved_path_size - 1);
                resolved_path[resolved_path_size - 1] = '\0';
            }
            return 1;
        }

        if (strcmp(current, ".") == 0) {
            if (!getcwd(current, sizeof(current))) {
                return 0;
            }
            continue;
        }

        if (strcmp(current, "/") == 0) {
            break;
        }

        slash = strrchr(current, '/');
        if (!slash) {
            strcpy(current, "/");
        } else if (slash == current) {
            current[1] = '\0';
        } else {
            *slash = '\0';
        }
    }

    return 0;
}

int config_load_for_path(FormatConfig *config, const char *path, char *resolved_path, size_t resolved_path_size)
{
    char dir[PATH_MAX];

    config_set_defaults(config);

    if (!path || strcmp(path, "-") == 0) {
        return search_upwards(config, ".", resolved_path, resolved_path_size);
    }

    if (!dirname_from_path(path, dir, sizeof(dir))) {
        return 0;
    }

    return search_upwards(config, dir, resolved_path, resolved_path_size);
}
