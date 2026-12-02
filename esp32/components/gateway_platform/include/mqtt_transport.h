#ifndef MQTT_TRANSPORT_H
#define MQTT_TRANSPORT_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* SDK-independent view, valid only during the message callback. */
typedef struct {
    const char *topic;
    size_t topic_len;
    const char *data;
    size_t data_len, total_data_len, current_data_offset;
    bool retain;
} MqttMessage;

typedef void (*MqttStateChanged)(bool online);
typedef void (*MqttMessageReceived)(const MqttMessage *message);
void mqtt_transport_init(const char *status_topic, const char *will,
                         MqttStateChanged changed, MqttMessageReceived received);
void mqtt_transport_poll(uint32_t now, bool wifi_online);
void mqtt_transport_wifi_lost(void);
bool mqtt_transport_online(void);
int mqtt_transport_subscribe(const char *topic, int qos);
int mqtt_transport_publish(const char *topic, const char *data, size_t size, int retain);
#endif
