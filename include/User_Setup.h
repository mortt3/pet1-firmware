// TFT_eSPI: Whadda WPSH412 (ILI9341, paralelo 8 bits) + ESP32-WROOM-32D
#define ILI9341_DRIVER
#define TFT_PARALLEL_8_BIT

#define TFT_CS   33   // LCD_CS (also touch Y+, ADC1).
#define TFT_DC   32   // LCD_RS (also touch X-, ADC1).
#define TFT_WR   25
#define TFT_RD   26
#define TFT_RST  27

#define TFT_D0    4   // Also touch X+.
#define TFT_D1   16   // Also touch Y-.
#define TFT_D2   17
#define TFT_D3   18
#define TFT_D4   19
#define TFT_D5   21
#define TFT_D6   22
#define TFT_D7   23

#define LOAD_GLCD
#define LOAD_FONT2
#define LOAD_FONT4    // Medium text (date).
#define LOAD_FONT7    // Seven-segment-style digits (time).
