#include <TFT_eSPI.h>
#include "touch.h"
#include "config.h"

// Touch input shares four pins with the display.
static const int XP = TFT_D0, YM = TFT_D1, YP = TFT_CS, XM = TFT_DC;

static int readAxis(int highPin, int lowPin, int sensorPin, int floatingPin) {
  pinMode(floatingPin, INPUT);
  pinMode(sensorPin, INPUT);
  pinMode(highPin, OUTPUT); digitalWrite(highPin, HIGH);
  pinMode(lowPin, OUTPUT); digitalWrite(lowPin, LOW);
  delayMicroseconds(50);
  int v[5];
  for (int i = 0; i < 5; i++) v[i] = analogRead(sensorPin);
  for (int i = 1; i < 5; i++)            // Median of five readings to reduce noise.
    for (int j = i; j > 0 && v[j] < v[j - 1]; j--) { int t = v[j]; v[j] = v[j - 1]; v[j - 1] = t; }
  return v[2];
}

static int readPressure() {
  pinMode(XP, OUTPUT); digitalWrite(XP, LOW);
  pinMode(YM, OUTPUT); digitalWrite(YM, HIGH);
  pinMode(XM, INPUT);
  pinMode(YP, INPUT);
  delayMicroseconds(50);
  int z1 = analogRead(XM);
  int z2 = analogRead(YP);
  return 4095 - (z2 - z1);
}

// Restore the display pins.
static void restoreDisplayPins() {
  const int pins[] = {XP, YM, YP, XM};
  for (int pin : pins) { pinMode(pin, OUTPUT); digitalWrite(pin, HIGH); }
}

bool readRawTouch(int &rx, int &ry) {
  int z = readPressure();
  if (z < MIN_PRESSURE) { restoreDisplayPins(); return false; }
  rx = readAxis(XP, XM, YP, YM);
  ry = readAxis(YP, YM, XM, XP);
  int z2 = readPressure();                // Discard readings taken as the finger lifts.
  restoreDisplayPins();
  return z2 >= MIN_PRESSURE;
}

void mapRawTouchToScreen(int rx, int ry, Point &p) {
  // In landscape mode, the panel Y axis is the display's long axis.
  int x = map(ry, RAW_Y_MIN, RAW_Y_MAX, 0, 319);
  int y = map(rx, RAW_X_MIN, RAW_X_MAX, 0, 239);
  if (SCREEN_ROTATION == 3) { x = 319 - x; y = 239 - y; }
  if (INVERT_X) x = 319 - x;
  if (INVERT_Y) y = 239 - y;
  p.x = constrain(x, 0, 319);
  p.y = constrain(y, 0, 239);
}

bool readTouch(Point &p) {
  int rx, ry;
  if (!readRawTouch(rx, ry)) return false;
  mapRawTouchToScreen(rx, ry, p);
#if TOUCH_DEBUG
  Serial.printf("raw X=%d Y=%d -> pantalla %d,%d\n", rx, ry, p.x, p.y);
#endif
  return true;
}
