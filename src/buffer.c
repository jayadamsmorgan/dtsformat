#include "buffer.h"

#include <stdlib.h>
#include <string.h>

static int buffer_reserve(Buffer *buffer, size_t needed)
{
    char *next;
    size_t cap;

    if (needed <= buffer->cap) {
        return 1;
    }

    cap = buffer->cap ? buffer->cap : 128;
    while (cap < needed) {
        cap *= 2;
    }

    next = realloc(buffer->data, cap);
    if (!next) {
        return 0;
    }

    buffer->data = next;
    buffer->cap = cap;
    return 1;
}

void buffer_init(Buffer *buffer)
{
    buffer->data = NULL;
    buffer->len = 0;
    buffer->cap = 0;
}

void buffer_free(Buffer *buffer)
{
    free(buffer->data);
    buffer->data = NULL;
    buffer->len = 0;
    buffer->cap = 0;
}

int buffer_append_char(Buffer *buffer, char ch)
{
    if (!buffer_reserve(buffer, buffer->len + 2)) {
        return 0;
    }

    buffer->data[buffer->len++] = ch;
    buffer->data[buffer->len] = '\0';
    return 1;
}

int buffer_append_str(Buffer *buffer, const char *str)
{
    return buffer_append_n(buffer, str, strlen(str));
}

int buffer_append_n(Buffer *buffer, const char *str, size_t len)
{
    if (!buffer_reserve(buffer, buffer->len + len + 1)) {
        return 0;
    }

    memcpy(buffer->data + buffer->len, str, len);
    buffer->len += len;
    buffer->data[buffer->len] = '\0';
    return 1;
}
