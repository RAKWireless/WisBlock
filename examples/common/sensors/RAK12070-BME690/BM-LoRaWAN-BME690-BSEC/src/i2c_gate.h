/**
 * @file i2c_gate.h
 * @brief Gate (mutex) that serializes all I2C bus access between FreeRTOS tasks
 *
 * The BME690 BSEC3 task runs in the background and talks to the sensor whenever BSEC needs
 * a measurement. Any other task (loop(), timers, future sensors read from loop()) that uses
 * `Wire` at the same time would corrupt a transfer. Every group of Wire calls that must not be
 * interleaved ("a transaction") has to run while holding this gate.
 *
 * Usage for any I2C access outside of bme690_bsec.cpp:
 *
 *     {
 *         I2cGuard gate;                 // waits up to I2C_GATE_TIMEOUT_MS
 *         if (!gate)                     // timeout: do not touch the bus
 *         {
 *             MYLOG("SENS", "I2C busy");
 *             return false;
 *         }
 *         Wire.beginTransmission(addr);
 *         Wire.write(reg);
 *         Wire.endTransmission();
 *         Wire.requestFrom(addr, len);
 *         ...
 *     }                                  // gate released here
 *
 * Rules
 *  - Call i2cGateInit() once in setup(), before Wire.begin() and before any task uses I2C.
 *  - Hold the gate only for the bus transfer, never across delay() or while waiting for a sensor,
 *    so other tasks can use the bus in between.
 *  - The gate is not recursive. Do not take it again while you already hold it.
 *  - Never use it from an interrupt.
 */
#ifndef I2C_GATE_H
#define I2C_GATE_H

#include <Arduino.h>

/** Maximum time to wait for the gate in ms */
#ifndef I2C_GATE_TIMEOUT_MS
#define I2C_GATE_TIMEOUT_MS 200
#endif

/**
 * @brief Create the gate. Call once from setup() before the first I2C use.
 * @return true if the gate exists (calling it again is harmless)
 */
bool i2cGateInit(void);

/**
 * @brief Take the gate
 * @param timeoutMs maximum wait time in ms
 * @return true if the caller now owns the gate, false on timeout or if i2cGateInit() was not called
 */
bool i2cGateLock(uint32_t timeoutMs = I2C_GATE_TIMEOUT_MS);

/** @brief Release the gate. Only call after a successful i2cGateLock(). */
void i2cGateUnlock(void);

/**
 * @brief Scoped owner of the gate (RAII): locks in the constructor, unlocks in the destructor
 *
 * Test it with `if (!gate)` or gate.locked() to find out whether the lock was obtained.
 */
class I2cGuard
{
public:
	explicit I2cGuard(uint32_t timeoutMs = I2C_GATE_TIMEOUT_MS) : _locked(i2cGateLock(timeoutMs)) {}
	~I2cGuard()
	{
		if (_locked)
		{
			i2cGateUnlock();
		}
	}
	bool locked(void) const { return _locked; }
	explicit operator bool(void) const { return _locked; }

	// A guard owns the gate, so it must not be copied
	I2cGuard(const I2cGuard &) = delete;
	I2cGuard &operator=(const I2cGuard &) = delete;

private:
	bool _locked;
};

#endif // I2C_GATE_H
