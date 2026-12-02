#include "https_download.h"
#include "gateway_runtime.h"
#include "gateway_health.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include <string.h>

int https_download_open(HttpsDownload *stream, const char *url, uint32_t started, int64_t *length)
{
    stream->handle = NULL; stream->started = started;
    if (strncmp(url, "https://", 8)) return 0;
    esp_http_client_config_t config = {
        .url = url, .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = 5000, .disable_auto_redirect = true,
    };
    stream->handle = esp_http_client_init(&config);
    if (!stream->handle || esp_http_client_open(stream->handle, 0) != ESP_OK) return 0;
    *length = esp_http_client_fetch_headers(stream->handle);
    gateway_health_beat(GATEWAY_HEALTH_DOWNLOAD);
    return esp_http_client_get_status_code(stream->handle) == 200 &&
           !esp_http_client_is_chunked_response(stream->handle);
}

int https_download_read(HttpsDownload *stream, void *data, uint32_t size)
{
    uint8_t *p = data;
    while (size) {
        if ((uint32_t)(gateway_millis() - stream->started) > 120000U) return 0;
        int n = esp_http_client_read(stream->handle, (char *)p, (int)size);
        if (n <= 0) return 0;
        gateway_health_beat(GATEWAY_HEALTH_DOWNLOAD);
        p += n; size -= (uint32_t)n;
    }
    return 1;
}

void https_download_close(HttpsDownload *stream)
{
    if (stream->handle) {
        esp_http_client_close(stream->handle);
        esp_http_client_cleanup(stream->handle);
        stream->handle = NULL;
    }
}
