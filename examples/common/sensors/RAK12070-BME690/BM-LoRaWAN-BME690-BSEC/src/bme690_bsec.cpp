/**
 * @file bme690_bsec.cpp
 * @brief Bosch BME690 with Bosch BSEC3 (raw SDK), running as a background task
 *
 *  - init_rak12070() starts the sensor task and returns immediately.
 *  - The task runs BSEC3 on its own schedule. It sleeps until BSEC says the next call is due
 *    (next_call) or a measurement is finished, so the MCU can sleep (FreeRTOS tickless idle).
 *    Whenever BSEC delivers new outputs they are stored as "latest values".
 *  - read_rak12070() is called from loop() when the STATUS event is handled. It copies the latest
 *    values and adds them to the Cayenne LPP payload. It never touches the sensor or the I2C bus.
 *
 * The BSEC state (what BSEC has learned about the air, needed for a good IAQ) is saved to flash every
 * BME690_STATE_SAVE_INTERVAL_H hours and restored after a reboot or power cycle, see "BSEC state" below.
 *
 * All I2C transfers of the sensor go through the I2C gate (i2c_gate.h), so other sensors can be
 * read from loop() or from other tasks without corrupting each other's transfers.
 *
 * BSEC runs in its own task because the Arduino loop() task of the Adafruit nRF52 core only has a
 * 4 KB stack.
 */
#include "main.h"
#include "bme690_platform.h" // stack unit, priority and data lock of nRF52840 / ESP32-S3 / RP2040
#include "bsec_interface.h" // Bosch BSEC3 SDK (bsec/inc, installed by scripts/install_bsec.py)
#include "bsec3_profile.h"	// BME690 IAQ configuration blob selected in platformio.ini
#include "bme69x.h"			// Bosch BME69x SensorAPI (lib/Bme69x_SensorAPI)

// ---------------------------------------------------------------- settings (override with -D in platformio.ini)
/** I2C address of the BME690, 0 = auto-detect 0x76 / 0x77 */
#ifndef BME690_I2C_ADDR
#define BME690_I2C_ADDR 0
#endif
/** Fixed offset BSEC subtracts from the temperature to compensate self heating of the board, in degC */
#ifndef BME690_TEMP_OFFSET_C
#define BME690_TEMP_OFFSET_C 0.0f
#endif
// BME690_TASK_STACK_BYTES (stack of the BSEC task) is defined in bme690_platform.h, 8 KB (ESP32-S3: 12 KB)
/** IAQ is only added to the payload if BSEC reports at least this accuracy (0..3). 0 = always */
#ifndef BME690_MIN_IAQ_ACCURACY
#define BME690_MIN_IAQ_ACCURACY 0
#endif
/** Values older than this are not added to the payload (sensor task stuck or sensor gone) */
#ifndef BME690_MAX_AGE_MS
#define BME690_MAX_AGE_MS (2UL * BSEC3_SAMPLE_PERIOD_S * 1000UL + 10000UL)
#endif
/** Wait before the sensor is initialized again after a failed start, in seconds */
#ifndef BME690_RETRY_INIT_S
#define BME690_RETRY_INIT_S 30
#endif
/** Consecutive errors after which the sensor and BSEC are initialized again */
#ifndef BME690_MAX_ERRORS
#define BME690_MAX_ERRORS 5
#endif
/** Save the BSEC state to flash every n hours, 0 = never save and never restore */
#ifndef BME690_STATE_SAVE_INTERVAL_H
#define BME690_STATE_SAVE_INTERVAL_H 6
#endif
/** The state is only saved if the IAQ accuracy is at least this (0..3). Bosch's example saves at 3. */
#ifndef BME690_STATE_MIN_ACCURACY
#define BME690_STATE_MIN_ACCURACY 1
#endif
/** Flash key of the state. Max 15 characters (NVS limit on ESP32) */
#ifndef BME690_STATE_KEY
#define BME690_STATE_KEY "wb_bme690"
#endif
/** Debug output of the sensor task. 1 = print every BSEC result and the stack headroom */
#ifndef BME690_DEBUG
#define BME690_DEBUG MY_DEBUG
#endif

#define BSEC_CHECK_INPUT(x, shift) ((x) & (1 << ((shift)-1)))
#define BSEC_TOTAL_HEAT_DUR UINT16_C(140)	  // ms, parallel mode heater cycle
#define BSEC_INSTANCE_BUF_SIZE 4096			  // bsec_get_instance_size() is ~3.3 KB for 3.3.0.1
#define WAKE_RETRY_NS INT64_C(20000000)		  // 20 ms
#define BME690_STATE_RETRY_NS INT64_C(500000000) // wait for data of a finished measurement

