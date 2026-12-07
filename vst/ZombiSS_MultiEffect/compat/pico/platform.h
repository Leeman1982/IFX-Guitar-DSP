#pragma once
/* The Pico macro chooses SRAM placement. It does not change the function. */
#define __not_in_flash_func(name) name
