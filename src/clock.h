#pragma once
#include <TFT_eSPI.h>
#include "touch.h"

void clockInit(TFT_eSPI &screen);
void clockEnter(bool night);       // Call after clearing the screen.
void updateClock(bool night);      // Call from each loop().
bool handleClockGesture(Point startPoint, Point endPoint, uint32_t duration);