// ---------------------------------------------------------------- latest values (shared with loop())
#define HAVE_TEMP_HUM 0x01
#define HAVE_PRESSURE 0x02
#define HAVE_IAQ 0x04

struct Bme690Data
{
	uint8_t flags = 0;		// HAVE_* bits, 0 = nothing valid
	uint32_t ts_ms = 0;		// millis() when the values were stored
	float temp_c = 0;		// heat compensated temperature, degC
	float hum_pct = 0;		// heat compensated relative humidity, %
	float press_hpa = 0;	// pressure, hPa
	float gas_ohm = 0;		// raw gas resistance, Ohm
	float iaq = 0;			// IAQ index 0..500
	float static_iaq = 0;	// static IAQ index
	float co2_eq = 0;		// CO2 equivalent, ppm
	uint8_t iaq_acc = 0;	// IAQ accuracy 0..3
	uint8_t stab = 0;		// stabilization status
	uint8_t runin = 0;		// run-in status
};

static Bme690Data g_latest;
#ifdef ARDUINO_ARCH_ESP32
static portMUX_TYPE g_bme690_mux = portMUX_INITIALIZER_UNLOCKED; // used by BME690_DATA_LOCK()
#endif
#define DATA_LOCK() BME690_DATA_LOCK()
#define DATA_UNLOCK() BME690_DATA_UNLOCK()

// ---------------------------------------------------------------- debug output (no printf float: newlib-nano)
#if BME690_DEBUG > 0
#define BLOG(text)                   \
	do                               \
	{                                \
		Serial.print("[BME690] ");   \
		Serial.println(text);        \
	} while (0)
#else
#define BLOG(text)
#endif

// ---------------------------------------------------------------- BSEC / BME690 state (BSEC task only)
static uint8_t bsecInstance[BSEC_INSTANCE_BUF_SIZE] __attribute__((aligned(8)));
static uint8_t bsecWork[BSEC_MAX_WORKBUFFER_SIZE];

static struct bme69x_dev bme;
static struct bme69x_conf bmeCfg;
static struct bme69x_heatr_conf heatrCfg;
static uint8_t i2cAddr;

static bsec_bme_settings_t bmeSettings;
static uint8_t opMode = BME69X_SLEEP_MODE;
static bool measurementPending = false;
static int64_t measurementReadyNs = 0;

// ---------------------------------------------------------------- time
static int64_t nowNs(void)
{
	static uint32_t last = 0;
	static uint32_t wraps = 0;
	const uint32_t ms = millis();
	if (ms < last)
	{
		wraps++; // millis() wrapped (49.7 days)
	}
	last = ms;
	return ((int64_t)wraps * INT64_C(0x100000000) + ms) * INT64_C(1000000);
}

/** Sleep for ms (clamped 5 ms .. 10 min). With tickless idle the MCU sleeps while all tasks wait. */
static void sleepMs(int64_t ms)
{
	if (ms < 5)
	{
		ms = 5;
	}
	if (ms > 600000)
	{
		ms = 600000;
	}
	delay((uint32_t)ms);
}

// ---------------------------------------------------------------- BME69x <-> Wire glue, every transfer under the I2C gate
static BME69X_INTF_RET_TYPE i2cRead(uint8_t reg, uint8_t *data, uint32_t len, void *)
{
	I2cGuard gate;
	if (!gate)
	{
		return BME69X_E_COM_FAIL;
	}
	Wire.beginTransmission(i2cAddr);
	Wire.write(reg);
	if (Wire.endTransmission() != 0)
	{
		return BME69X_E_COM_FAIL;
	}
	if (Wire.requestFrom((uint8_t)i2cAddr, (size_t)len) != len)
	{
		return BME69X_E_COM_FAIL;
	}
	for (uint32_t i = 0; i < len; i++)
	{
		data[i] = Wire.read();
	}
	return BME69X_INTF_RET_SUCCESS;
}

static BME69X_INTF_RET_TYPE i2cWrite(uint8_t reg, const uint8_t *data, uint32_t len, void *)
{
	I2cGuard gate;
	if (!gate)
	{
		return BME69X_E_COM_FAIL;
	}
	Wire.beginTransmission(i2cAddr);
	Wire.write(reg);
	for (uint32_t i = 0; i < len; i++)
	{
		Wire.write(data[i]);
	}
	return Wire.endTransmission() == 0 ? BME69X_INTF_RET_SUCCESS : BME69X_E_COM_FAIL;
}

