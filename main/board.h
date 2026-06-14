#ifndef BOARD_H
#define BOARD_H

/*
 * Pin map for the Arduino Nano ESP32 (u-blox NORA-W106 / ESP32-S3).
 *
 * Arduino label -> ESP32-S3 GPIO, per the official Nano ESP32 pinout. Every
 * peripheral assignment lives here so wiring changes touch exactly one file.
 *
 * !!! VERIFY against the actual harness + the ASX00061 carrier wiring before
 *     first power-on. The values below are the documented defaults.
 *
 * ADC note: with WiFi enabled, only ADC1 (GPIO1..GPIO10) is usable. The two
 * analog inputs therefore sit on A0/A1 (GPIO1/GPIO2). A4/A5 (GPIO11/12) are
 * ADC2 and are used for I2C instead, which is fine.
 */

/* --- Onboard RGB status LED (active-low, common-anode to 3V3) ----------- */
/* GPIO0 doubles as the B1/boot strapping pin but is only sampled at reset, so
 * driving it as the green channel after boot is safe (Arduino does the same). */
#define BOARD_LED_GREEN_GPIO       0     /* GPIO0  */
#define BOARD_LED_BLUE_GPIO        45    /* GPIO45 */
#define BOARD_LED_RED_GPIO         46    /* GPIO46 */
#define BOARD_LED_ACTIVE_LOW       1     /* drive LOW = LED on */

/* --- Heater MOSFET gate: LEDC PWM, 1 kHz ------------------------------- */
#define BOARD_HEATER_GPIO          5     /* D2  -> GPIO5  */

/* --- DS18B20 1-Wire buses (one device each, separate buses) ------------ */
/* D4 is taken by the carrier's microSD CS (see below), so the MOSFET probe
 * moves to D5. */
#define BOARD_DS18B20_TANK_GPIO    6     /* D3  -> GPIO6  (tank probe)   */
#define BOARD_DS18B20_MOSFET_GPIO  8     /* D5  -> GPIO8  (MOSFET probe) */

/* --- I2C for SD2405 RTC (DFR0469) -------------------------------------- */
#define BOARD_I2C_SDA_GPIO         11    /* A4  -> GPIO11 */
#define BOARD_I2C_SCL_GPIO         12    /* A5  -> GPIO12 */
#define BOARD_I2C_FREQ_HZ          100000

/* --- ADC1 oneshot inputs ---------------------------------------------- */
#define BOARD_ADC_CURRENT_CHANNEL  ADC_CHANNEL_0   /* A0 -> GPIO1, HLSR 50-P out */
#define BOARD_ADC_VBAT_CHANNEL     ADC_CHANNEL_1   /* A1 -> GPIO2, 12 V divider  */

/* --- microSD over SPI (ASX00061 Nano Connector Carrier) ---------------- */
#define BOARD_SD_MOSI_GPIO         38    /* D11 -> GPIO38 (COPI) */
#define BOARD_SD_MISO_GPIO         47    /* D12 -> GPIO47 (CIPO) */
#define BOARD_SD_SCLK_GPIO         48    /* D13 -> GPIO48 (SCK)  */
#define BOARD_SD_CS_GPIO           7     /* D4  -> GPIO7  (CS, carrier default; solder-jumper selectable) */

#endif /* BOARD_H */
