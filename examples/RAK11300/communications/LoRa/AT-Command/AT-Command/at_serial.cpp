/**
 * @file at_serial.cpp
 * @author Bernd Giesecke (bernd.giesecke@rakwireless.com)
 * @brief Task to handle Serial input
 * @version 0.1
 * @date 2021-10-09
 * 
 * @copyright Copyright (c) 2021
 * 
 */
#include "main.h"

/** Task that handles the serial input */
TaskHandle_t _serial_task_thread = NULL;

void serial1_rx_handler(void)
{
	if (_serial_task_thread != NULL)
	{
		BaseType_t woken = pdFALSE;
		xTaskNotifyFromISR(_serial_task_thread, SIGNAL_RX, eSetBits, &woken);
		portYIELD_FROM_ISR(woken);
	}
}

// Task to handle timer events
void _serial_task(void *parameters)
{
	// attachInterrupt(SERIAL1_RX, serial1_rx_handler, RISING);

	// Flush for serial USB RX
	if (Serial.available())
	{
		while (Serial.available() > 0)
		{
			Serial.read();
			delay(10);
		}
	}

	// Flush for serial 1 RX
	if (Serial1.available())
	{
		while (Serial1.available() > 0)
		{
			Serial1.read();
			delay(10);
		}
	}

	while (true)
	{
		// Wait for serial USB RX
		if (Serial.available())
		{
			while (Serial.available() > 0)
			{
				at_serial_input(uint8_t(Serial.read()));
				delay(5);
			}
		}

		// Wait for serial 1 RX
		// xTaskNotifyWait(0, 0xFFFFFFFF, NULL, portMAX_DELAY);
		if (Serial1.available())
		{
			while (Serial1.available() > 0)
			{
				at_serial_input(uint8_t(Serial1.read()));
				delay(5);
			}
		}
		delay(100);
		yield();
	}
}

bool init_serial_task(void)
{
	// At the priority of loop(), with a 4 kB stack: FreeRTOS counts it in words
	return xTaskCreate(_serial_task, "SERIAL", 4096 / sizeof(StackType_t), NULL,
					   uxTaskPriorityGet(NULL), &_serial_task_thread) == pdPASS;
}