/** Delay used by the driver. The gate is NOT held here. */
static void delayUs(uint32_t us, void *)
{
	if (us >= 1000)
	{
		delay(us / 1000); // yields to FreeRTOS
	}
	delayMicroseconds(us % 1000);
}

static bool probeAddress(uint8_t addr)
{
	I2cGuard gate;
	if (!gate)
	{
		return false;
	}
	Wire.beginTransmission(addr);
	return Wire.endTransmission() == 0;
}

static uint8_t findBme(uint8_t wanted)
{
	if (wanted)
	{
		return probeAddress(wanted) ? wanted : 0;
	}
	if (probeAddress(0x76))
	{
		return 0x76;
	}
	if (probeAddress(0x77))
	{
		return 0x77;
	}
	return 0;
}

// ---------------------------------------------------------------- BME690 setup per BSEC request
static bool configureForced(void)
{
	if (bme69x_get_conf(&bmeCfg, &bme) != BME69X_OK)
	{
		return false;
	}
	bmeCfg.os_hum = bmeSettings.humidity_oversampling;
	bmeCfg.os_temp = bmeSettings.temperature_oversampling;
	bmeCfg.os_pres = bmeSettings.pressure_oversampling;
	if (bme69x_set_conf(&bmeCfg, &bme) != BME69X_OK)
	{
		return false;
	}

	heatrCfg.enable = BME69X_ENABLE;
	heatrCfg.heatr_temp = bmeSettings.heater_temperature;
	heatrCfg.heatr_dur = bmeSettings.heater_duration;
	if (bme69x_set_heatr_conf(BME69X_FORCED_MODE, &heatrCfg, &bme) != BME69X_OK)
	{
		return false;
	}

	if (bme69x_set_op_mode(BME69X_FORCED_MODE, &bme) != BME69X_OK)
	{
		return false;
	}
	opMode = BME69X_FORCED_MODE;
	return true;
}

static bool configureParallel(void)
{
	if (bme69x_get_conf(&bmeCfg, &bme) != BME69X_OK)
	{
		return false;
	}
	bmeCfg.os_hum = bmeSettings.humidity_oversampling;
	bmeCfg.os_temp = bmeSettings.temperature_oversampling;
	bmeCfg.os_pres = bmeSettings.pressure_oversampling;
	if (bme69x_set_conf(&bmeCfg, &bme) != BME69X_OK)
	{
		return false;
	}

	const uint16_t sharedDur =
		BSEC_TOTAL_HEAT_DUR - (uint16_t)(bme69x_get_meas_dur(BME69X_PARALLEL_MODE, &bmeCfg, &bme) / 1000);

	heatrCfg.enable = BME69X_ENABLE;
	heatrCfg.heatr_temp_prof = bmeSettings.heater_temperature_profile;
	heatrCfg.heatr_dur_prof = bmeSettings.heater_duration_profile;
	heatrCfg.shared_heatr_dur = sharedDur;
	heatrCfg.profile_len = bmeSettings.heater_profile_len;
	if (bme69x_set_heatr_conf(BME69X_PARALLEL_MODE, &heatrCfg, &bme) != BME69X_OK)
	{
		return false;
	}

	if (bme69x_set_op_mode(BME69X_PARALLEL_MODE, &bme) != BME69X_OK)
	{
		return false;
	}
	opMode = BME69X_PARALLEL_MODE;
	return true;
}

