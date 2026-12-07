#include "logline.h"

size_t logline_finish(char *line, size_t cap, size_t text_start, size_t text_len) {
    if (cap < 3) return 0;
    size_t room = cap - 3;  // CR, LF and the last byte of the buffer
    size_t n = text_start + text_len;
    if (n > room) n = room;
    line[n] = '\r';
    line[n + 1] = '\n';
    return n + 2;
}
