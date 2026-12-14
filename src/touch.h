#pragma once
#include <Arduino.h>

struct Point { int x; int y; };

bool readTouch(Point &p);   // True while the screen is being touched.
bool readRawTouch(int &x, int &y);
void mapRawTouchToScreen(int x, int y, Point &p);
