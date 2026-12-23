/**
 * @file callbacks.h
 * @author Bernd Giesecke (bernd@giesecke.tk)
 * @brief Definitions for callbacks
 * @version 0.1
 * @date 2026-10-13
 * 
 * @copyright Copyright (c) 2026
 * 
 */
#include <Arduino.h>

#ifdef ARDUINO_ARCH_RP2040
#include <FreeRTOS.h>
#include <semphr.h>
#include <timers.h>
#include <task.h>
#endif

void periodic_wakeup(TimerHandle_t unused);
void onUnhandledLine(const char *line);
uint8_t onDeviceStatus(void);
void onJoined(void);
void onJoinFailed(void);
void onTxDone(const WisBlockTxResult &result);
void onRxDone(const WisBlockRxResult &result);
void onTimeAnswer(bool success, const WisBlockTimeAnswer &t);
void onLinkCheck(bool success, const WisBlockLinkCheckResult &r);