// ---------------------------------------------------------------- BSEC outputs -> latest values
static void storeOutputs(const bsec_output_t *out, uint8_t n)
{
	// Start from the current values so outputs missing in this step keep their last value
	Bme690Data d;
	DATA_LOCK();
	d = g_latest;
	DATA_UNLOCK();

	for (uint8_t i = 0; i < n; i++)
	{
		switch (out[i].sensor_id)
		{
		case BSEC_OUTPUT_IAQ:
			d.iaq = out[i].signal;
			d.iaq_acc = out[i].accuracy;
			d.flags |= HAVE_IAQ;
			break;
		case BSEC_OUTPUT_STATIC_IAQ:
			d.static_iaq = out[i].signal;
			break;
		case BSEC_OUTPUT_CO2_EQUIVALENT:
			d.co2_eq = out[i].signal;
			break;
		case BSEC_OUTPUT_SENSOR_HEAT_COMPENSATED_TEMPERATURE:
			d.temp_c = out[i].signal;
			d.flags |= HAVE_TEMP_HUM;
			break;
		case BSEC_OUTPUT_SENSOR_HEAT_COMPENSATED_HUMIDITY:
			d.hum_pct = out[i].signal;
			d.flags |= HAVE_TEMP_HUM;
			break;
		case BSEC_OUTPUT_RAW_PRESSURE:
			d.press_hpa = out[i].signal / 100.0f; // Pa -> hPa
			d.flags |= HAVE_PRESSURE;
			break;
		case BSEC_OUTPUT_RAW_GAS:
			d.gas_ohm = out[i].signal;
			break;
		case BSEC_OUTPUT_STABILIZATION_STATUS:
			d.stab = (uint8_t)out[i].signal;
			break;
		case BSEC_OUTPUT_RUN_IN_STATUS:
			d.runin = (uint8_t)out[i].signal;
			break;
		default:
			break; // raw temperature and humidity are subscribed because BSEC needs them, not stored
		}
	}
	d.ts_ms = millis();

	DATA_LOCK();
	g_latest = d;
	DATA_UNLOCK();

#if BME690_DEBUG > 0
	Serial.print("[BME690] T=");
	Serial.print(d.temp_c, 2);
	Serial.print("C RH=");
	Serial.print(d.hum_pct, 1);
	Serial.print("% P=");
	Serial.print(d.press_hpa, 1);
	Serial.print("hPa gas=");
	Serial.print(d.gas_ohm, 0);
	Serial.print("Ohm IAQ=");
	Serial.print(d.iaq, 1);
	Serial.print("(acc ");
	Serial.print(d.iaq_acc);
	Serial.print(") sIAQ=");
	Serial.print(d.static_iaq, 1);
	Serial.print(" CO2eq=");
	Serial.print(d.co2_eq, 0);
	Serial.print("ppm stab=");
	Serial.print(d.stab);
	Serial.print(" runin=");
	Serial.println(d.runin);
#endif
}

// Feed one BME690 sample to BSEC. Mirrors the input mapping of Bosch's bsec_iot_example.
static bool processSample(int64_t tsNs, const struct bme69x_data &d)
{
	bsec_input_t in[BSEC_MAX_PHYSICAL_SENSOR];
	uint8_t nIn = 0;
	const uint32_t want = bmeSettings.process_data;

	if (BSEC_CHECK_INPUT(want, BSEC_INPUT_HEATSOURCE))
	{
		in[nIn].sensor_id = BSEC_INPUT_HEATSOURCE;
		in[nIn].signal = BME690_TEMP_OFFSET_C;
		in[nIn].time_stamp = tsNs;
		nIn++;
	}
	if (BSEC_CHECK_INPUT(want, BSEC_INPUT_TEMPERATURE))
	{
		in[nIn].sensor_id = BSEC_INPUT_TEMPERATURE;
		in[nIn].signal = d.temperature; // degC (FPU build of the SensorAPI)
		in[nIn].time_stamp = tsNs;
		nIn++;
	}
	if (BSEC_CHECK_INPUT(want, BSEC_INPUT_HUMIDITY))
	{
		in[nIn].sensor_id = BSEC_INPUT_HUMIDITY;
		in[nIn].signal = d.humidity; // %rH
		in[nIn].time_stamp = tsNs;
		nIn++;
	}
	if (BSEC_CHECK_INPUT(want, BSEC_INPUT_PRESSURE))
	{
		in[nIn].sensor_id = BSEC_INPUT_PRESSURE;
		in[nIn].signal = d.pressure; // Pa
		in[nIn].time_stamp = tsNs;
		nIn++;
	}
	if (BSEC_CHECK_INPUT(want, BSEC_INPUT_GASRESISTOR) && (d.status & BME69X_GASM_VALID_MSK))
	{
		in[nIn].sensor_id = BSEC_INPUT_GASRESISTOR;
		in[nIn].signal = d.gas_resistance; // Ohm
		in[nIn].time_stamp = tsNs;
		nIn++;
	}
	if (BSEC_CHECK_INPUT(want, BSEC_INPUT_PROFILE_PART) && (d.status & BME69X_GASM_VALID_MSK))
	{
		in[nIn].sensor_id = BSEC_INPUT_PROFILE_PART;
		in[nIn].signal = (opMode == BME69X_FORCED_MODE) ? 0 : d.gas_index;
		in[nIn].time_stamp = tsNs;
		nIn++;
	}
	if (nIn == 0)
	{
		return true;
	}

	bsec_output_t out[BSEC_NUMBER_OUTPUTS];
	uint8_t nOut = BSEC_NUMBER_OUTPUTS;
	memset(out, 0, sizeof(out));
	const bsec_library_return_t st = bsec_do_steps(bsecInstance, in, nIn, out, &nOut);
	if (st != BSEC_OK)
	{
#if BME690_DEBUG > 0
		Serial.print("[BME690] bsec_do_steps: ");
		Serial.println((int)st);
#endif
		return st > BSEC_OK; // warnings are not fatal
	}
	if (nOut)
	{
		storeOutputs(out, nOut);
	}
	return true;
}

