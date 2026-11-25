#include "net/logship.h"

#include <stdlib.h>
#include <string.h>

#include "cJSON.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "net/logbuf.h"

#define READ_CHUNK 4096

static uint32_t s_pos; // logbuf position of the first byte not looked at yet
static char *s_chunk;

// "W (1234) tag: text" or "E (...)", after an optional colour escape ("\033[0;33m").
// Returns the start of the line without the escape, or NULL for any other level.
static const char *warning_or_error(const char *line)
{
    if (line[0] == '\033') {
        const char *m = strchr(line, 'm');
        if (!m) {
            return NULL;
        }
        line = m + 1;
    }
    return (line[0] == 'W' || line[0] == 'E') && line[1] == ' ' && line[2] == '(' ? line : NULL;
}

// Drops a trailing colour reset ("\033[0m") and the line end.
static size_t trimmed_length(const char *line, size_t n)
{
    while (n > 0 && (line[n - 1] == '\n' || line[n - 1] == '\r')) {
        n--;
    }
    if (n >= 4 && memcmp(line + n - 4, "\033[0m", 4) == 0) {
        n -= 4;
    }
    return n;
}

cJSON *logship_collect(void)
{
    if (!s_chunk) {
        s_chunk = heap_caps_malloc(READ_CHUNK + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!s_chunk) {
            return NULL;
        }
    }
    cJSON *lines = cJSON_CreateArray();
    if (!lines) {
        return NULL;
    }
    size_t bytes = 0;
    int kept = 0, dropped = 0;
    for (;;) {
        uint32_t from = s_pos;
        uint32_t next = logbuf_read(from, s_chunk, READ_CHUNK + 1);
        size_t n = strlen(s_chunk);
        if (n == 0) {
            break;
        }
        // Only whole lines: an unfinished last line waits for the next call.
        char *end = s_chunk + n;
        while (end > s_chunk && end[-1] != '\n') {
            end--;
        }
        if (end == s_chunk) {
            if (n < READ_CHUNK) {
                break; // a line still being written
            }
            end = s_chunk + n; // a line longer than the chunk: take it as it is
        }
        s_pos = next - (uint32_t)(s_chunk + n - end);
        for (char *line = s_chunk; line < end;) {
            char *nl = memchr(line, '\n', (size_t)(end - line));
            char *stop = nl ? nl + 1 : end;
            const char *start = warning_or_error(line);
            if (start) {
                size_t len = trimmed_length(start, (size_t)(stop - start));
                if (bytes + len <= LOGSHIP_MAX_BYTES) {
                    char saved = start[len];
                    ((char *)start)[len] = '\0';
                    cJSON_AddItemToArray(lines, cJSON_CreateString(start));
                    ((char *)start)[len] = saved;
                    bytes += len;
                    kept++;
                } else {
                    dropped++;
                }
            }
            line = stop;
        }
        if (n < READ_CHUNK) {
            break;
        }
    }
    if (kept == 0 && dropped == 0) {
        cJSON_Delete(lines);
        return NULL;
    }
    cJSON *ev = cJSON_CreateObject();
    cJSON_AddStringToObject(ev, "type", "log");
    // Line times are milliseconds since boot; the cloud places them with this and `at`.
    cJSON_AddNumberToObject(ev, "uptimeMs", (double)(esp_timer_get_time() / 1000));
    cJSON_AddItemToObject(ev, "lines", lines);
    if (dropped) {
        cJSON_AddNumberToObject(ev, "dropped", dropped);
    }
    return ev;
}
