/**
 * @file RAK12070-BME690-IAQ.cpp
 * @author Bernd Giesecke (bernd@giesecke.tk)
 * @brief Example sketch to demonstrate BME690_7semi library in I2C mode.
 *
 * This sketch initializes the BME690 sensor using I2C interface,
 * reads temperature, pressure, humidity, and gas resistance,
 * and prints them to the Serial Monitor.
 * It then uses a simple algorithm to calculate the IAQ values
 * using the "Integrating Air Quality Index Calculation example"
 * Ref: https://github.com/robmarkcole/bme680-mqtt/blob/master/bme680-air-quality-RC.py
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
#include <7semi_BME690.h> // Include the BME690 sensor library

// Forward declarations
void GetGasReference(void);
String CalculateIAQ(int score);
int GetHumidityScore(float current_humidity);
int GetGasScore(float current_gas);

// Create a BME690 object using I2C mode with address 0x77
BME690_7semi bme(0x76, BME690_7semi::MODE_I2C);

// Integrating Air Quality Index Calculation example
// Ref: https://github.com/robmarkcole/bme680-mqtt/blob/master/bme680-air-quality-RC.py
int humidity_score, gas_score;
float gas_reference = 2500;
float hum_reference = 40;
int getgasreference_count = 0;
int gas_lower_limit = 10000;  // Bad air quality limit
int gas_upper_limit = 300000; // Good air quality limit
float hum_weighting = 0.25;	  // so hum effect is 25% of the total air quality score
float gas_weighting = 0.75;	  // so gas effect is 75% of the total air quality score

/** Last temperature read */
float _last_temp_rak1906 = 0;
/** Last humidity read */
float _last_humid_rak1906 = 0;
/** Last pressure read */
float _last_pressure_rak1906 = 0;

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

	// Burn-in BME690
	GetGasReference();
}

void loop()
{
	// Read sensor data and check if the reading was successful
	if (bme.readSensorData())
	{

		_last_temp_rak1906 = bme.getTemperature();
		_last_humid_rak1906 = bme.getHumidity();
		_last_pressure_rak1906 = bme.getPressure();
		float _current_gas_rak1906 = bme.getGasResistance();

		// Print temperature value in degrees Celsius
		Serial.print("Temperature (°C): ");
		Serial.println(_last_temp_rak1906, 2); // 2 decimal places

		// Print pressure value in hectopascals (hPa)
		Serial.print("Pressure (hPa): ");
		Serial.println(_last_pressure_rak1906, 2);

		// Print humidity value as a percentage
		Serial.print("Humidity (%): ");
		Serial.println(_last_humid_rak1906, 2);

		// Print humidity with optional correction (e.g., 12% offset for compensation)
		Serial.print("Corrected Humidity (%): ");
		Serial.println(_last_pressure_rak1906, 2);

		// Print gas resistance value in Ohms
		Serial.print("Gas Resistance (Ohms): ");
		Serial.println(_current_gas_rak1906, 2);

		// Calculate humidity and gas scores
		humidity_score = GetHumidityScore(_last_humid_rak1906);
		gas_score = GetGasScore(_current_gas_rak1906);

		// Combine results for the final IAQ index value (0-100% where 100% is good quality air)
		float air_quality_score = humidity_score + gas_score;
		CalculateIAQ(air_quality_score);

		// Report the IAQ index in score representation instead of %
		air_quality_score = (100 - air_quality_score) * 5;

		// Print IAQ index in score representation
		Serial.print("IAQ score: ");
		Serial.println(air_quality_score, 2);

		// Separator for readability in serial monitor
		Serial.println("----------------------------");
	}
	else
	{
		// If reading fails, print an error message
		Serial.println("Failed to read sensor data.");
	}

	delay(10000); // Wait for 10 seconds before reading again
}

void GetGasReference()
{
	// Now run the sensor for a burn-in period, then use combination of relative humidity and gas resistance to estimate indoor air quality as a percentage.
	// Serial.println("Getting a new gas reference value");
	int readings = 10;
	for (int i = 1; i <= readings; i++)
	{
		// Wait for next data
		while (!bme.readSensorData())
		{
			delay(150);
		}

		// read gas for 10 x 0.150mS = 1.5secs
		gas_reference += bme.getGasResistance();
	}
	gas_reference = gas_reference / readings;
	// Serial.println("Gas Reference = "+String(gas_reference,3));
}

String CalculateIAQ(int score)
{
	String IAQ_text = "Unknown";
	score = (100 - score) * 5;
	if (score >= 301)
		IAQ_text = "Hazardous";
	else if (score >= 201 && score <= 300)
		IAQ_text = "Very Unhealthy";
	else if (score >= 176 && score <= 200)
		IAQ_text = "Unhealthy";
	else if (score >= 151 && score <= 175)
		IAQ_text = "Unhealthy for Sensitive Groups";
	else if (score >= 51 && score <= 150)
		IAQ_text = "Moderate";
	else if (score >= 00 && score <= 50)
		IAQ_text = "Good";
	Serial.printf("IAQ Score [%d] = %s\n", score, IAQ_text.c_str());
	return IAQ_text;
}

int GetHumidityScore(float current_humidity)
{ // Calculate humidity contribution to IAQ index
	// float current_humidity = bme.readHumidity();
	float hum_offset = current_humidity - hum_reference;
	if (hum_offset > 0)
	{
		humidity_score = (100 - hum_reference - hum_offset) / (100 - hum_reference) * (hum_weighting * 100);
	}
	else
	{
		humidity_score = (hum_reference + hum_offset) / hum_reference * (hum_weighting * 100);
	}

	Serial.printf("Humidity score: %d\n", humidity_score);
	return humidity_score;
}

int GetGasScore(float current_gas)
{
	// GetGasReference();

	// Calculate gas contribution to IAQ index
	// float current_gas = bme.gas_resistance;
	float gas_offset = gas_reference - current_gas;
	if (gas_offset > 0)
	{
		gas_score = (current_gas / gas_reference) * (100 - (hum_weighting * 100));
	}
	else
	{
		gas_score = 100 - (hum_weighting * 100);
	}

	Serial.printf("Gas score: %d\n", gas_score);
	return gas_score;
}