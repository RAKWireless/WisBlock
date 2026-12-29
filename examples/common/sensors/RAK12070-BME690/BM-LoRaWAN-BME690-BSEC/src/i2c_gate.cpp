/**
 * @file i2c_gate.cpp
 * @brief Gate (mutex) that serializes all I2C bus access between FreeRTOS tasks, see i2c_gate.h
 */
#include "main.h"
#include "i2c_gate.h"

/** Mutex handle. A mutex (not a binary semaphore) so a low priority task holding the bus inherits priority */
static SemaphoreHandle_t g_i2c_gate = NULL;

bool i2cGateInit(void)
{
	if (g_i2c_gate == NULL)
	{
		g_i2c_gate = xSemaphoreCreateMutex();
	}
	return g_i2c_gate != NULL;
}

bool i2cGateLock(uint32_t timeoutMs)
{
	if (g_i2c_gate == NULL)
	{
		// i2cGateInit() was forgotten. Refuse instead of running unprotected.
		return false;
	}
	return xSemaphoreTake(g_i2c_gate, mypdMS_TO_TICKS(timeoutMs)) == pdTRUE;
}

void i2cGateUnlock(void)
{
	if (g_i2c_gate != NULL)
	{
		xSemaphoreGive(g_i2c_gate);
	}
}
