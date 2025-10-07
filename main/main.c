#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_system.h"
#include "esp_log.h"
#include "esp_sleep.h"
#include "driver/gpio.h"
#include "driver/rtc_io.h"
#include "dht22.h"

static const char *TAG = "POWER_OPT";

// Configuration
#define LED_PIN GPIO_NUM_2
#define DHT22_PIN GPIO_NUM_4
#define SLEEP_DURATION_SEC 30  // 30s for testing, 600s for production

// RTC memory
RTC_DATA_ATTR int boot_count = 0;
RTC_DATA_ATTR float last_temperature = 0.0;
RTC_DATA_ATTR float last_humidity = 0.0;
RTC_DATA_ATTR uint32_t total_awake_time_ms = 0;

/**
 * Configure unused GPIOs to minimize leakage current
 */
static void configure_unused_gpios(void) {
    ESP_LOGI(TAG, "Configuring unused GPIOs for low power...");

    const gpio_num_t used_pins[] = {LED_PIN, DHT22_PIN};
    const int num_used_pins = sizeof(used_pins) / sizeof(used_pins[0]);

    for (int gpio = 0; gpio < GPIO_NUM_MAX; gpio++) {
        bool is_used = false;
        for (int i = 0; i < num_used_pins; i++) {
            if (gpio == used_pins[i]) {
                is_used = true;
                break;
            }
        }

        if (!is_used && GPIO_IS_VALID_GPIO(gpio)) {
            gpio_config_t io_conf = {
                .pin_bit_mask = (1ULL << gpio),
                .mode = GPIO_MODE_INPUT,
                .pull_up_en = GPIO_PULLUP_DISABLE,
                .pull_down_en = GPIO_PULLDOWN_ENABLE,
                .intr_type = GPIO_INTR_DISABLE,
            };
            gpio_config(&io_conf);
        }
    }
}

/**
 * Initialize LED
 */
static void led_init(void) {
    gpio_config_t io_conf = {
        .pin_bit_mask = (1ULL << LED_PIN),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&io_conf);
    gpio_set_level(LED_PIN, 0);
}

/**
 * Blink LED
 */
static void led_blink(int times) {
    for (int i = 0; i < times; i++) {
        gpio_set_level(LED_PIN, 1);
        vTaskDelay(pdMS_TO_TICKS(100));
        gpio_set_level(LED_PIN, 0);
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}

/**
 * Print wake reason
 */
static void print_wake_reason(void) {
    esp_sleep_wakeup_cause_t wake_reason = esp_sleep_get_wakeup_cause();

    switch (wake_reason) {
        case ESP_SLEEP_WAKEUP_TIMER:
            ESP_LOGI(TAG, "Wake: Timer");
            break;
        case ESP_SLEEP_WAKEUP_UNDEFINED:
        default:
            ESP_LOGI(TAG, "Wake: Power-on reset");
            break;
    }
}

/**
 * Read DHT22 with retry
 */
static bool read_sensor(float *temp, float *hum) {
    dht22_config_t dht_cfg = {.gpio_num = DHT22_PIN};

    for (int attempt = 1; attempt <= 3; attempt++) {
        ESP_LOGI(TAG, "Reading DHT22 (attempt %d/3)...", attempt);

        if (dht22_read(&dht_cfg, temp, hum) == ESP_OK) {
            ESP_LOGI(TAG, "✓ Success: %.1f°C, %.1f%%", *temp, *hum);
            return true;
        }

        ESP_LOGW(TAG, "✗ Failed attempt %d", attempt);
        if (attempt < 3) vTaskDelay(pdMS_TO_TICKS(2000));
    }

    return false;
}

/**
 * Display summary with power stats
 */
static void display_summary(uint32_t awake_ms) {
    ESP_LOGI(TAG, "=== Boot #%d Summary ===", boot_count);
    ESP_LOGI(TAG, "Temp: %.1f°C, Humidity: %.1f%%", last_temperature, last_humidity);
    ESP_LOGI(TAG, "Awake time: %lu ms", awake_ms);
    ESP_LOGI(TAG, "Total awake: %lu ms", total_awake_time_ms);
    ESP_LOGI(TAG, "======================");
}

/**
 * Prepare for deep sleep with maximum optimization
 */
static void prepare_deep_sleep(void) {
    ESP_LOGI(TAG, "Optimizing for deep sleep...");

    // Turn off LED
    gpio_set_level(LED_PIN, 0);

    // Power down peripherals during sleep
    esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_PERIPH, ESP_PD_OPTION_OFF);
    esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_SLOW_MEM, ESP_PD_OPTION_OFF);
    esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_FAST_MEM, ESP_PD_OPTION_OFF);

    ESP_LOGI(TAG, "Deep sleep preparation complete");
}

/**
 * Enter deep sleep
 */
static void enter_deep_sleep(void) {
    ESP_LOGI(TAG, "Entering deep sleep for %ds...", SLEEP_DURATION_SEC);

    led_blink(3);
    prepare_deep_sleep();

    esp_sleep_enable_timer_wakeup(SLEEP_DURATION_SEC * 1000000ULL);

    vTaskDelay(pdMS_TO_TICKS(100));
    esp_deep_sleep_start();
}

void app_main(void) {
    // Record wake time
    uint32_t wake_time_ms = esp_log_timestamp();

    boot_count++;

    ESP_LOGI(TAG, "====================================");
    ESP_LOGI(TAG, "Power-Optimized Sensor - Boot #%d", boot_count);
    ESP_LOGI(TAG, "====================================");

    print_wake_reason();

    // Power optimizations
    configure_unused_gpios();

    // Initialize
    led_init();
    led_blink(2);

    // Sensor stabilization
    ESP_LOGI(TAG, "Stabilizing sensor...");
    vTaskDelay(pdMS_TO_TICKS(2000));

    // Read sensor
    float temperature, humidity;
    if (read_sensor(&temperature, &humidity)) {
        last_temperature = temperature;
        last_humidity = humidity;
    } else {
        ESP_LOGW(TAG, "Using last values");
    }

    // Calculate awake time
    uint32_t awake_ms = esp_log_timestamp() - wake_time_ms;
    total_awake_time_ms += awake_ms;

    display_summary(awake_ms);

    vTaskDelay(pdMS_TO_TICKS(2000));

    enter_deep_sleep();
}
