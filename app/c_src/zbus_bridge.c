#include <zephyr/zbus/zbus.h>
#include "app/sensor_data.h"
#include <zephyr/net_buf.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(zbus_bridge, CONFIG_APP_LOG_LEVEL);

// Define the zbus subscribers here: 
ZBUS_MSG_SUBSCRIBER_DEFINE(wifi_sub);
//ZBUS_MSG_SUBSCRIBER_DEFINE(display_sub);

// C handles the complex Zbus channel definition
//ZBUS_CHAN_DEFINE(sensor_data_channel, struct sensor_msg, NULL, NULL, ZBUS_OBSERVERS(wifi_sub, display_sub), ZBUS_MSG_INIT(0));
ZBUS_CHAN_DEFINE(sensor_data_channel, struct sensor_msg, NULL, NULL, ZBUS_OBSERVERS(wifi_sub), ZBUS_MSG_INIT(0));

// Define your own accessible pool
NET_BUF_POOL_HEAP_DEFINE(my_zbus_pool, CONFIG_ZBUS_MSG_SUBSCRIBER_NET_BUF_POOL_SIZE, sizeof(struct zbus_channel *), NULL);

// Publish function from Rust
int zbus_bridge_publish_rht(struct sensor_msg *msg) {
    #ifdef CONFIG_NET_BUF_POOL_USAGE
    // Debug check of potential memory leak:
    // Requires CONFIG_NET_BUF_POOL_USAGE=y
    size_t available = net_buf_get_available(&my_zbus_pool);
    size_t max_used  = net_buf_get_max_used(&my_zbus_pool);
    
    LOG_INF("Pool usage: %d, max used: %d\r\n", available, max_used);
    #endif

    return zbus_chan_pub(&sensor_data_channel, msg, K_NO_WAIT);
}

// Subscribe: Wait and read function from Rust
int zbus_bridge_wait_read(const struct zbus_observer *sub, 
                         const struct zbus_channel **chan,
                         struct sensor_msg *msg) {
    return zbus_sub_wait_msg(sub, chan, msg, K_FOREVER);
}

int zbus_bridge_init(void) {
    zbus_chan_set_msg_sub_pool(&sensor_data_channel, &my_zbus_pool);

    return 0;
}