static bool processFetched(int64_t tsNs, struct bme69x_data *data, uint8_t nFields)
{
	for (uint8_t i = 0; i < nFields; i++)
	{
		if ((data[i].status & BME69X_GASM_VALID_MSK) && !processSample(tsNs, data[i]))
		{
			return false;
		}
	}
	return true;
}

/**
 * One scheduling step. Returns the time (ns, same time base as nowNs()) at which it must be
 * called again, or a negative value on a fatal error. The caller sleeps until then, so the CPU is
 * only awake a few times per sample period (once to start the measurement, once to read it).
 */
static int64_t bsecRun(void)
{
	const int64_t now = nowNs();
	struct bme69x_data data[3];
	uint8_t nFields = 0;

	// A forced measurement is under way: sleep until T/P/H + heater are done.
	if (measurementPending)
	{
		if (now < measurementReadyNs)
		{
			return measurementReadyNs;
		}
		const int8_t r = bme69x_get_data(BME69X_FORCED_MODE, data, &nFields, &bme);
		if (r != BME69X_OK || nFields == 0)
		{
			if (r >= BME69X_OK && now < measurementReadyNs + BME690_STATE_RETRY_NS)
			{
				return now + WAKE_RETRY_NS;
			}
			measurementPending = false;
			return -1;
		}
		measurementPending = false;
		return processFetched(now, data, nFields) ? bmeSettings.next_call : -1;
	}

	if (now < bmeSettings.next_call)
	{
		return bmeSettings.next_call;
	}

	const uint8_t prevMode = opMode;
	const bsec_library_return_t st = bsec_sensor_control(bsecInstance, now, &bmeSettings);
	if (st != BSEC_OK)
	{
#if BME690_DEBUG > 0
		Serial.print("[BME690] bsec_sensor_control: ");
		Serial.println((int)st);
#endif
		return st > BSEC_OK ? now + WAKE_RETRY_NS : -1;
	}

	switch (bmeSettings.op_mode)
	{
	case BME69X_FORCED_MODE:
		if (bmeSettings.trigger_measurement)
		{
			if (!configureForced())
			{
				return -1;
			}
			const uint32_t durUs = bme69x_get_meas_dur(BME69X_FORCED_MODE, &bmeCfg, &bme) +
								   1000UL * bmeSettings.heater_duration;
			measurementReadyNs = nowNs() + (int64_t)durUs * 1000;
			measurementPending = true;
			return measurementReadyNs;
		}
		break;
	case BME69X_PARALLEL_MODE:
		if (prevMode != BME69X_PARALLEL_MODE && !configureParallel())
		{
			return -1;
		}
		break;
	case BME69X_SLEEP_MODE:
		if (prevMode != BME69X_SLEEP_MODE)
		{
			bme69x_set_op_mode(BME69X_SLEEP_MODE, &bme);
		}
		opMode = BME69X_SLEEP_MODE;
		break;
	}

	if (bmeSettings.trigger_measurement && bmeSettings.op_mode != BME69X_SLEEP_MODE)
	{
		if (bme69x_get_data(bmeSettings.op_mode, data, &nFields, &bme) == BME69X_OK && nFields)
		{
			return processFetched(now, data, nFields) ? bmeSettings.next_call : -1;
		}
	}
	return bmeSettings.next_call;
}

// ---------------------------------------------------------------- BSEC state (flash)
#if BME690_STATE_SAVE_INTERVAL_H > 0

#define BME690_STATE_SAVE_INTERVAL_MS (BME690_STATE_SAVE_INTERVAL_H * 3600000UL)
#define BME690_STATE_RETRY_MS (10UL * 60UL * 1000UL) // try again after a failed save

/** Identifies what a saved state belongs to. A state is only restored if all of it matches. */
struct __attribute__((packed)) StateHeader
{
	uint16_t magic;		  // 0xB690
	uint8_t format;		  // layout of the saved block, 1
	uint8_t history_days; // BSEC3_HISTORY_DAYS
	uint16_t supply_mv;	  // BSEC3_SUPPLY_MV
	uint16_t period_s;	  // BSEC3_SAMPLE_PERIOD_S
	uint8_t bsec_ver[4];  // BSEC version: major, minor, major_bugfix, minor_bugfix
};

/** Saved block. Fixed size: the flash store returns a block only if the length matches exactly. */
struct __attribute__((packed)) StateBlock
{
	StateHeader hdr;
	uint16_t len; // valid bytes in blob
	uint8_t blob[BSEC_MAX_STATE_BLOB_SIZE];
};

