#include "formatter.h"

#include "buffer.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef enum {
    TOKEN_WORD,
    TOKEN_STRING,
    TOKEN_COMMENT,
    TOKEN_DIRECTIVE,
    TOKEN_BLANKLINE,
    TOKEN_SYMBOL,
} TokenType;

typedef struct {
    TokenType type;
    char *text;
    char symbol;
    int at_line_start;
} Token;

typedef struct {
    Token *items;
    size_t len;
    size_t cap;
} TokenList;

typedef struct {
    Buffer out;
    const FormatConfig *config;
    int indent_level;
    int line_length;
    int at_line_start;
    int property_continuation;
} Writer;

static void token_list_free(TokenList *list)
{
    size_t i;

    for (i = 0; i < list->len; i++) {
        free(list->items[i].text);
    }
    free(list->items);
    list->items = NULL;
    list->len = 0;
    list->cap = 0;
}

static int token_list_push(TokenList *list, Token token)
{
    Token *next;
    size_t cap;

    if (list->len == list->cap) {
        cap = list->cap ? list->cap * 2 : 128;
        next = realloc(list->items, cap * sizeof(*next));
        if (!next) {
            return 0;
        }
        list->items = next;
        list->cap = cap;
    }

    list->items[list->len++] = token;
    return 1;
}

static char *copy_range(const char *start, size_t len)
{
    char *copy = malloc(len + 1);
    if (!copy) {
        return NULL;
    }

    memcpy(copy, start, len);
    copy[len] = '\0';
    return copy;
}

static int lex_symbol(TokenList *tokens, char symbol, int at_line_start)
{
    Token token;

    token.type = TOKEN_SYMBOL;
    token.symbol = symbol;
    token.text = NULL;
    token.at_line_start = at_line_start;
    return token_list_push(tokens, token);
}

static int lex_text(TokenList *tokens, TokenType type, const char *start, size_t len, int at_line_start)
{
    Token token;

    token.type = type;
    token.symbol = '\0';
    token.at_line_start = at_line_start;
    token.text = copy_range(start, len);
    if (!token.text) {
        return 0;
    }

    if (!token_list_push(tokens, token)) {
        free(token.text);
        return 0;
    }

    return 1;
}

static int is_symbol_char(char ch)
{
    switch (ch) {
    case '{':
    case '}':
    case '[':
    case ']':
    case '<':
    case '>':
    case '(':
    case ')':
    case ';':
    case ':':
    case ',':
    case '=':
    case '|':
        return 1;
    default:
        return 0;
    }
}

static int is_preprocessor_directive_start(const char *cursor)
{
    static const char *const directives[] = {
        "#if",
        "#ifdef",
        "#ifndef",
        "#elif",
        "#else",
        "#endif",
        "#include",
        "#define",
        "#undef",
        "#error",
        "#pragma",
        "#line",
    };
    size_t i;

    for (i = 0; i < sizeof(directives) / sizeof(directives[0]); i++) {
        size_t len = strlen(directives[i]);
        if (strncmp(cursor, directives[i], len) == 0 &&
            (cursor[len] == '\0' || isspace((unsigned char)cursor[len]) || cursor[len] == '<' ||
             cursor[len] == '"' || cursor[len] == '(')) {
            return 1;
        }
    }

    return 0;
}

