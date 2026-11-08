// Keeps the most recent log output in RAM for the web panel.
#pragma once

#include <stddef.h>
#include <stdint.h>

// Hooks esp_log: every line still goes to the serial console and is also copied
// into a 16 KB ring. Values after "sig=", "code=" and "SharedAccessSignature"
// are masked before they are stored. Call once, as early as possible.
void logbuf_init(void);

// Copies log text written after position `since` (0 = everything still kept)
// into out (NUL terminated) and returns the position to ask from next time.
// If the ring already dropped part of what was asked for, the copy starts at
// the oldest text still kept. More than fits in `cap` comes in later reads.
uint32_t logbuf_read(uint32_t since, char *out, size_t cap);
