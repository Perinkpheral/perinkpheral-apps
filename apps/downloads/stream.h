/* SPDX-License-Identifier: MIT */
#pragma once

/* One bounded tokenizer validates the whole answer and emits scalars and container edges.
 * Only the first four levels need keys; deeper, unrequested data is still validated. */
enum { J_VALUE, J_VALUE_END, J_KEY, J_KEY_END, J_COLON, J_COMMA, J_END };
typedef struct {
    uint8_t  grammar[32], depth, mode, number, escape, unicode, utf8;
    uint32_t code, minimum, high;
    int32_t  length;
    char     keys[4][41], text[64], kind;
    bool     broken, root, cut, key;
} stream_t;
static stream_t reader;
static stream_t *volatile reader_pointer = &reader;
static void stream_value(int32_t depth, char kind, const char *text);

static int32_t hex_digit(char c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    c |= 32;
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}
/* Keep the cut between characters and leave no separator before the dots. */
__attribute__((noinline)) static int32_t ellipsis(char *out, int32_t end)
{
    while (end > 0 && (((uint8_t)out[end] & 0xc0) == 0x80 || out[end - 1] == '.' || out[end - 1] == ' ' ||
                       out[end - 1] == '-')) {
        end--;
    }
    memcpy(out + end, "...", 4);
    return end;
}
__attribute__((noinline)) static bool string_value(char *out, int32_t capacity, const char *text, bool cut)
{
    text_copy(out, capacity, text);
    cut |= app_text_length(text) >= capacity;
    if (cut) {
        int32_t n = app_text_length(out);
        if (n > capacity - 4) {
            n = capacity - 4;
        }
        ellipsis(out, n);
    }
    return cut;
}
static void stream_character(uint32_t code)
{
    stream_t *r = reader_pointer;
    if (!code) {
        r->broken = true;
        return;
    }
    int32_t n = code < 0x80 ? 1 : code < 0x800 ? 2 : code < 0x10000 ? 3 : 4;
    if (r->cut || r->length + n >= (int32_t)sizeof r->text) {
        r->cut = true;
        return;
    }
    int32_t end = r->length + n;
    r->text[end] = '\0';
    for (int32_t i = end - 1; i > r->length; i--) {
        r->text[i] = (char)(0x80 | (code & 63));
        code >>= 6;
    }
    static const uint8_t prefixes[] = { 0, 0, 0xc0, 0xe0, 0xf0 };
    r->text[r->length] = (char)(code | prefixes[n]);
    r->length = end;
}
static void stream_end(void)
{
    stream_t *r = reader_pointer;
    if (r->kind == 'n') {
        r->broken |= r->cut || !(r->number == 2 || r->number == 3 || r->number == 5 || r->number == 8);
    } else if (r->kind != 's') {
        r->broken |= !same_text(r->text, r->kind == 't' ? "true" : r->kind == 'f' ? "false" : "null");
    }
    if (r->key) {
        if (r->depth <= 4) {
            char *key = r->keys[r->depth - 1];
            text_copy(key, 41, r->cut || r->length > 40 ? "\1" : r->text);
        }
        r->grammar[r->depth - 1] = J_COLON;
    } else if (!r->broken) {
        stream_value(r->depth, r->kind, r->text);
    }
    r->mode = 0;
}
static void stream_number(char c)
{
    stream_t *r = reader_pointer;
    /* Columns: zero, nonzero digit, minus, plus, point, exponent. */
    static const int8_t next[9][6] = { { 2, 3, 1, -1, -1, -1 },  { 2, 3, -1, -1, -1, -1 },
                                       { -1, -1, -1, -1, 4, 6 }, { 3, 3, -1, -1, 4, 6 },
                                       { 5, 5, -1, -1, -1, -1 }, { 5, 5, -1, -1, -1, 6 },
                                       { 8, 8, 7, 7, -1, -1 },   { 8, 8, -1, -1, -1, -1 },
                                       { 8, 8, -1, -1, -1, -1 } };
    int32_t             column = c == '0'               ? 0
                                 : c >= '1' && c <= '9' ? 1
                                 : c == '-'             ? 2
                                 : c == '+'             ? 3
                                 : c == '.'             ? 4
                                 : c == 'e' || c == 'E' ? 5
                                                        : -1;
    int32_t             state = column < 0 ? -1 : next[r->number][column];
    if (state < 0) {
        r->broken = true;
    } else {
        r->number = (uint8_t)state;
    }
}
static void stream_string(uint8_t c)
{
    stream_t *r = reader_pointer;
    if (r->utf8) {
        if ((c & 0xc0) != 0x80) {
            r->broken = true;
            return;
        }
        r->code = r->code << 6 | (c & 63);
        if (!--r->utf8) {
            uint32_t code = r->code;
            r->broken |= code < r->minimum || code > 0x10ffff || (code >= 0xd800 && code <= 0xdfff);
            stream_character(code);
        }
    } else if (r->unicode) {
        int32_t digit = hex_digit((char)c);
        if (digit < 0) {
            r->broken = true;
            return;
        }
        r->code = r->code << 4 | (uint32_t)digit;
        if (!--r->unicode) {
            uint32_t code = r->code;
            if (r->high) {
                r->broken |= code < 0xdc00 || code > 0xdfff;
                code = 0x10000 + ((r->high - 0xd800) << 10) + (code - 0xdc00);
                r->high = 0;
            } else if (code >= 0xd800 && code <= 0xdbff) {
                r->high = code;
                return;
            } else {
                r->broken |= code >= 0xdc00 && code <= 0xdfff;
            }
            stream_character(code < 32 ? (r->key ? 1 : ' ') : code);
        }
    } else if (r->escape) {
        r->escape = 0;
        if (c == 'u') {
            r->code = 0;
            r->unicode = 4;
        } else {
            r->broken |= r->high != 0;
            bool plain = c == '"' || c == '\\' || c == '/';
            r->broken |= !plain && c != 'b' && c != 'f' && c != 'n' && c != 'r' && c != 't';
            stream_character(plain ? c : r->key ? 1 : ' ');
        }
    } else if (c == '\\') {
        r->escape = 1;
    } else if (r->high) {
        r->broken = true;
    } else if (c == '"') {
        stream_end();
    } else if (c < 32) {
        r->broken = true;
    } else if (c < 0x80) {
        stream_character(c);
    } else if (c >= 0xc2 && c <= 0xf4) {
        r->utf8 = c < 0xe0 ? 1 : c < 0xf0 ? 2 : 3;
        r->code = c & (r->utf8 == 1 ? 31 : r->utf8 == 2 ? 15 : 7);
        r->minimum = r->utf8 == 1 ? 0x80 : r->utf8 == 2 ? 0x800 : 0x10000;
    } else {
        r->broken = true;
    }
}
static void stream_byte(uint8_t c)
{
    stream_t *r = reader_pointer;
    if (r->broken) {
        return;
    }
    if (r->mode == 1) {
        stream_string(c);
        return;
    }
    bool space = c == ' ' || c == '\t' || c == '\r' || c == '\n';
    if (r->mode == 2) {
        if (!space && c != ',' && c != '}' && c != ']') {
            if (r->kind == 'n') {
                stream_number((char)c);
            }
            stream_character(c);
            return;
        }
        stream_end();
    }
    if (space || r->broken) {
        return;
    }
    int32_t d = r->depth;
    uint8_t grammar = d ? r->grammar[d - 1] : r->root ? J_END : J_VALUE;
    bool    array = false; /* container kinds are stored in the high bit */
    if (d) {
        array = (grammar & 128) != 0;
        grammar &= 127;
    }
    if (c == '}' || c == ']') {
        if (!d || array != (c == ']') ||
            (grammar != J_COMMA && grammar != J_KEY_END && grammar != J_VALUE_END)) {
            r->broken = true;
        } else {
            r->depth--;
            stream_value(r->depth, (char)c, NULL);
        }
        return;
    }
    if (grammar == J_COMMA && c == ',') {
        r->grammar[d - 1] = (uint8_t)(array ? J_VALUE | 128 : J_KEY);
        return;
    }
    if (grammar == J_COLON && c == ':') {
        r->grammar[d - 1] = J_VALUE;
        return;
    }
    r->key = grammar == J_KEY || grammar == J_KEY_END;
    if (r->key && c != '"') {
        r->broken = true;
        return;
    }
    if (!r->key) {
        if (grammar != J_VALUE && grammar != J_VALUE_END) {
            r->broken = true;
            return;
        }
        if (d) {
            r->grammar[d - 1] = (uint8_t)(J_COMMA | (array ? 128 : 0));
        } else {
            r->root = true;
        }
        if (c == '{' || c == '[') {
            stream_value(d, (char)c, NULL);
            if (d == (int32_t)sizeof r->grammar) {
                r->broken = true;
            } else {
                r->grammar[d] = (uint8_t)(c == '[' ? J_VALUE_END | 128 : J_KEY_END);
                r->depth++;
            }
            return;
        }
    }
    r->length = r->text[0] = 0;
    r->cut = false;
    r->kind = c == '"' ? 's' : c == 't' || c == 'f' ? (char)c : c == 'n' ? '0' : 'n';
    r->mode = c == '"' ? 1 : 2;
    r->number = 0;
    if (r->mode == 2) {
        if (r->kind == 'n') {
            stream_number((char)c);
        }
        stream_character(c);
    }
}
static bool stream_finish(void)
{
    stream_t *r = reader_pointer;
    if (r->mode == 2) {
        stream_end();
    }
    return !r->broken && r->root && !r->depth && !r->mode;
}
