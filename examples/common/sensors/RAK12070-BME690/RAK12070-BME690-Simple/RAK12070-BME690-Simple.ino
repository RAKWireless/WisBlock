/**
 * @file RAK12070-BME690-Simple.cpp
 * @author Bernd Giesecke (bernd@giesecke.tk)
 * @brief Example sketch to demonstrate BME690_7semi library in I2C mode.
 *
 * This sketch initializes the BME690 sensor using I2C interface,
 * reads temperature, pressure, humidity, and gas resistance,
 * and prints them to the Serial Monitor.
 *
 * Using 7Semi-BME690-Arduino-Library ==> https://github.com/7semi-solutions/7Semi-BME690-Arduino-Library
 *
 * Usage:
 * - Connect BME690 sensor to I2C (SDA, SCL).
 * - Upload and open Serial Monitor at 115200 baud.
 *
 * @version 0.1
 * @date 2026-12-19
 *
 * @copyright Copyright (c) 2026
 *
 */
#include <Arduino.h>
#include <Wire.h>		  // Include the I2C communication library
#include <7semi_BME690.h> // Click to install library: http://librarymanager/All#7semi_BME690

// Create a BME690 object using I2C mode with address 0x77
BME690_7semi bme(0x76, BME690_7semi::MODE_I2C);

void setup()
{
	time_t timeout = millis();
	Serial.begin(115200); // Start serial communication at 115200 baud rate
	while (!Serial)
	{
		if ((millis() - timeout) < 5000)
		{
			delay(100);
		}
		else
		{
			break;
		}
	}

	// Initialize the BME690 sensor
	if (!bme.begin())
	{
		Serial.println("BME690 initialization failed!");
		while (1)
			; // Stop here if sensor is not found
	}
	
	// Wait for sensor to be ready before start reading
	while (!bme.readSensorData())
	{
		delay(1000);
	}
}

void loop()
{
	// Read sensor data and check if the reading was successful
	if (bme.readSensorData())
	{

		// Print temperature value in degrees Celsius
		Serial.print("Temperature (*C): ");
		Serial.println(bme.getTemperature(), 2); // 2 decimal places

		// Print pressure value in hectopascals (hPa)
		Serial.print("Pressure (hPa): ");
		Serial.println(bme.getPressure(), 2);

		// Print humidity value as a percentage
		Serial.print("Humidity (%): ");
		Serial.println(bme.getHumidity(), 2);

		// Print humidity with optional correction (e.g., 12% offset for compensation)
		Serial.print("Corrected Humidity (%): ");
		Serial.println(bme.getCorrectedHumidity(), 2);

		// Print gas resistance value in Ohms
		Serial.print("Gas Resistance (Ohms): ");
		Serial.println(bme.getGasResistance(), 2);

		// Separator for readability in serial monitor
		Serial.println("----------------------------");
	}
	else
	{
		// If reading fails, print an error message
		Serial.println("Failed to read sensor data.");
	}

	delay(2000); // Wait for 2 seconds before reading again
}