static StateBlock g_stateBlock;	 // used by the BSEC task only
static uint32_t g_stateDueMs = 0; // millis() when the next save is due (compare with wrap-safe subtraction)

static void makeStateHeader(StateHeader &h)
{
	bsec_version_t v;
	bsec_get_version(bsecInstance, &v);
	h.magic = 0xB690;
	h.format = 1;
	h.history_days = BSEC3_HISTORY_DAYS;
	h.supply_mv = BSEC3_SUPPLY_MV;
	h.period_s = BSEC3_SAMPLE_PERIOD_S;
	h.bsec_ver[0] = v.major;
	h.bsec_ver[1] = v.minor;
	h.bsec_ver[2] = v.major_bugfix;
	h.bsec_ver[3] = v.minor_bugfix;
}

/**
 * @brief Restore the BSEC state saved in flash
 * Call after bsec_init() + bsec_set_configuration() and before bsec_update_subscription().
 * @return 1 restored, 0 nothing usable saved, -1 bsec_set_state() failed (instance must be set up again)
 */
static int restoreState(void)
{
	if (!WisBlockLoRaFlash::read(BME690_STATE_KEY, (uint8_t *)&g_stateBlock, sizeof(g_stateBlock)))
	{
		BLOG("no saved BSEC state");
		return 0;
	}
	StateHeader now;
	makeStateHeader(now);
	if (memcmp(&g_stateBlock.hdr, &now, sizeof(now)) != 0)
	{
		BLOG("saved BSEC state belongs to another BSEC version or profile, not used");
		return 0;
	}
	if (g_stateBlock.len == 0 || g_stateBlock.len > BSEC_MAX_STATE_BLOB_SIZE)
	{
		BLOG("saved BSEC state has a bad size, not used");
		return 0;
	}
	const bsec_library_return_t st = bsec_set_state(bsecInstance, g_stateBlock.blob, g_stateBlock.len,
													bsecWork, sizeof(bsecWork));
	if (st != BSEC_OK)
	{
#if BME690_DEBUG > 0
		Serial.print("[BME690] bsec_set_state failed ");
		Serial.println((int)st);
#endif
		WisBlockLoRaFlash::erase(BME690_STATE_KEY); // do not try this blob again
		return -1;
	}
	BLOG("BSEC state restored from flash");
	return 1;
}

/** Get the state from BSEC and write it to flash */
static bool saveState(void)
{
	uint32_t n = 0;
	const bsec_library_return_t st = bsec_get_state(bsecInstance, 0, g_stateBlock.blob, BSEC_MAX_STATE_BLOB_SIZE,
													bsecWork, sizeof(bsecWork), &n);
	if (st != BSEC_OK || n == 0 || n > BSEC_MAX_STATE_BLOB_SIZE)
	{
		BLOG("bsec_get_state failed");
		return false;
	}
	makeStateHeader(g_stateBlock.hdr);
	g_stateBlock.len = (uint16_t)n;
	memset(g_stateBlock.blob + n, 0, BSEC_MAX_STATE_BLOB_SIZE - n); // no stale bytes behind the state
	if (!WisBlockLoRaFlash::write(BME690_STATE_KEY, (const uint8_t *)&g_stateBlock, sizeof(g_stateBlock)))
	{
		BLOG("writing the BSEC state to flash failed");
		return false;
	}
	BLOG("BSEC state saved to flash");
	return true;
}

/** Plan the first save. After a restore the next save is due in one interval, otherwise as soon as possible. */
static void scheduleStateSave(bool restored)
{
	g_stateDueMs = restored ? millis() + BME690_STATE_SAVE_INTERVAL_MS : millis();
}

/** Save the state if it is due and the IAQ accuracy is good enough. Cheap, call after every BSEC step. */
static void maybeSaveState(void)
{
	if ((int32_t)(millis() - g_stateDueMs) < 0)
	{
		return; // not due yet
	}
	uint8_t flags, acc;
	DATA_LOCK();
	flags = g_latest.flags;
	acc = g_latest.iaq_acc;
	DATA_UNLOCK();
	if (!(flags & HAVE_IAQ) || acc < BME690_STATE_MIN_ACCURACY)
	{
		return; // still due, check again after the next BSEC step
	}
	g_stateDueMs = millis() + (saveState() ? BME690_STATE_SAVE_INTERVAL_MS : BME690_STATE_RETRY_MS);
}

#endif // BME690_STATE_SAVE_INTERVAL_H > 0

