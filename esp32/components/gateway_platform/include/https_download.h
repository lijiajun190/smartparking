#ifndef HTTPS_DOWNLOAD_H
#define HTTPS_DOWNLOAD_H
#include <stdint.h>

typedef struct {
    void *handle;
    uint32_t started;
} HttpsDownload;

int https_download_open(HttpsDownload *stream, const char *url, uint32_t started, int64_t *length);
int https_download_read(HttpsDownload *stream, void *data, uint32_t size);
void https_download_close(HttpsDownload *stream);
#endif
