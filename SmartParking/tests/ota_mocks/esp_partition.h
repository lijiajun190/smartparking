#include <stdint.h>
#include <stddef.h>
#define ESP_OK 0
#define ESP_PARTITION_TYPE_DATA 1
typedef struct { unsigned id; uint32_t size; } esp_partition_t;
const esp_partition_t *esp_partition_find_first(unsigned, unsigned, const char *);
int esp_partition_read(const esp_partition_t *, uint32_t, void *, uint32_t);
int esp_partition_write(const esp_partition_t *, uint32_t, const void *, uint32_t);
int esp_partition_erase_range(const esp_partition_t *, uint32_t, uint32_t);
