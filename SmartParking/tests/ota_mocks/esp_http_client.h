#ifndef OTA_TEST_HTTP_H
#define OTA_TEST_HTTP_H
#include <stdint.h>
#define ESP_OK 0
typedef void *esp_http_client_handle_t;
typedef struct { const char *url; void *crt_bundle_attach; int timeout_ms, disable_auto_redirect; } esp_http_client_config_t;
esp_http_client_handle_t esp_http_client_init(const esp_http_client_config_t *);
int esp_http_client_open(esp_http_client_handle_t, int);
int64_t esp_http_client_fetch_headers(esp_http_client_handle_t);
int esp_http_client_get_status_code(esp_http_client_handle_t);
int esp_http_client_is_chunked_response(esp_http_client_handle_t);
int esp_http_client_read(esp_http_client_handle_t, char *, int);
int esp_http_client_close(esp_http_client_handle_t);
int esp_http_client_cleanup(esp_http_client_handle_t);
#endif
