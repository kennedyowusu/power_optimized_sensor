#include "dht22.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "rom/ets_sys.h"

static const char *TAG = "DHT22";

#define DHT22_TIMEOUT_US 255
#define DHT22_DATA_BITS 40

/**
 * Wait for pin to reach expected level with timeout
 */
static int wait_for_level(gpio_num_t gpio, int level, int timeout_us) {
    int elapsed = 0;
    while (gpio_get_level(gpio) != level) {
        if (elapsed++ > timeout_us) {
            return -1;  // Timeout
        }
        ets_delay_us(1);
    }
    return elapsed;
}

/**
 * Read temperature and humidity from DHT22
 */
esp_err_t dht22_read(const dht22_config_t *config, float *temperature, float *humidity) {
    if (!config || !temperature || !humidity) {
        return ESP_ERR_INVALID_ARG;
    }

    uint8_t data[5] = {0};
    gpio_num_t gpio = config->gpio_num;

    // ===== ADD THIS: Explicitly initialize GPIO =====
    // Reset GPIO configuration (important after deep sleep)
    gpio_reset_pin(gpio);

    // Configure as output with pull-up
    gpio_config_t io_conf = {
        .pin_bit_mask = (1ULL << gpio),
        .mode = GPIO_MODE_OUTPUT_OD,  // Open-drain mode
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&io_conf);
    // ===== END OF ADDITION =====

    // Send start signal (LOW for at least 1ms)
    gpio_set_level(gpio, 0);
    vTaskDelay(pdMS_TO_TICKS(20));  // 20ms LOW

    // Pull HIGH and wait for sensor response
    gpio_set_level(gpio, 1);
    ets_delay_us(40);  // Changed from 30 to 40us

    // Switch to input mode
    gpio_set_direction(gpio, GPIO_MODE_INPUT);

    // Wait for sensor to pull LOW (response signal)
    if (wait_for_level(gpio, 0, DHT22_TIMEOUT_US) < 0) {
        ESP_LOGE(TAG, "No response from sensor (timeout waiting for LOW)");
        return ESP_FAIL;
    }

    // Wait for sensor to pull HIGH
    if (wait_for_level(gpio, 1, DHT22_TIMEOUT_US) < 0) {
        ESP_LOGE(TAG, "No response from sensor (timeout waiting for HIGH)");
        return ESP_FAIL;
    }

    // Wait for sensor to pull LOW (ready to send data)
    if (wait_for_level(gpio, 0, DHT22_TIMEOUT_US) < 0) {
        ESP_LOGE(TAG, "No response from sensor (timeout before data)");
        return ESP_FAIL;
    }

    // Read 40 bits of data (5 bytes)
    for (int i = 0; i < DHT22_DATA_BITS; i++) {
        // Wait for HIGH signal (start of bit)
        if (wait_for_level(gpio, 1, DHT22_TIMEOUT_US) < 0) {
            ESP_LOGE(TAG, "Data timeout at bit %d (waiting for HIGH)", i);
            return ESP_FAIL;
        }

        // Measure HIGH duration to determine if bit is 0 or 1
        int high_time = wait_for_level(gpio, 0, DHT22_TIMEOUT_US);
        if (high_time < 0) {
            ESP_LOGE(TAG, "Data timeout at bit %d (waiting for LOW)", i);
            return ESP_FAIL;
        }

        // If HIGH > 40us, bit is 1; otherwise bit is 0
        if (high_time > 40) {
            data[i / 8] |= (1 << (7 - (i % 8)));
        }
    }

    // Verify checksum
    uint8_t checksum = data[0] + data[1] + data[2] + data[3];
    if (checksum != data[4]) {
        ESP_LOGE(TAG, "Checksum error: expected %d, got %d", data[4], checksum);
        return ESP_FAIL;
    }

    // Calculate humidity (data[0-1])
    uint16_t raw_humidity = (data[0] << 8) | data[1];
    *humidity = raw_humidity / 10.0f;

    // Calculate temperature (data[2-3])
    uint16_t raw_temp = ((data[2] & 0x7F) << 8) | data[3];
    *temperature = raw_temp / 10.0f;

    // Check for negative temperature
    if (data[2] & 0x80) {
        *temperature = -*temperature;
    }

    ESP_LOGI(TAG, "Read: %.1f°C, %.1f%%", *temperature, *humidity);

    return ESP_OK;
}
