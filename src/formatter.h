#ifndef DTSFORMAT_FORMATTER_H
#define DTSFORMAT_FORMATTER_H

#include "config.h"

char *format_dts_text(const char *input, const FormatConfig *config, char *error, unsigned long error_size);

#endif
