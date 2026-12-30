#include "event_log.hpp"

#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "esp_partition.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

// 128 byte records. The partition is used as a ring: the sector ahead of the newest record is kept erased.
static constexpr unsigned RECORD = 128, SECTOR = 4096;
static const esp_partition_t *part;
static SemaphoreHandle_t lock;
static unsigned next_at;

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
            next_at = at;
            return;
        }
        before = !empty;
    }
    next_at = 0;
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
    esp_partition_write(part, next_at, line, RECORD);
    next_at = (next_at + RECORD) % part->size;
    if (next_at % SECTOR == 0)
        esp_partition_erase_range(part, next_at, SECTOR);
    xSemaphoreGive(lock);
}
