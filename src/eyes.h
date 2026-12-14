#pragma once
#include <TFT_eSPI.h>

enum Mood { NORMAL, HAPPY, IN_LOVE, ANGRY, SLEEPY, ASLEEP, YAWNING, TONGUE_OUT, BORED, AFFECTION, SURPRISED, TEASING, LAUGHING, KISSING, LICKING };

void eyesInit(TFT_eSPI &screen);
void eyesEnter();              // Call after clearing the screen when entering eye mode.
void setMood(Mood mood);       // Close, switch moods, then reopen.
void lookAt(int x, int y);     // Look toward a point on the screen.
void readBook(uint32_t duration);
void playBall(uint32_t duration);
void showHearts(uint32_t duration);
void eat(uint32_t duration);
void drinkCoffee(uint32_t duration);
// Local animations only; these are not sent to the other pet.
void wink();                          // Wink one eye.
void lookAround(uint32_t duration);
void followFly(uint32_t duration);         // Track a fly with the eyes.
void playMusic(uint32_t duration);         // Sway the eyes with musical notes.
void think(uint32_t duration);             // Show "..." followed by a light bulb.
void rollEyes(uint32_t duration);          // Roll the eyes.
void crossEyes(uint32_t duration);         // Cross the eyes and stick out the tongue.
void showDizziness(uint32_t duration);     // Show spiral eyes and a wavy mouth.
void updateEyes();                         // Call from each loop().
bool isEyeAnimationActive();