static int lex_tokens(const char *input, TokenList *tokens, char *error, unsigned long error_size)
{
    const char *cursor = input;
    int line_start = 1;

    while (*cursor) {
        if (isspace((unsigned char)*cursor)) {
            int newline_count = 0;

            while (*cursor && isspace((unsigned char)*cursor)) {
                if (*cursor == '\n') {
                    newline_count++;
                    line_start = 1;
                }
                cursor++;
            }

            if (newline_count >= 2 && tokens->len > 0) {
                if (!lex_text(tokens, TOKEN_BLANKLINE, "", 0, 1)) {
                    goto oom;
                }
            }
            continue;
        }

        if (line_start && *cursor == '#' && is_preprocessor_directive_start(cursor)) {
            const char *start = cursor;
            while (*cursor && *cursor != '\n') {
                cursor++;
            }
            if (!lex_text(tokens, TOKEN_DIRECTIVE, start, (size_t)(cursor - start), 1)) {
                goto oom;
            }
            line_start = 1;
            continue;
        }

        if (cursor[0] == '/' && cursor[1] == '/') {
            const char *start = cursor;
            int at_line_start = line_start;
            cursor += 2;
            while (*cursor && *cursor != '\n') {
                cursor++;
            }
            if (!lex_text(tokens, TOKEN_COMMENT, start, (size_t)(cursor - start), at_line_start)) {
                goto oom;
            }
            line_start = 0;
            continue;
        }

        if (cursor[0] == '/' && cursor[1] == '*') {
            const char *start = cursor;
            int at_line_start = line_start;
            cursor += 2;
            while (cursor[0] && !(cursor[0] == '*' && cursor[1] == '/')) {
                cursor++;
            }
            if (!(cursor[0] == '*' && cursor[1] == '/')) {
                snprintf(error, error_size, "unterminated block comment");
                return 0;
            }
            cursor += 2;
            if (!lex_text(tokens, TOKEN_COMMENT, start, (size_t)(cursor - start), at_line_start)) {
                goto oom;
            }
            line_start = 0;
            continue;
        }

        if (*cursor == '"') {
            const char *start = cursor++;
            int at_line_start = line_start;
            while (*cursor) {
                if (*cursor == '\\' && cursor[1]) {
                    cursor += 2;
                    continue;
                }
                if (*cursor == '"') {
                    cursor++;
                    break;
                }
                cursor++;
            }
            if (start == cursor || cursor[-1] != '"') {
                snprintf(error, error_size, "unterminated string literal");
                return 0;
            }
            if (!lex_text(tokens, TOKEN_STRING, start, (size_t)(cursor - start), at_line_start)) {
                goto oom;
            }
            line_start = 0;
            continue;
        }

        if (is_symbol_char(*cursor)) {
            if (!lex_symbol(tokens, *cursor, line_start)) {
                goto oom;
            }
            cursor++;
            line_start = 0;
            continue;
        }

        {
            const char *start = cursor;
            int at_line_start = line_start;
            while (*cursor && !isspace((unsigned char)*cursor) && !is_symbol_char(*cursor)) {
                if (cursor[0] == '/' && (cursor[1] == '/' || cursor[1] == '*')) {
                    break;
                }
                cursor++;
            }
            if (!lex_text(tokens, TOKEN_WORD, start, (size_t)(cursor - start), at_line_start)) {
                goto oom;
            }
            line_start = 0;
        }
    }

    return 1;

oom:
    snprintf(error, error_size, "out of memory");
    return 0;
}

static int append_indent(Writer *writer, int extra_levels)
{
    int total = writer->indent_level + extra_levels;
    int i;

    if (total < 0) {
        total = 0;
    }

    if (!writer->at_line_start) {
        return 1;
    }

    if (writer->config->use_tab == USE_TAB_ALWAYS) {
        for (i = 0; i < total; i++) {
            if (!buffer_append_char(&writer->out, '\t')) {
                return 0;
            }
            writer->line_length += 1;
        }
    } else {
        for (i = 0; i < total * writer->config->indent_width; i++) {
            if (!buffer_append_char(&writer->out, ' ')) {
                return 0;
            }
            writer->line_length += 1;
        }
    }

    writer->at_line_start = 0;
    return 1;
}

static int writer_newline(Writer *writer)
{
    while (writer->out.len > 0) {
        char last = writer->out.data[writer->out.len - 1];
        if (last != ' ' && last != '\t') {
            break;
        }
        writer->out.len--;
        writer->out.data[writer->out.len] = '\0';
        if (writer->line_length > 0) {
            writer->line_length--;
        }
    }

    if (writer->out.len > 0 && writer->out.data[writer->out.len - 1] == '\n') {
        writer->line_length = 0;
        writer->at_line_start = 1;
        return 1;
    }

    if (!buffer_append_char(&writer->out, '\n')) {
        return 0;
    }

    writer->line_length = 0;
    writer->at_line_start = 1;
    return 1;
}