// ---------------------------------------------------------------- BSEC task
static const bsec_virtual_sensor_t subscribed[] = {
	BSEC_OUTPUT_IAQ,
	BSEC_OUTPUT_STATIC_IAQ,
	BSEC_OUTPUT_CO2_EQUIVALENT,
	BSEC_OUTPUT_RAW_TEMPERATURE,
	BSEC_OUTPUT_RAW_PRESSURE,
	BSEC_OUTPUT_RAW_HUMIDITY,
	BSEC_OUTPUT_RAW_GAS,
	BSEC_OUTPUT_SENSOR_HEAT_COMPENSATED_TEMPERATURE,
	BSEC_OUTPUT_SENSOR_HEAT_COMPENSATED_HUMIDITY,
	BSEC_OUTPUT_STABILIZATION_STATUS,
	BSEC_OUTPUT_RUN_IN_STATUS,
};

/** bsec_init() and the configuration blob. The configuration must be set right after init. */
static bool bsecInitAndConfigure(void)
{
	bsec_library_return_t st = bsec_init(bsecInstance);
	if (st != BSEC_OK)
	{
		BLOG("bsec_init failed");
		return false;
	}
	st = bsec_set_configuration(bsecInstance, bsec3_profile_data, sizeof(bsec3_profile_data),
								bsecWork, sizeof(bsecWork));
	if (st != BSEC_OK)
	{
#if BME690_DEBUG > 0
		Serial.print("[BME690] bsec_set_configuration ");
		Serial.print((int)st);
		Serial.println(": SDK headers, profile and binary must be the same release");
#endif
		return false;
	}
	return true;
}

/** Initialize BME690 and BSEC3 (also used to start over after repeated errors) */
static bool bme690Start(void)
{
	// Forget old values, they must not be sent while the sensor is not running
	DATA_LOCK();
	g_latest = Bme690Data();
	DATA_UNLOCK();

	measurementPending = false;
	opMode = BME69X_SLEEP_MODE;
	memset(&bmeSettings, 0, sizeof(bmeSettings));

	i2cAddr = findBme(BME690_I2C_ADDR);
	if (!i2cAddr)
	{
		BLOG("no BME690 at 0x76/0x77");
		return false;
	}

	memset(&bme, 0, sizeof(bme));
	bme.intf = BME69X_I2C_INTF;
	bme.read = i2cRead;
	bme.write = i2cWrite;
	bme.delay_us = delayUs;
	bme.intf_ptr = NULL;
	bme.amb_temp = 25;
	const int8_t r = bme69x_init(&bme);
	if (r != BME69X_OK)
	{
#if BME690_DEBUG > 0
		Serial.print("[BME690] bme69x_init error ");
		Serial.println((int)r);
#endif
		return false;
	}

	if (bsec_get_instance_size() > sizeof(bsecInstance))
	{
		BLOG("BSEC instance buffer too small");
		return false;
	}
	if (!bsecInitAndConfigure())
	{
		return false;
	}

#if BME690_DEBUG > 0
	bsec_version_t v;
	bsec_get_version(bsecInstance, &v);
	Serial.print("[BME690] BSEC ");
	Serial.print(v.major);
	Serial.print('.');
	Serial.print(v.minor);
	Serial.print('.');
	Serial.print(v.major_bugfix);
	Serial.print('.');
	Serial.println(v.minor_bugfix);
#endif

#if BME690_STATE_SAVE_INTERVAL_H > 0
	// The state must be set after the configuration and before subscribing
	const int restored = restoreState();
	if (restored < 0 && !bsecInitAndConfigure()) // failed state restore: start from a clean instance
	{
		return false;
	}
	scheduleStateSave(restored > 0);
#endif

	bsec_sensor_configuration_t req[BSEC_NUMBER_OUTPUTS], phys[BSEC_MAX_PHYSICAL_SENSOR];
	uint8_t nPhys = BSEC_MAX_PHYSICAL_SENSOR;
	const uint8_t nReq = sizeof(subscribed) / sizeof(subscribed[0]);
	for (uint8_t i = 0; i < nReq; i++)
	{
		req[i].sensor_id = subscribed[i];
		req[i].sample_rate = BSEC3_PROFILE_SAMPLE_RATE;
	}
	const bsec_library_return_t st = bsec_update_subscription(bsecInstance, req, nReq, phys, &nPhys);
	if (st != BSEC_OK)
	{
		BLOG("bsec_update_subscription failed");
		return false;
	}

	BLOG("sensor and BSEC started");
	return true;
}

