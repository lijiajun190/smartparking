#include "gateway_settings.h"
#include <ctype.h>
#include <stddef.h>
#include <string.h>

static int prefix(const char *text, const char *start) { return strncmp(text, start, strlen(start)) == 0; }
static int uri_valid(const char *uri, const char *scheme, bool release)
{
    const char *host, *end, *port = NULL, *p;
    unsigned number = 0;
    size_t length;
    if (!prefix(uri, scheme) || strlen(uri) > 512U) return 0;
    host = uri + strlen(scheme);
    end = host + strcspn(host, "/?#");
    if (end == host) return 0;
    for (p = uri; *p; p++) if ((unsigned char)*p <= 32U || (unsigned char)*p >= 127U || *p == '\\') return 0;
    for (p = host; p < end; p++) if (*p == '@') return 0;
    if (*host == '[') {
        const char *close = memchr(host, ']', (size_t)(end - host));
        if (!close || close == host + 1) return 0;
        if (close + 1 < end) { if (close[1] != ':') return 0; port = close + 2; }
        length = (size_t)(close - host + 1);
    } else {
        const char *colon = memchr(host, ':', (size_t)(end - host));
        length = (size_t)((colon ? colon : end) - host);
        if (!length) return 0;
        if (colon) port = colon + 1;
        for (p = host; p < host + length; p++)
            if (!isalnum((unsigned char)*p) && *p != '.' && *p != '-') return 0;
    }
    if (port) {
        if (port == end) return 0;
        for (p = port; p < end; p++) {
            if (*p < '0' || *p > '9') return 0;
            number = number * 10U + (unsigned)(*p - '0');
            if (number > 65535U) return 0;
        }
        if (!number) return 0;
    }
    if (release) {
        char name[256]; size_t i;
        static const char *const reserved[] = { ".invalid", ".example", ".test", "example.com", "example.org", "example.net" };
        while (length && host[length - 1] == '.') length--;
        if (!length || length >= sizeof(name)) return 0;
        for (i = 0; i < length; i++) name[i] = (char)tolower((unsigned char)host[i]);
        name[length] = '\0';
        for (i = 0; i < sizeof(reserved) / sizeof(reserved[0]); i++) {
            size_t n = strlen(reserved[i]);
            if (length >= n && strcmp(name + length - n, reserved[i]) == 0 &&
                (reserved[i][0] == '.' || length == n || name[length - n - 1] == '.')) return 0;
        }
    }
    return 1;
}

const char *gateway_settings_check(const GatewaySettings *s)
{
    size_t i, n;
    if (!s || !s->device_id || !s->ssid || !s->wifi_password || !s->mqtt_uri ||
        !s->mqtt_username || !s->mqtt_password || !s->ota_url) return "Missing configuration field";
    n = strlen(s->device_id);
    if (!n || n > 48U) return "Device ID must contain 1..48 letters/digits/_/-";
    for (i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s->device_id[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '_' || c == '-')) return "Invalid device ID";
    }
    if (strlen(s->ssid) > 32U) return "Hotspot SSID exceeds 32 bytes";
    n = strlen(s->wifi_password);
    if (n && (n < 8U || n > 64U)) return "Hotspot password must be empty, 8..63 bytes, or 64 hex digits";
    if (n == 64U) for (i = 0; i < n; i++) if (!isxdigit((unsigned char)s->wifi_password[i])) return "64-byte hotspot password must be hexadecimal";
    if (!s->ssid[0] && (s->wifi_password[0] || s->mqtt_uri[0] || s->commands || s->ota)) return "Network features require a hotspot SSID";
    if (!s->mqtt_uri[0] && (s->commands || s->ota || s->mqtt_username[0] || s->mqtt_password[0])) return "MQTT features require a Broker URI";
    if (s->mqtt_uri[0]) {
        const char *scheme = prefix(s->mqtt_uri, "mqtts://") ? "mqtts://" : "mqtt://";
        if (!uri_valid(s->mqtt_uri, scheme, s->release)) return "Invalid Broker URI or reserved release hostname";
        if (s->release && !prefix(s->mqtt_uri, "mqtts://")) return "Release MQTT requires TLS (mqtts://)";
    }
    if (s->ota && (!s->commands || !s->key_configured)) return "OTA requires commands and a configured signing public key";
    if (s->ota && !uri_valid(s->ota_url, "https://", s->release)) return "OTA requires a valid HTTPS URL; release hostnames must be real";
    return NULL;
}