static int writer_blankline(Writer *writer)
{
    if (writer->out.len == 0) {
        return 1;
    }

    if (!writer->at_line_start) {
        if (!writer_newline(writer)) {
            return 0;
        }
    }

    if (writer->out.len >= 2 &&
        writer->out.data[writer->out.len - 1] == '\n' &&
        writer->out.data[writer->out.len - 2] == '\n') {
        writer->line_length = 0;
        writer->at_line_start = 1;
        return 1;
    }

    if (!buffer_append_char(&writer->out, '\n')) {
        return 0;
    }

    writer->line_length = 0;
    writer->at_line_start = 1;
    return 1;
}

static int writer_space(Writer *writer)
{
    if (writer->at_line_start) {
        return append_indent(writer, writer->property_continuation ? 1 : 0);
    }

    if (writer->out.len > 0) {
        char last = writer->out.data[writer->out.len - 1];
        if (last == ' ' || last == '\n' || last == '\t') {
            return 1;
        }
    }

    if (!buffer_append_char(&writer->out, ' ')) {
        return 0;
    }
    writer->line_length += 1;
    return 1;
}

static int writer_text(Writer *writer, const char *text)
{
    if (!append_indent(writer, writer->property_continuation ? 1 : 0)) {
        return 0;
    }
    if (!buffer_append_str(&writer->out, text)) {
        return 0;
    }
    writer->line_length += (int)strlen(text);
    return 1;
}

static int writer_symbol(Writer *writer, char symbol)
{
    char text[2];

    text[0] = symbol;
    text[1] = '\0';
    return writer_text(writer, text);
}

static int is_breakable_symbol(char symbol)
{
    return symbol == ',' || symbol == '<' || symbol == '[' || symbol == '=';
}

static int is_name_comma(const TokenList *tokens, size_t index)
{
    const Token *prev;
    const Token *next;
    const Token *after_next;

    if (index == 0 || index + 2 >= tokens->len) {
        return 0;
    }

    prev = &tokens->items[index - 1];
    next = &tokens->items[index + 1];
    after_next = &tokens->items[index + 2];

    if (prev->type != TOKEN_WORD || next->type != TOKEN_WORD) {
        return 0;
    }

    if (after_next->type != TOKEN_SYMBOL) {
        return 0;
    }

    return after_next->symbol == '=' || after_next->symbol == '{' ||
           after_next->symbol == ';' || after_next->symbol == ':';
}

static int is_include_directive(const Token *token)
{
    return token->type == TOKEN_WORD && strcmp(token->text, "/include/") == 0;
}

static int is_inline_comment(const Token *token)
{
    return token && token->type == TOKEN_COMMENT && !token->at_line_start;
}

static int is_identifier_like_word(const Token *token)
{
    unsigned char ch;

    if (!token || token->type != TOKEN_WORD || !token->text || token->text[0] == '\0') {
        return 0;
    }

    ch = (unsigned char)token->text[0];
    return isalpha(ch) || ch == '_' || ch == '#';
}

static int maybe_wrap(Writer *writer, const Token *previous, const Token *token, int in_collection)
{
    size_t next_len;

    if (writer->config->column_limit <= 0 || writer->at_line_start) {
        return 1;
    }

    if (!in_collection && !(previous && previous->type == TOKEN_SYMBOL && is_breakable_symbol(previous->symbol))) {
        return 1;
    }

    next_len = token->type == TOKEN_SYMBOL ? 1 : strlen(token->text);
    if (writer->line_length + 1 + (int)next_len < writer->config->column_limit) {
        return 1;
    }

    return writer_newline(writer);
}

static size_t estimate_collection_item_length(const TokenList *tokens, size_t index)
{
    size_t i;
    size_t len = 1;
    int depth = 0;
    char open = tokens->items[index].symbol;
    char close = open == '<' ? '>' : ']';

    for (i = index + 1; i < tokens->len; i++) {
        const Token *token = &tokens->items[i];

        if (token->type == TOKEN_SYMBOL) {
            if (token->symbol == open) {
                depth++;
                len += 2;
                continue;
            }
            if (token->symbol == close) {
                len += 1;
                if (depth == 0) {
                    break;
                }
                depth--;
                continue;
            }
            if (token->symbol == ',' && depth == 0) {
                break;
            }
            len += 2;
            continue;
        }

        len += strlen(token->text) + 1;
    }

    return len;
}