static void bsecTask(void *)
{
	for (;;)
	{
		// (Re)start. If the sensor is missing, try again later instead of blocking anything.
		while (!bme690Start())
		{
			delay(BME690_RETRY_INIT_S * 1000UL);
		}

		uint8_t errors = 0;
		for (;;)
		{
			const int64_t wake = bsecRun();
			if (wake < 0)
			{
				BLOG("bsecRun error");
				if (++errors >= BME690_MAX_ERRORS)
				{
					BLOG("too many errors, starting over");
					break; // back to bme690Start()
				}
				delay(1000);
				continue;
			}
			errors = 0;

#if BME690_STATE_SAVE_INTERVAL_H > 0
			if (!measurementPending) // a flash write takes some time, do not delay a finished measurement
			{
				maybeSaveState();
			}
#endif

#if BME690_DEBUG > 0
			static uint32_t last_report = 0;
			if (millis() - last_report > 60000)
			{
				last_report = millis();
				Serial.print("[BME690] stack minimum free: ");
				Serial.print((uint32_t)uxTaskGetStackHighWaterMark(NULL) * BME690_STACK_UNIT); // words or bytes -> bytes
				Serial.print(" of ");
				Serial.print((uint32_t)BME690_TASK_STACK_BYTES);
				Serial.println(" bytes");
			}
#endif
			// Sleep until BSEC needs us again. With FreeRTOS tickless idle the nRF52840 goes to
			// low power here. Do not poll every few ms.
			sleepMs((wake - nowNs() + INT64_C(999999)) / INT64_C(1000000));
		}
	}
}

// ---------------------------------------------------------------- interface used by main.cpp
/** Flag if the IAQ sensor task was started */
bool has_rak12070 = false;

/**
 * @brief Start the BME690 / BSEC3 background task
 *
 * Call from setup() after i2cGateInit() and Wire.begin(). Returns immediately, the sensor is
 * initialized inside the task. Until it delivers values read_rak12070() adds nothing to the payload.
 *
 * @return true if the task was created
 */
bool init_rak12070(void)
{
#ifdef WB_IO2
	// WisBlock sensor slots are supplied by 3V3_S, which is switched by WB_IO2
	pinMode(WB_IO2, OUTPUT);
	digitalWrite(WB_IO2, HIGH);
	delay(300);
#endif

	if (xTaskCreate(bsecTask, "bme690", BME690_TASK_STACK_BYTES / BME690_STACK_UNIT, NULL, BME690_TASK_PRIO, NULL) != pdPASS)
	{
		MYLOG("IAQ", "Could not create BME690 task");
		return false;
	}
	return true;
}

/**
 * @brief Add the latest BME690 values to the Cayenne LPP payload (g_solution_data)
 *
 *     LPP_CHANNEL_HUMID_2, LPP_CHANNEL_TEMP_2, LPP_CHANNEL_PRESS_2, LPP_CHANNEL_VOC (IAQ 0..500)
 *
 * Called from loop() on the STATUS event. Only copies the last values the background task stored,
 * no I2C access, so it is fast and cannot collide with the sensor task.
 */
void read_rak12070(void)
{
	Bme690Data d;
	DATA_LOCK();
	d = g_latest;
	DATA_UNLOCK();

	if (d.flags == 0)
	{
		MYLOG("IAQ", "BME690: no values yet");
		return;
	}
	const uint32_t age = millis() - d.ts_ms;
	if (age > BME690_MAX_AGE_MS)
	{
		MYLOG("IAQ", "BME690: values are %lu ms old, not sent", (unsigned long)age);
		return;
	}

	if (d.flags & HAVE_TEMP_HUM)
	{
		g_solution_data.addRelativeHumidity(LPP_CHANNEL_HUMID_2, d.hum_pct);
		g_solution_data.addTemperature(LPP_CHANNEL_TEMP_2, d.temp_c);
	}
	if (d.flags & HAVE_PRESSURE)
	{
		g_solution_data.addBarometricPressure(LPP_CHANNEL_PRESS_2, d.press_hpa);
	}
	if ((d.flags & HAVE_IAQ) && d.iaq_acc >= BME690_MIN_IAQ_ACCURACY)
	{
		g_solution_data.addVoc_index(LPP_CHANNEL_VOC, (uint32_t)(d.iaq + 0.5f));
	}

	g_solution_data.addDigitalInput(LPP_DIGITAL_INPUT, (unsigned)d.iaq_acc);

	// No float printf on nRF52 (newlib-nano): scale to integers
	MYLOG("IAQ", "T %d.%02d C, RH %d %%, P %d hPa, IAQ %d (acc %u), age %lu ms",
		  (int)d.temp_c, (int)(fabsf(d.temp_c) * 100) % 100, (int)d.hum_pct, (int)d.press_hpa,
		  (int)(d.iaq + 0.5f), (unsigned)d.iaq_acc, (unsigned long)age);
}
