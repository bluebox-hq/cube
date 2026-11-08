#include "net/logbuf.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#define RING_SIZE (16 * 1024)

static char *s_ring;
static uint32_t s_head; // total bytes ever written; s_head % RING_SIZE is the write position
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static vprintf_like_t s_console;
static SemaphoreHandle_t s_line_lock; // guards s_line, so logging tasks need no extra stack
static char s_line[256];

// Masks secrets that could appear in URLs or headers a component logs.
static void redact(char *line)
{
    static const char *const keys[] = {"sig=", "code=", "SharedAccessSignature "};
    for (size_t k = 0; k < sizeof(keys) / sizeof(keys[0]); k++) {
        for (char *p = strstr(line, keys[k]); p; p = strstr(p, keys[k])) {
            p += strlen(keys[k]);
            while (*p && *p != '&' && *p != ' ' && *p != '"' && *p != '\n' && *p != '\r') {
                *p++ = '*';
            }
        }
    }
}

static void append(const char *text, size_t n)
{
    taskENTER_CRITICAL(&s_lock);
    for (size_t i = 0; i < n; i++) {
        s_ring[(s_head + i) % RING_SIZE] = text[i];
    }
    s_head += n;
    taskEXIT_CRITICAL(&s_lock);
}

static int hook(const char *fmt, va_list args)
{
    va_list copy;
    va_copy(copy, args);
    int ret = s_console ? s_console(fmt, args) : 0;
    // Never wait: a line logged while another task holds the buffer is only lost from the panel.
    if (s_ring && xSemaphoreTake(s_line_lock, 0) == pdTRUE) {
        int n = vsnprintf(s_line, sizeof(s_line), fmt, copy);
        if (n > 0) {
            if (n >= (int)sizeof(s_line)) {
                n = sizeof(s_line) - 1;
                s_line[n - 1] = '\n';
            }
            redact(s_line);
            append(s_line, (size_t)n);
        }
        xSemaphoreGive(s_line_lock);
    }
    va_end(copy);
    return ret;
}

void logbuf_init(void)
{
    if (s_ring) {
        return;
    }
    s_ring = heap_caps_malloc(RING_SIZE, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_ring) {
        s_ring = malloc(RING_SIZE);
    }
    s_line_lock = xSemaphoreCreateMutex();
    if (s_ring && s_line_lock) {
        s_console = esp_log_set_vprintf(hook);
    }
}

uint32_t logbuf_read(uint32_t since, char *out, size_t cap)
{
    if (!s_ring || cap == 0) {
        if (cap) {
            out[0] = '\0';
        }
        return since;
    }
    taskENTER_CRITICAL(&s_lock);
    uint32_t head = s_head;
    uint32_t oldest = head > RING_SIZE ? head - RING_SIZE : 0;
    if (since < oldest || since > head) {
        since = oldest;
    }
    size_t n = head - since;
    if (n > cap - 1) {
        since = head - (uint32_t)(cap - 1); // the newest text that fits
        n = cap - 1;
    }
    for (size_t i = 0; i < n; i++) {
        out[i] = s_ring[(since + i) % RING_SIZE];
    }
    taskEXIT_CRITICAL(&s_lock);
    out[n] = '\0';
    return since + (uint32_t)n;
}