static int maybe_wrap_collection_start(Writer *writer, const TokenList *tokens, size_t index)
{
    const Token *prev;
    size_t item_len;

    if (index == 0 || writer->config->column_limit <= 0 || writer->at_line_start) {
        return 1;
    }

    prev = &tokens->items[index - 1];
    if (!(prev->type == TOKEN_SYMBOL && (prev->symbol == ',' || prev->symbol == '='))) {
        return 1;
    }

    item_len = estimate_collection_item_length(tokens, index);
    if (writer->line_length + 1 + (int)item_len < writer->config->column_limit) {
        return 1;
    }

    return writer_newline(writer);
}

static int format_tokens(const TokenList *tokens, const FormatConfig *config, Buffer *output)
{
    Writer writer;
    size_t i;
    int angle_depth = 0;
    int bracket_depth = 0;
    int paren_depth = 0;

    buffer_init(&writer.out);
    writer.config = config;
    writer.indent_level = 0;
    writer.line_length = 0;
    writer.at_line_start = 1;
    writer.property_continuation = 0;

    for (i = 0; i < tokens->len; i++) {
        const Token *token = &tokens->items[i];
        const Token *prev = i > 0 ? &tokens->items[i - 1] : NULL;
        const Token *next = i + 1 < tokens->len ? &tokens->items[i + 1] : NULL;
        int in_collection = angle_depth > 0 || bracket_depth > 0 || paren_depth > 0;

        if (token->type == TOKEN_BLANKLINE) {
            if (!writer_blankline(&writer)) {
                goto oom;
            }
            continue;
        }

        if (token->type == TOKEN_COMMENT) {
            if (token->at_line_start) {
                if (!writer.at_line_start) {
                    if (!writer_newline(&writer)) {
                        goto oom;
                    }
                }
            } else if (!writer.at_line_start) {
                if (!writer_space(&writer)) {
                    goto oom;
                }
            }
            if (!writer_text(&writer, token->text)) {
                goto oom;
            }
            if (!writer_newline(&writer)) {
                goto oom;
            }
            continue;
        }

        if (token->type == TOKEN_DIRECTIVE) {
            if (!writer.at_line_start && !writer_space(&writer)) {
                goto oom;
            }
            if (!writer_text(&writer, token->text)) {
                goto oom;
            }
            if (!writer_newline(&writer)) {
                goto oom;
            }
            continue;
        }

        if (token->type == TOKEN_SYMBOL) {
            switch (token->symbol) {
            case '}':
            case ']':
            case '>':
            case ')':
                if (token->symbol == '}') {
                    writer.property_continuation = 0;
                    writer.indent_level--;
                }
                if (token->symbol == '>') {
                    angle_depth--;
                } else if (token->symbol == ']') {
                    bracket_depth--;
                } else if (token->symbol == ')') {
                    paren_depth--;
                }

                if (!writer.at_line_start &&
                    ((token->symbol == '}' && prev && prev->type == TOKEN_SYMBOL && prev->symbol == ';') ||
                     (token->symbol == '}' && !(prev && prev->type == TOKEN_SYMBOL &&
                                                (prev->symbol == '<' || prev->symbol == '[' || prev->symbol == '('))))) {
                    if (!writer_newline(&writer)) {
                        goto oom;
                    }
                }
                if (!writer_symbol(&writer, token->symbol)) {
                    goto oom;
                }
                break;
            case '{':
                if (!writer_space(&writer)) {
                    goto oom;
                }
                if (!writer_symbol(&writer, '{')) {
                    goto oom;
                }
                writer.indent_level++;
                writer.property_continuation = 0;
                if (!writer_newline(&writer)) {
                    goto oom;
                }
                break;
            case ';':
                if (!writer_symbol(&writer, ';')) {
                    goto oom;
                }
                writer.property_continuation = 0;
                if (!is_inline_comment(next) && !writer_newline(&writer)) {
                    goto oom;
                }
                break;
            case ':':
                if (!writer_symbol(&writer, ':')) {
                    goto oom;
                }
                if (next && !(next->type == TOKEN_SYMBOL && next->symbol == ';')) {
                    if (!writer_space(&writer)) {
                        goto oom;
                    }
                }
                break;
            case ',':
                if (!writer_symbol(&writer, ',')) {
                    goto oom;
                }
                if (!is_name_comma(tokens, i) &&
                    next && !(next->type == TOKEN_SYMBOL && (next->symbol == '>' || next->symbol == ']'))) {
                    if (!writer_space(&writer)) {
                        goto oom;
                    }
                }
                break;
            case '=':
                if (!writer_space(&writer) || !writer_symbol(&writer, '=') || !writer_space(&writer)) {
                    goto oom;
                }
                writer.property_continuation = 1;
                break;
            case '|':
                if (!writer_space(&writer) || !writer_symbol(&writer, '|') || !writer_space(&writer)) {
                    goto oom;
                }
                break;
            case '<':
            case '[':
            case '(':
                if ((token->symbol == '<' || token->symbol == '[') &&
                    !maybe_wrap_collection_start(&writer, tokens, i)) {
                    goto oom;
                }
                if (prev && (prev->type == TOKEN_WORD || prev->type == TOKEN_STRING ||
                             (prev->type == TOKEN_SYMBOL && (prev->symbol == '&' || prev->symbol == '/')))) {
                    if (!(token->symbol == '(' && is_identifier_like_word(prev)) && !writer_space(&writer)) {
                        goto oom;
                    }
                }
                if (!writer_symbol(&writer, token->symbol)) {
                    goto oom;
                }
                if (token->symbol == '<') {
                    angle_depth++;
                } else if (token->symbol == '[') {
                    bracket_depth++;
                } else {
                    paren_depth++;
                }
                break;
            default:
                if (!writer_symbol(&writer, token->symbol)) {
                    goto oom;
                }
                break;
            }
            continue;
        }

        if (is_include_directive(token)) {
            if (!writer.at_line_start) {
                if (!writer_newline(&writer)) {
                    goto oom;
                }
            }
            if (!writer_text(&writer, token->text)) {
                goto oom;
            }
            continue;
        }

        if (!maybe_wrap(&writer, prev, token, in_collection)) {
            goto oom;
        }

        if (prev) {
            if (prev->type == TOKEN_SYMBOL) {
                switch (prev->symbol) {
                case '{':
                    break;
                case '(':
                    break;
                case '[':
                    break;
                case '<':
                    break;
                case ':':
                case '=':
                case '|':
                    if (!writer_space(&writer)) {
                        goto oom;
                    }
                    break;
                case ',':
                    if (!is_name_comma(tokens, i - 1)) {
                        if (!writer_space(&writer)) {
                            goto oom;
                        }
                    }
                    break;
                default:
                    if (prev->symbol != '\0' && !writer.at_line_start) {
                        if (!writer_space(&writer)) {
                            goto oom;
                        }
                    }
                    break;
                }
            } else if (!writer.at_line_start) {
                if (!writer_space(&writer)) {
                    goto oom;
                }
            }
        }

        if (!writer_text(&writer, token->text)) {
            goto oom;
        }

        if (prev && is_include_directive(prev)) {
            if (!writer_newline(&writer)) {
                goto oom;
            }
        }
    }

    if (!writer.at_line_start) {
        if (!writer_newline(&writer)) {
            goto oom;
        }
    }

    *output = writer.out;
    return 1;

oom:
    buffer_free(&writer.out);
    return 0;
}

char *format_dts_text(const char *input, const FormatConfig *config, char *error, unsigned long error_size)
{
    Buffer output;
    TokenList tokens;
    char *result;

    tokens.items = NULL;
    tokens.len = 0;
    tokens.cap = 0;

    if (!lex_tokens(input, &tokens, error, error_size)) {
        token_list_free(&tokens);
        return NULL;
    }

    if (!format_tokens(&tokens, config, &output)) {
        snprintf(error, error_size, "out of memory");
        token_list_free(&tokens);
        return NULL;
    }

    result = output.data;
    token_list_free(&tokens);
    return result;
}
