// Log line assembly (IPICO-161): pure function, no hardware, tested on the host with real buffers (tests/test_logline.c).
#ifndef LOGLINE_H
#define LOGLINE_H

#include <stddef.h>

// The line is in line[0 .. cap): the time stamp is before text_start, the text starts at text_start and is text_len
// bytes long (vsnprintf reports the length it would have written; the text in the buffer is at most cap - text_start - 2
// bytes, NUL-terminated). The text is cut to leave room for CR LF, and CR LF is added after it.
// Returns the length of the finished line (text + CR LF), which is at most cap - 1. cap must be at least 3.
size_t logline_finish(char *line, size_t cap, size_t text_start, size_t text_len);

#endif
