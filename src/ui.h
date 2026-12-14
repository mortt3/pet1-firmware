#pragma once
#include <TFT_eSPI.h>

void drawModeIcon(TFT_eSPI &t, bool clockMode);               // Top-left icon (switches modes).
void drawNightIcon(TFT_eSPI &t, bool night);                 // Top-right icon (night mode).
void drawNetworkStatus(TFT_eSPI &t, bool wifiConnected, bool mqttConnected);        // Connection bars.
void drawOtaProgress(TFT_eSPI &t, int percent);                     // Update screen.
void resetOtaProgress();
