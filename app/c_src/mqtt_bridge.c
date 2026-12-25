#include "zephyr/kernel.h"
#include <stdint.h>
#include <stdio.h>
#include <zephyr/net/mqtt.h>
#include <zephyr/net/socket.h>
#include <zephyr/logging/log.h>
#include <zephyr/posix/poll.h>
#include <zephyr/random/random.h>

#include <app/wifi_settings.h>

LOG_MODULE_REGISTER(mqtt_bridge, LOG_LEVEL_INF);

#define COMM_TIMEOUT 2000
#define PUBLISH_TIMEOUT 500

static const uint8_t topic_str[] = "RHsensors/RH4sense/";

static struct mqtt_client client_ctx;
static struct sockaddr_storage broker_addr;
static uint8_t rx_buffer[256];
static uint8_t tx_buffer[256];

static struct pollfd fds[1];
static int nfds;
static bool is_connected = false;

static void mqtt_evt_handler(struct mqtt_client *const client, const struct mqtt_evt *evt)
{
    switch (evt->type) {
        case MQTT_EVT_CONNACK:
            if (evt->result == 0) {
                LOG_INF("MQTT client connected!\n");
                is_connected = true;
            } else if (evt->result == MQTT_NOT_AUTHORIZED) {
                LOG_INF("MQTT Authorization failed!");
            } else {
                LOG_INF("MQTT connection failed: %d\n", evt->result);
            }
        break;
        
        default:
        break;
    }
}

int32_t mqtt_bridge_connect(void) {
    mqtt_client_init(&client_ctx);

    // Configure broker address details (e.g., 192.168.1.21:1883)
    struct sockaddr_in *broker4 = (struct sockaddr_in *)&broker_addr;
    broker4->sin_family = AF_INET;
    broker4->sin_port = htons(1883);
    zsock_inet_pton(AF_INET, "192.168.1.21", &broker4->sin_addr);

    client_ctx.client_id.utf8 = (const uint8_t *)"Zephyr_RH_Sensor";
    client_ctx.client_id.size = strlen("Zephyr_RH_Sensor");
    client_ctx.broker = &broker_addr;
    client_ctx.evt_cb = mqtt_evt_handler;

    client_ctx.user_name = malloc(sizeof(struct mqtt_utf8));   
    client_ctx.user_name->utf8 = (const uint8_t*)MQTT_USER;
    client_ctx.user_name->size = strlen(MQTT_USER);
    client_ctx.password = malloc(sizeof(struct mqtt_utf8));
    client_ctx.password->utf8 = (const uint8_t*)MQTT_PASSWORD;
    client_ctx.password->size = strlen(MQTT_PASSWORD);
    client_ctx.transport.type = MQTT_TRANSPORT_NON_SECURE;
    client_ctx.protocol_version = MQTT_VERSION_3_1_1;

    client_ctx.rx_buf = rx_buffer;
    client_ctx.rx_buf_size = sizeof(rx_buffer);
    client_ctx.tx_buf = tx_buffer;
    client_ctx.tx_buf_size = sizeof(tx_buffer);

    int err = -EINVAL;
    int i = 3;

    while ((i > 0) && (is_connected == false)) {
        err = mqtt_connect(&client_ctx);
        if (err != 0) {
            k_sleep(K_SECONDS(1));
            continue;
        }

        if (client_ctx.transport.type == MQTT_TRANSPORT_NON_SECURE) {
            fds[0].fd = client_ctx.transport.tcp.sock;
        }

        fds[0].events = POLLIN;
        nfds = 1;

        if (nfds > 0) {
            if (poll(fds, nfds, COMM_TIMEOUT) < 0) {
                LOG_ERR("poll error: %d", errno);
            }
            else {
                mqtt_input(&client_ctx);
            }
        }

        if (is_connected == false) {
            mqtt_abort(&client_ctx);
            k_sleep(K_SECONDS(1));
        }
    }

    return err;
}

int32_t mqtt_bridge_send_data(const uint8_t * subtopic, size_t st_len, const uint8_t * payload, size_t pl_len) {
    struct mqtt_publish_param param;
    uint8_t buffer[128] = {0};
    uint8_t len = strlen(topic_str) + st_len;
    memcpy(buffer, topic_str, strlen(topic_str));
    memcpy(buffer + strlen(topic_str), subtopic, st_len);
    buffer[len] = '\0';

    //LOG_INF("Topic: %s", buffer);

    param.message.topic.qos = MQTT_QOS_0_AT_MOST_ONCE;
    param.message.topic.topic.utf8 = buffer;
    param.message.topic.topic.size = len;
    param.message.payload.data = (uint8_t*)payload;
    param.message.payload.len = pl_len;
    param.message_id = sys_rand16_get();
    
    param.dup_flag = 0;
    param.retain_flag = 0;

    int32_t ret = mqtt_publish(&client_ctx, &param);

    if (ret != 0) {
        LOG_ERR("mqtt_bridge_send_data: publish error = %d", ret);
        is_connected = false;
        return ret;
    }

    if (nfds > 0) {
        ret = poll(fds, nfds, PUBLISH_TIMEOUT);
        if (ret < 0) {
            LOG_ERR("mqtt_bridge_send_data: poll error: %d", errno);
            is_connected = false;
            return ret;
        }
    }

    ret = mqtt_input(&client_ctx);

    if (ret != 0) {
        LOG_ERR("mqtt_bridge_send_data: input error %d", ret); 
        is_connected = false;
        return ret;
    }

    ret = mqtt_live(&client_ctx);

    if ((ret != 0) && (ret != -EAGAIN)) {
        LOG_ERR("mqtt_bridge_send_data: live error %d", ret);
        is_connected = false;
        return ret;
    }

    ret = mqtt_input(&client_ctx);

    if (ret != 0) {
        LOG_ERR("mqtt_bridge_send_data: keep_alive input error %d", ret); 
        is_connected = false;
        return ret;
    }

    return ret;
}
