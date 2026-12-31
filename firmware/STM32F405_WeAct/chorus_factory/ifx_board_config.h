#ifndef CF_BOARD_CONFIG_H
#define CF_BOARD_CONFIG_H
/* Chorus Factory pins on the WeAct STM32F405RGT6 (audio pins: ../bsp/audio).
 * Also read by ../../ZombiSS_MultiEffect/config.h for the shared OLED driver. */
#include "board.h"

#define OLED_SDA_PIN      PB(7)
#define OLED_SCL_PIN      PB(6)
#define OLED_I2C_ADDR     0x3C
#define OLED_I2C_FREQ     400000

#define PIN_DAC_UNMUTE    PC(7)     /* PCM5102 XSMT                              */
#define PIN_ENC_A         PC(0)
#define PIN_ENC_B         PC(1)
#define PIN_ENC_PUSH      PC(2)     /* to GND                                    */
#define PIN_FOOT          PC(3)     /* to GND: tap = bypass, hold = next model   */
#define PIN_STATUS_LED    PA(8)     /* high = effect on, through ~1k to GND      */

/* Optional pots on PA0..PA3 = Rate, Depth, Effect, Level (3V3 - wiper - GND).
 * Off by default: unconnected analog pins float and would move the settings. */
#ifndef CF_POTS
#define CF_POTS 0
#endif
#endif
