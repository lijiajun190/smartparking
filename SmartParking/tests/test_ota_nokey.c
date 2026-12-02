#include <stdio.h>
#include "ota_image.h"
int main(int argc, char **argv)
{
    uint8_t header[OTA_HEADER_BYTES]; OtaImage image; FILE *file;
    if (argc != 2 || !(file = fopen(argv[1], "rb"))) return 1;
    if (fread(header, 1, sizeof(header), file) != sizeof(header)) return 1;
    fclose(file);
    if (ota_key_configured() || ota_image_header(&image, header, sizeof(header)) != OTA_ERR_NO_KEY) return 1;
    printf("PASS unconfigured all-zero trust key rejects a correctly signed package\n"); return 0;
}
