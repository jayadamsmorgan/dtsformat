#ifndef DTSFORMAT_CONFIG_H
#define DTSFORMAT_CONFIG_H

#include <stddef.h>

typedef enum {
    USE_TAB_NEVER = 0,
    USE_TAB_ALWAYS = 1,
} UseTabStyle;

typedef struct {
    UseTabStyle use_tab;
    int indent_width;
    int column_limit;
} FormatConfig;

void config_set_defaults(FormatConfig *config);
int config_load_for_path(FormatConfig *config, const char *path, char *resolved_path, size_t resolved_path_size);
int config_load_file(FormatConfig *config, const char *path);

#endif
