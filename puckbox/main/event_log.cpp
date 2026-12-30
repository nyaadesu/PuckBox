#include "event_log.hpp"

#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "esp_partition.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#include "log_ring.hpp"

// LOG_LINE byte records. The partition is used as a ring: the sector ahead of the newest record is kept erased.
static constexpr unsigned RECORD = LOG_LINE, SECTOR = 4096;
static const esp_partition_t *part;
static SemaphoreHandle_t lock;
static puckbox::LogRing ring;

static bool free_at(unsigned at)
{
    uint8_t first = 0;
    return esp_partition_read(part, at, &first, 1) == ESP_OK && first == 0xFF;
}

void log_init()
{
    lock = xSemaphoreCreateMutex();
    part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, static_cast<esp_partition_subtype_t>(0x40), "log");
    if (!part)
        return;
    // Continue at the first free record that follows a used one.
    bool before = !free_at(part->size - RECORD);
    for (unsigned at = 0; at < part->size; at += RECORD) {
        const bool empty = free_at(at);
        if (empty && before) {
            ring.start(part->size / RECORD, at / RECORD);
            return;
        }
        before = !empty;
    }
    ring.start(part->size / RECORD, 0);
    if (!free_at(0))
        esp_partition_erase_range(part, 0, SECTOR);
}

void log_event(const char *fmt, ...)
{
    char line[RECORD] = {};
    int n = snprintf(line, sizeof line, "%9lld ", static_cast<long long>(esp_timer_get_time() / 1000));
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line + n, sizeof line - n, fmt, ap);
    va_end(ap);
    printf("%s\n", line);
    if (!part)
        return;
    xSemaphoreTake(lock, portMAX_DELAY);
    esp_partition_write(part, ring.slot(ring.head) * RECORD, line, RECORD);
    ring.head++;
    const unsigned next_at = ring.slot(ring.head) * RECORD;
    if (next_at % SECTOR == 0)
        esp_partition_erase_range(part, next_at, SECTOR);
    xSemaphoreGive(lock);
}

uint32_t log_oldest() { return part ? ring.oldest() : 0; }

bool log_read(uint32_t &line, char (&out)[LOG_LINE])
{
    if (!part)
        return false;
    bool found = false;
    xSemaphoreTake(lock, portMAX_DELAY);
    while (!found && ring.readable(line)) {
        const unsigned at = ring.slot(line++) * RECORD;
        found = esp_partition_read(part, at, out, RECORD) == ESP_OK && static_cast<uint8_t>(out[0]) != 0xFF;
    }
    xSemaphoreGive(lock);
    out[RECORD - 1] = 0;
    return found;
}
