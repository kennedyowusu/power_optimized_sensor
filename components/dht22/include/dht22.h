#ifndef DHT22_H
#define DHT22_H

#include "driver/gpio.h"
#include "esp_err.h"

/**
 * DHT22 Configuration
 */
typedef struct {
    gpio_num_t gpio_num;  // GPIO pin number
} dht22_config_t;

/**
 * Read temperature and humidity from DHT22
 *
 * @param config DHT22 configuration
 * @param temperature Pointer to store temperature (°C)
 * @param humidity Pointer to store humidity (%)
 * @return ESP_OK on success, ESP_FAIL on error
 */
esp_err_t dht22_read(const dht22_config_t *config, float *temperature, float *humidity);

#endif // DHT22_H
