#ifndef BOARD_H_
#define BOARD_H_
/* TinyUF2 board file for the WeAct STM32F405RGT6 core board.
 * 8 MHz crystal, LED on PB2 (active high), USB-C on PA11/PA12. */

#define LED_PORT              GPIOB
#define LED_PIN               GPIO_PIN_2
#define LED_STATE_ON          1

#define BOARD_FLASH_SIZE      (1024 * 1024)

/* Do not depend on USB power being wired to PA9. */
#define USB_NO_VBUS_PIN

/* Leave the option bytes alone.  With protection on, the ROM bootloader (B0 + NR)
 * could no longer rewrite sectors 0-1, and that is the way back if anything breaks. */
#define TINYUF2_PROTECT_BOOTLOADER  0

/* pid.codes' shared test ID: fine for your own board, not for selling one. */
#define USB_VID               0x1209
#define USB_PID               0x0001
#define USB_MANUFACTURER      "WeAct"
#define USB_PRODUCT           "STM32F405 pedal"

#define UF2_PRODUCT_NAME      "WeAct STM32F405 pedal"
#define UF2_BOARD_ID          "STM32F405-WeAct-v1"
#define UF2_VOLUME_LABEL      "PEDAL"
#define UF2_INDEX_URL         "https://github.com/Leeman1982/IFX-Guitar-DSP"

static inline void clock_init(void) {
  RCC_ClkInitTypeDef clk = { 0 };
  RCC_OscInitTypeDef osc = { 0 };

  __HAL_RCC_PWR_CLK_ENABLE();
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);

  /* 8 MHz / 8 * 336 / 2 = 168 MHz, and / 7 = 48 MHz for USB */
  osc.OscillatorType = RCC_OSCILLATORTYPE_HSE;
  osc.HSEState       = RCC_HSE_ON;
  osc.PLL.PLLState   = RCC_PLL_ON;
  osc.PLL.PLLSource  = RCC_PLLSOURCE_HSE;
  osc.PLL.PLLM       = HSE_VALUE / 1000000;
  osc.PLL.PLLN       = 336;
  osc.PLL.PLLP       = RCC_PLLP_DIV2;
  osc.PLL.PLLQ       = 7;
  HAL_RCC_OscConfig(&osc);

  clk.ClockType      = RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
  clk.SYSCLKSource   = RCC_SYSCLKSOURCE_PLLCLK;
  clk.AHBCLKDivider  = RCC_SYSCLK_DIV1;
  clk.APB1CLKDivider = RCC_HCLK_DIV4;
  clk.APB2CLKDivider = RCC_HCLK_DIV2;
  HAL_RCC_ClockConfig(&clk, FLASH_LATENCY_5);
}

#endif
