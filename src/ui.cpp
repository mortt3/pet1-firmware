#include "ui.h"

static int lastOtaPercent = -1;

void drawModeIcon(TFT_eSPI &t, bool clockMode) {
  t.fillRect(4, 4, 34, 34, TFT_BLACK);
  uint16_t c = t.color565(90, 170, 220);
  if (!clockMode) {                       // Clock icon: tap to open the clock.
    t.drawCircle(20, 20, 11, c);
    t.drawCircle(20, 20, 10, c);
    t.drawLine(20, 20, 20, 12, c);
    t.drawLine(20, 20, 26, 23, c);
  } else {                              // Eyes icon: tap to return to the pet.
    t.fillSmoothRoundRect(6, 11, 12, 18, 5, c, TFT_BLACK);
    t.fillSmoothRoundRect(22, 11, 12, 18, 5, c, TFT_BLACK);
    t.fillCircle(13, 21, 3, TFT_BLACK);
    t.fillCircle(29, 21, 3, TFT_BLACK);
  }
}

void drawNightIcon(TFT_eSPI &t, bool night) {
  t.fillRect(286, 6, 28, 28, TFT_BLACK);
  uint16_t c = night ? t.color565(170, 185, 215) : t.color565(60, 60, 90);
  t.fillCircle(300, 20, 11, c);
  t.fillCircle(306, 15, 10, TFT_BLACK);
}

void drawNetworkStatus(TFT_eSPI &t, bool wifiConnected, bool mqttConnected) {
  t.fillRect(264, 8, 20, 24, TFT_BLACK);
  uint16_t c = !wifiConnected ? t.color565(60, 60, 70)
             : mqttConnected  ? t.color565(60, 210, 110)
                     : t.color565(240, 170, 40);      // Wi-Fi connected without MQTT.
  for (int i = 0; i < 3; i++) {
    int h = 4 + i * 4;
    t.fillRect(266 + i * 6, 28 - h, 4, h, c);
  }
}

void resetOtaProgress() { lastOtaPercent = -1; }

void drawOtaProgress(TFT_eSPI &t, int percent) {
  if (percent == lastOtaPercent) return;
  if (lastOtaPercent < 0) {
    t.fillScreen(TFT_BLACK);
    t.setTextDatum(MC_DATUM);
    t.setTextPadding(0);
    t.setTextSize(1);
    t.setTextColor(TFT_WHITE, TFT_BLACK);
    t.drawString("Actualizando...", 160, 90, 4);
    t.setTextColor(t.color565(140, 150, 180), TFT_BLACK);
    t.drawString("No lo apagues", 160, 125, 2);
    t.drawRoundRect(40, 160, 240, 18, 6, t.color565(80, 90, 120));
  }
  lastOtaPercent = percent;
  int w = constrain(percent, 0, 100) * 236 / 100;
  t.fillRoundRect(42, 162, w, 14, 5, t.color565(0, 200, 255));
}