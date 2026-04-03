#ifndef DTSFORMAT_BUFFER_H
#define DTSFORMAT_BUFFER_H

#include <stddef.h>

typedef struct {
    char *data;
    size_t len;
    size_t cap;
} Buffer;

void buffer_init(Buffer *buffer);
void buffer_free(Buffer *buffer);
int buffer_append_char(Buffer *buffer, char ch);
int buffer_append_str(Buffer *buffer, const char *str);
int buffer_append_n(Buffer *buffer, const char *str, size_t len);

#endif
