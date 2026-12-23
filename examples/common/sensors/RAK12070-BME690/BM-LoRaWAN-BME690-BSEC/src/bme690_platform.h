/**
 * @file bme690_platform.h
 * @brief Differences between the three MCU families for the BME690/BSEC3 task (see bme690_bsec.cpp)
 *
 *  | MCU (boards)                    | FreeRTOS stack depth unit | task priority          | data lock                  |
 *  |---------------------------------|---------------------------|------------------------|----------------------------|
 *  | nRF52840 (RAK4630, RAK3400)     | 32-bit words              | TASK_PRIO_LOW          | taskENTER_CRITICAL()       |
 *  | ESP32-S3 (RAK3112)              | BYTES (ESP-IDF)           | tskIDLE_PRIORITY + 1   | portENTER_CRITICAL(&mux)   |
 *  | RP2040 (RAK11300)               | 32-bit words              | tskIDLE_PRIORITY + 1   | taskENTER_CRITICAL()       |
 *
 * Provides: BME690_STACK_UNIT, BME690_TASK_PRIO, BME690_TASK_STACK_BYTES,
 *           BME690_DATA_LOCK(), BME690_DATA_UNLOCK()
 * On ESP32 the .cpp must define `static portMUX_TYPE g_bme690_mux = portMUX_INITIALIZER_UNLOCKED;`
 */
#ifndef BME690_PLATFORM_H
#define BME690_PLATFORM_H

#if defined(ARDUINO_ARCH_ESP32)
#define BME690_STACK_UNIT 1 // xTaskCreate() stack depth is in bytes
#define BME690_TASK_PRIO (tskIDLE_PRIORITY + 1)
#define BME690_DEFAULT_STACK_BYTES 12288
#define BME690_DATA_LOCK() portENTER_CRITICAL(&g_bme690_mux)
#define BME690_DATA_UNLOCK() portEXIT_CRITICAL(&g_bme690_mux)
#elif defined(NRF52_SERIES) || defined(ARDUINO_ARCH_NRF52)
#define BME690_STACK_UNIT 4 // xTaskCreate() stack depth is in 32-bit words
#define BME690_TASK_PRIO TASK_PRIO_LOW
#define BME690_DEFAULT_STACK_BYTES 8192
#define BME690_DATA_LOCK() taskENTER_CRITICAL()
#define BME690_DATA_UNLOCK() taskEXIT_CRITICAL()
#elif defined(ARDUINO_ARCH_RP2040)
#define BME690_STACK_UNIT 4 // xTaskCreate() stack depth is in 32-bit words
#define BME690_TASK_PRIO (tskIDLE_PRIORITY + 1)
#define BME690_DEFAULT_STACK_BYTES 8192
#define BME690_DATA_LOCK() taskENTER_CRITICAL()
#define BME690_DATA_UNLOCK() taskEXIT_CRITICAL()
#else
#error "BME690/BSEC3 supports nRF52840 (Cortex-M4F), ESP32-S3 and RP2040 (Cortex-M0+). There is no BSEC3 library for this MCU."
#endif

/** FreeRTOS stack of the BSEC task in BYTES (converted to the unit of the platform when the task is created) */
#ifndef BME690_TASK_STACK_BYTES
#define BME690_TASK_STACK_BYTES BME690_DEFAULT_STACK_BYTES
#endif

#endif // BME690_PLATFORM_H
