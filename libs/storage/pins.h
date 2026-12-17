#ifndef EUZEBIA3D_PINS_H
#define EUZEBIA3D_PINS_H

#if defined(EUZEBIA3D_PICO_DISPLAY_ST7789) &&                            \
    defined(EUZEBIA3D_PICO_DISPLAY_DVI)
#error "Only one Pico display pin configuration can be selected"
#elif defined(EUZEBIA3D_PICO_DISPLAY_ST7789)

// ST7789 display
#define LCD_SDA_PIN 6
#define LCD_SCL_PIN 7
#define LCD_DC_PIN 8
#define LCD_CS_PIN 9
#define LCD_CLK_PIN 10
#define LCD_MOSI_PIN 11
#define LCD_MISO_PIN 12
#define LCD_BL_PIN 13
#define LCD_RST_PIN 15
#define TP_CS_PIN 16
#define TP_IRQ_PIN 17

#define SD_CLK_PIN 18
#define SD_MOSI_PIN 19
#define SD_MISO_PIN 20
#define SD_CS_PIN 21

#elif defined(EUZEBIA3D_PICO_DISPLAY_DVI)

/* DVI breakout over HSTX.
 *
 * Breakout order             Pico 2 connection
 *   TXC-                     GP15
 *   TXC+                     GP14
 *   GND                      GND
 *   TX0-                     GP13
 *   TX0+                     GP12
 *   GND                      GND
 *   TX1-                     GP19
 *   TX1+                     GP18
 *   GND                      GND
 *   TX2-                     GP17
 *   TX2+                     GP16
 *
 * This wiring follows the selected HSTX lane mapping and intentionally differs
 * from the physical pin order on the breakout.
 */
#define DVI_HSTX_FIRST_PIN 12
#define DVI_HSTX_LAST_PIN 19
#define DVI_TX0_POS_PIN 12
#define DVI_TX0_NEG_PIN 13
#define DVI_TXC_POS_PIN 14
#define DVI_TXC_NEG_PIN 15
#define DVI_TX2_POS_PIN 16
#define DVI_TX2_NEG_PIN 17
#define DVI_TX1_POS_PIN 18
#define DVI_TX1_NEG_PIN 19

/* GPIO 18 and 19 belong to HSTX in this configuration, so SD uses SPI0's
 * alternate GPIO 2-4 mapping and a dedicated chip-select on GPIO 5. */
#define SD_CLK_PIN 2
#define SD_MOSI_PIN 3
#define SD_MISO_PIN 4
#define SD_CS_PIN 5

#if (SD_CLK_PIN >= DVI_HSTX_FIRST_PIN && SD_CLK_PIN <= DVI_HSTX_LAST_PIN) || \
    (SD_MOSI_PIN >= DVI_HSTX_FIRST_PIN &&                              \
     SD_MOSI_PIN <= DVI_HSTX_LAST_PIN) ||                              \
    (SD_MISO_PIN >= DVI_HSTX_FIRST_PIN &&                              \
     SD_MISO_PIN <= DVI_HSTX_LAST_PIN) ||                              \
    (SD_CS_PIN >= DVI_HSTX_FIRST_PIN && SD_CS_PIN <= DVI_HSTX_LAST_PIN)
#error "The DVI SD pin configuration overlaps the RP2350 HSTX pins"
#endif

#else
#error "Select EUZEBIA3D_PICO_DISPLAY_ST7789 or EUZEBIA3D_PICO_DISPLAY_DVI"
#endif

/* Pins shared by both Pico display configurations. */

#define LED_PIN 25
#define PICO_AUDIO_DATA_PIN 26
#define PICO_AUDIO_CLOCK_PIN 27

#endif
