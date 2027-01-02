#ifndef CL_BOARD_CONFIG_H
#define CL_BOARD_CONFIG_H
/* 80s Clean Factory pins on the WeAct STM32F405RGT6 (audio pins: ../bsp/audio).
 * Same wiring as the Chorus Factory, plus a tap-tempo switch and the CONFIRM and BACK
 * buttons of the 9-pin OLED/encoder module (CON SDA SCL PSH TRA TRB BAK GND VCC).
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
#define PIN_FOOT          PC(3)     /* to GND: tap = bypass, hold = next preset  */
#define PIN_TAP           PC(4)     /* to GND: tap tempo                         */
#define PIN_CONFIRM       PC(5)     /* CON on the OLED/encoder module, to GND     */
#define PIN_BACK          PB(1)     /* BAK on the OLED/encoder module, to GND     */
#define PIN_STATUS_LED    PA(8)     /* high = effect on, through ~1k to GND      */
#endif
