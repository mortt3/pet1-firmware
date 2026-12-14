#include <Arduino.h>
#include <TFT_eSPI.h>
#include <Preferences.h>
#include <strings.h>
#include "config.h"
#include "touch.h"
#include "eyes.h"
#include "clock.h"
#include "ui.h"
#include "net.h"

TFT_eSPI tft;

enum DisplayMode : uint8_t { MODE_EYES, MODE_CLOCK };
enum SleepPhase : int { PHASE_DAY, PHASE_SLEEPY, PHASE_NIGHT };

static DisplayMode displayMode = MODE_EYES;
static bool nightMode, napActive, touching, otaScreenDrawn;
static int currentPhase = -1;                       // -1 = unknown (time unavailable).
// Schedule windows (minutes after midnight) and today's randomly selected times.
static int sleepWindowStart = SLEEP_WINDOW_START, sleepWindowEnd = SLEEP_WINDOW_END;
static int wakeWindowStart = WAKE_WINDOW_START, wakeWindowEnd = WAKE_WINDOW_END;
static int sleepMinute, wakeMinute;
static int napPlanDay = -1, napStartMinute;
static int lastMealRoutineDay = -1, lastCoffeeRoutineDay = -1;
static uint16_t napDurationMinutes;
static bool napPlanned;
static uint32_t napEndsAt;
#if ANIMATION_DEMO
static uint8_t demoStep;
static uint32_t nextDemoAt;
#endif

static int randomMinuteInRange(int ini, int end) {
  int span = (end - ini + 1440) % 1440;
  return (ini + (int)random(span + 1)) % 1440;
}
static void formatTime(int m, char *out) { sprintf(out, "%02d:%02d", m / 60, m % 60); }
static uint32_t touchStartedAt, lastTouchAt, reactionEndsAt, lastTouch, lastInteraction;
static int consecutiveTouches;
static bool returnToClock;                       // Return to the clock after a remote command.
static uint32_t returnToClockAt;
static Point startPoint, last;

// Background mood based on the time and sleep state.
static Mood baseMood() {
  return nightMode ? ASLEEP : (currentPhase == PHASE_SLEEPY ? SLEEPY : NORMAL);
}

static Mood wakeUpMood() {
  switch (random(4)) {
    case 0: return HAPPY;
    case 1: return ANGRY;
    case 2: return YAWNING;
    default: return TONGUE_OUT;
  }
}

// Display
static void drawFrame() {
  drawNightIcon(tft, nightMode);
}

static void enterMode() {
  tft.fillScreen(TFT_BLACK);
  drawFrame();
  if (displayMode == MODE_EYES) { eyesEnter(); setMood(baseMood()); }
  else clockEnter(nightMode);
}

static void setDisplayMode(DisplayMode m) {
  if (m == displayMode) return;
  DisplayMode previous = displayMode;
  returnToClock = false;
  for (int x = 0; x < 320; x += 40) { tft.fillRect(x, 0, 40, 240, TFT_BLACK); delay(5); }   // Wipe transition.
  displayMode = m;
  reactionEndsAt = 0;
  enterMode();
#if ANIMATION_DEMO
  if (m == MODE_EYES) {
    demoStep = 0;
    nextDemoAt = millis() + 1200;
  }
#else
  if (previous == MODE_CLOCK && m == MODE_EYES && !nightMode && random(100) < 40) {
    if (random(100) < 65) readBook(2500);
    else playBall(7000);
  }
#endif
  Preferences p; p.begin("mascota", false); p.putUChar("modo", m); p.end();
}

static void setNightMode(bool n, bool isNap = false) {
  nightMode = n;
  napActive = n && isNap;
  reactionEndsAt = 0;
  drawNightIcon(tft, n);
  if (displayMode == MODE_EYES) setMood(baseMood());
}

static void react(Mood a, uint32_t ms = 3000) {
  setMood(a);
  reactionEndsAt = millis() + ms;
}

// Autonomous behavior
static bool isMinuteInRange(int m, int ini, int end) {
  return ini <= end ? (m >= ini && m < end) : (m >= ini || m < end);
}

static void runAutonomousBehavior(uint32_t now) {
#if ANIMATION_DEMO
  if (displayMode != MODE_EYES || (int32_t)(now - nextDemoAt) < 0) return;
  reactionEndsAt = 0;
  switch (demoStep) {
    case 0:
      setNightMode(false);
      setMood(NORMAL);
      nextDemoAt = now + 1800;
      break;
    case 1:
      setMood(HAPPY);
      nextDemoAt = now + 1800;
      break;
    case 2:
      setMood(IN_LOVE);
      nextDemoAt = now + 1800;
      break;
    case 3:
      setMood(ANGRY);
      nextDemoAt = now + 1800;
      break;
    case 4:
      setMood(YAWNING);
      nextDemoAt = now + 2500;
      break;
    case 5:
      setMood(TONGUE_OUT);
      nextDemoAt = now + 2200;
      break;
    case 6:
      setMood(BORED);
      nextDemoAt = now + 2200;
      break;
    case 7:
      setMood(NORMAL);
      playBall(3500);
      nextDemoAt = now + 3500;
      break;
    case 8:
      setMood(NORMAL);
      readBook(2500);
      nextDemoAt = now + 2500;
      break;
    case 9:
      setNightMode(true, true);
      nextDemoAt = now + 2200;
      break;
    case 10: {
      setNightMode(false);
      Mood wakeMood = wakeUpMood();
      setMood(wakeMood);
      nextDemoAt = now + (wakeMood == YAWNING ? 2500 : 1800);
      break;
    }
    default:
      setMood(NORMAL);
      nextDemoAt = now + 1200;
      break;
  }
  demoStep = (demoStep + 1) % 11;
#elif AUTONOMOUS_LIFE
  static uint32_t tCheck, tIdle = 30000, nextMicroAnimationAt = 20000, nextSceneAt = 60000;

  if (now - tCheck >= 1000) {
    tCheck = now;
    struct tm tm;
    if (getLocalTime(tm)) {
      int m = tm.tm_hour * 60 + tm.tm_min;
      int f = isMinuteInRange(m, sleepMinute, wakeMinute) ? PHASE_NIGHT
            : isMinuteInRange(m, (sleepMinute + 1440 - SLEEPY_LEAD_MINUTES) % 1440, sleepMinute) ? PHASE_SLEEPY
            : PHASE_DAY;
      if (f != currentPhase) {
        int prev = currentPhase;
        currentPhase = f;
        if (f == PHASE_SLEEPY && prev != PHASE_SLEEPY && !nightMode &&
            displayMode == MODE_EYES && random(100) < 65)
          react(YAWNING, 2400);
        if (f == PHASE_NIGHT) {
          setNightMode(true);
          if (prev >= 0) {                                    // Just fell asleep: select a wake-up time.
            wakeMinute = randomMinuteInRange(wakeWindowStart, wakeWindowEnd);
            char h[8], b[48]; formatTime(wakeMinute, h);
            snprintf(b, sizeof b, "duerme, despierta %s", h);
            publishEvent(b);
          }
        } else {
          bool wokeUp = (prev == PHASE_NIGHT);
          if (wokeUp) sleepMinute = randomMinuteInRange(sleepWindowStart, sleepWindowEnd); // New day: select a bedtime.
          if (wokeUp && nightMode) {                        // Good morning.
            setNightMode(false);
            Mood wakeMood = wakeUpMood();
            react(wakeMood, wakeMood == YAWNING ? 2600 : 4000);
            char h[8], b[48]; formatTime(sleepMinute, h);
            snprintf(b, sizeof b, "despierta, duerme %s", h);
            publishEvent(b);
          } else if (!nightMode && !reactionEndsAt && displayMode == MODE_EYES) {
            setMood(baseMood());
          }
        }
      }

      int dayKey = (tm.tm_year + 1900) * 366 + tm.tm_yday;
      if (displayMode == MODE_EYES && !nightMode && tm.tm_hour == 8 && tm.tm_min < 5 &&
          lastCoffeeRoutineDay != dayKey) {
        lastCoffeeRoutineDay = dayKey;
        drinkCoffee(7000);
      }
      if (displayMode == MODE_EYES && !nightMode && tm.tm_hour == 15 && tm.tm_min < 5 &&
          lastMealRoutineDay != dayKey) {
        lastMealRoutineDay = dayKey;
        eat(7000);
      }

      if (dayKey != napPlanDay) {
        napPlanDay = dayKey;
        napPlanned = NAP_PROBABILITY > 0 && random(100) < NAP_PROBABILITY;
        if (napPlanned) {
          napStartMinute = random(NAP_WINDOW_START, NAP_WINDOW_END + 1);
          napDurationMinutes = random(NAP_MIN_MINUTES, NAP_MAX_MINUTES + 1);
        }
      }

      if (napPlanned && !nightMode && m >= napStartMinute &&
          m < napStartMinute + 15) {
        napPlanned = false;
        napEndsAt = now + (uint32_t)napDurationMinutes * 60000UL;
        setNightMode(true, true);
        publishEvent("siesta iniciada");
      }
    }
  }

  if (napActive && nightMode && (int32_t)(now - napEndsAt) >= 0) {
    setNightMode(false);
    Mood wakeMood = wakeUpMood();
    react(wakeMood, wakeMood == YAWNING ? 2600 : 4000);
    publishEvent("siesta terminada");
  }

  // Frequent small local animations.
  if (displayMode == MODE_EYES && !nightMode && !reactionEndsAt &&
      !isEyeAnimationActive() && now > nextMicroAnimationAt) {
    nextMicroAnimationAt = now + random(MICRO_ANIMATION_MIN_MS, MICRO_ANIMATION_MAX_MS);
    int r = random(100);
    if (random(100) >= MICRO_ANIMATION_PROBABILITY) {
      // No action this time.
    } else if (r < 36) wink();
    else if (r < 50) lookAround(3900);
    else if (r < 60) rollEyes(2600);
    else if (r < 68) react(SURPRISED, 1600);
    else if (r < 76) react(LICKING, 2400);
    else if (r < 84) react(TEASING, 2600);
    else if (r < 91) react(LAUGHING, 2600);
    else if (r < 96) react(KISSING, 2600);
    else crossEyes(2200);
  }

  if (displayMode == MODE_EYES && !nightMode && !reactionEndsAt &&
      !isEyeAnimationActive() && now > tIdle) {
    tIdle = now + random(25000, 70000);
    uint32_t timeWithoutTouch = now - lastInteraction;
    int r = random(100);
    if (timeWithoutTouch > 600000UL ? r < 55 : (currentPhase == PHASE_SLEEPY ? r < 40 : r < 12)) {
      int behavior = random(4);
      if (currentPhase == PHASE_SLEEPY && behavior < 2)
        react(YAWNING, 2600);
      else if (behavior == 0)
        react(YAWNING, 2600);
      else if (behavior == 1)
        react(TONGUE_OUT, 2200);
      else if (behavior == 2)
        react(BORED, 4000);
      else
        react(SLEEPY, 3000);
    }
  }

  if (displayMode == MODE_EYES && !nightMode && !reactionEndsAt &&
      !isEyeAnimationActive() && now > nextSceneAt) {
    nextSceneAt = now + random(SCENE_MIN_MS, SCENE_MAX_MS);
    if (random(100) < SCENE_PROBABILITY) {
      switch (random(9)) {
        case 0: playBall(7000); break;
        case 1: react(HAPPY, 2000); break;
        case 2: followFly(6000); break;
        case 3: playMusic(6000); break;
        case 4: think(4500); break;
        case 5: showDizziness(3500); break;
        case 6: react(KISSING, 2800); break;
        case 7: react(LAUGHING, 2600); break;
        default: lookAround(4200); break;
      }
    }
  }
#endif
}

// Remote commands
static bool parseMood(const char *s, Mood &a) {
  struct { const char *n; Mood a; } entries[] = {
    {"normal", NORMAL}, {"feliz", HAPPY}, {"enamorado", IN_LOVE},
    {"enfadado", ANGRY}, {"sueno", SLEEPY}, {"bostezo", YAWNING},
    {"lengua", TONGUE_OUT}, {"aburrido", BORED}, {"dormido", ASLEEP},
    {"mimos", AFFECTION}};
  for (auto &e : entries) if (!strcasecmp(s, e.n)) { a = e.a; return true; }
  return false;
}

static void applyCommand(const Command &c) {
  switch (c.type) {
    case CMD_MODE:
      if (!strcasecmp(c.argument, "reloj")) setDisplayMode(MODE_CLOCK);
      else if (!strcasecmp(c.argument, "ojos")) setDisplayMode(MODE_EYES);
      break;
    case CMD_NIGHT:
      setNightMode(!strcasecmp(c.argument, "on"));
      break;
    case CMD_SCHEDULE: {                                       // "horario 22:30-00:30 07:00-09:00"
      int a1, a2, b1, b2, c1, c2, d1, d2;
      if (sscanf(c.argument, "%d:%d-%d:%d %d:%d-%d:%d", &a1, &a2, &b1, &b2, &c1, &c2, &d1, &d2) == 8 &&
          a1 >= 0 && a1 < 24 && b1 >= 0 && b1 < 24 && c1 >= 0 && c1 < 24 && d1 >= 0 && d1 < 24 &&
          a2 >= 0 && a2 < 60 && b2 >= 0 && b2 < 60 && c2 >= 0 && c2 < 60 && d2 >= 0 && d2 < 60) {
        sleepWindowStart = a1 * 60 + a2; sleepWindowEnd = b1 * 60 + b2;
        wakeWindowStart = c1 * 60 + c2; wakeWindowEnd = d1 * 60 + d2;
        sleepMinute = randomMinuteInRange(sleepWindowStart, sleepWindowEnd);
        wakeMinute = randomMinuteInRange(wakeWindowStart, wakeWindowEnd);
        Preferences p; p.begin("mascota", false);
        p.putInt("dormI", sleepWindowStart); p.putInt("dormF", sleepWindowEnd);
        p.putInt("despI", wakeWindowStart); p.putInt("despF", wakeWindowEnd);
        p.end();
        currentPhase = -1;                                         // Re-evaluate without an announcement.
        publishEvent("horario ok");
      } else publishEvent("horario invalido");
      break;
    }
    case CMD_MOOD: {
      Mood a;
      if (!parseMood(c.argument, a)) break;
      if (a == ASLEEP) { setNightMode(true); break; }
      if (nightMode) break;                                   // Ignore other moods while asleep.
      if (displayMode == MODE_CLOCK || returnToClock) {                   // Was in clock mode; return later.
        setDisplayMode(MODE_EYES);
        returnToClock = true;
        returnToClockAt = millis() + CLOCK_RETURN_DELAY_MS;
      }
      if (a == AFFECTION || a == IN_LOVE) {
        setMood(IN_LOVE);
        showHearts(6000);
        reactionEndsAt = millis() + 6000;
      } else {
        react(a, 4000);
      }
      break;
    }
  }
}

// Touch input
static void handleGesture(Point a, Point b, uint32_t duration) {
  lastInteraction = millis();
  if (returnToClock) returnToClockAt = millis() + CLOCK_RETURN_DELAY_MS;   // Interaction continues; postpone the return.
  int dx = b.x - a.x, dy = b.y - a.y;

  if (displayMode == MODE_CLOCK && handleClockGesture(a, b, duration)) return;

  if (abs(dx) > 80 && abs(dy) < 70 && duration < 800) {          // Swipe to change modes.
    setDisplayMode(displayMode == MODE_EYES ? MODE_CLOCK : MODE_EYES);
    return;
  }
  if (a.x > 260 && a.y < 60) {                                   // Moon icon: manually sleep or wake.
    setNightMode(!nightMode);
    return;
  }
  if (displayMode != MODE_EYES) return;

  if (nightMode) {                                               // Touching the sleeping pet.
    if (napActive) {
      setNightMode(false);
      Mood wakeMood = wakeUpMood();
      react(wakeMood, wakeMood == YAWNING ? 2600 : 4000);
    }
    else        react(SLEEPY, 5000);                         // At night, briefly wake and go back to sleep.
    return;
  }

  consecutiveTouches = (millis() - lastTouch < 600) ? consecutiveTouches + 1 : 1;
  lastTouch = millis();

  if (duration > 800) {
    setMood(IN_LOVE);
    showHearts(6000);
    reactionEndsAt = millis() + 6000;
    sendToOtherPet("animo mimos");
    publishEvent("toque con corazones");
  } else if (consecutiveTouches >= 3) {
    react(ANGRY);
    sendToOtherPet("animo enfadado");
    publishEvent("tres toques: enfadado");
  } else {
    react(HAPPY);
    sendToOtherPet("animo feliz");
    publishEvent("toque feliz");
  }
}

// Startup
static void showStartupScreen() {
  tft.fillScreen(TFT_BLACK);
  tft.setTextDatum(MC_DATUM);
  tft.setTextPadding(0);
  tft.setTextFont(4);
  tft.setTextSize(2);
  if (tft.textWidth(PET_NAME) > 300) tft.setTextSize(1);
  for (int i = 0; i <= 20; i++) {                         // Fades in.
    float k = i / 20.0f;
    tft.setTextColor(tft.color565((int)(90 * k), (int)(220 * k), (int)(255 * k)), TFT_BLACK);
    tft.drawString(PET_NAME, 160, 110);
    delay(25);
  }
  delay(700);
  for (int i = 20; i >= 0; i--) {                         // Fades out.
    float k = i / 20.0f;
    tft.setTextColor(tft.color565((int)(90 * k), (int)(220 * k), (int)(255 * k)), TFT_BLACK);
    tft.drawString(PET_NAME, 160, 110);
    delay(20);
  }
  tft.setTextSize(1);
  tft.fillScreen(TFT_BLACK);
}

#if TOUCH_CALIBRATION
static void drawCalibrationCross(int x, int y, uint16_t c) {
  tft.drawLine(x - 12, y, x + 12, y, c);
  tft.drawLine(x, y - 12, x, y + 12, c);
  tft.drawCircle(x, y, 5, c);
}

static void waitForTouch(int &rx, int &ry) {
  int a, b;
  while (readRawTouch(a, b)) delay(20);
  delay(250);
  long sx = 0, sy = 0;
  int n = 0, lastX = -1, lastY = -1;
  while (true) {
    if (readRawTouch(a, b)) {
      sx += a;
      sy += b;
      n++;
      Point p;
      mapRawTouchToScreen(a, b, p);
      if (lastX >= 0) {
        tft.fillCircle(lastX, lastY, 4, TFT_BLACK);
        drawCalibrationCross(lastX, lastY, TFT_YELLOW);
      }
      tft.fillCircle(p.x, p.y, 3, TFT_CYAN);
      lastX = p.x;
      lastY = p.y;
    } else if (n) {
      break;
    }
    delay(20);
  }
  rx = sx / n;
  ry = sy / n;
}

static void calibrateTouch() {
  const int P[5][2] = {{18, 18}, {301, 18}, {18, 221}, {301, 221}, {160, 120}};
  const char *N[5] = {"ARRIBA IZQUIERDA", "ARRIBA DERECHA", "ABAJO IZQUIERDA",
                      "ABAJO DERECHA", "CENTRO"};
  int rx[5], ry[5];
  for (int i = 0; i < 5; i++) {
    tft.fillScreen(TFT_BLACK);
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(TFT_WHITE, TFT_BLACK);
    tft.drawString("CALIBRACION TACTIL", 160, 70, 4);
    tft.drawString(N[i], 160, 105, 2);
    tft.drawString("Toca la cruz y suelta", 160, 135, 2);
    drawCalibrationCross(P[i][0], P[i][1], TFT_YELLOW);
    waitForTouch(rx[i], ry[i]);
    Serial.printf("punto %d (%s): rawX=%d rawY=%d\n", i + 1, N[i], rx[i], ry[i]);
  }

  auto screenX = [](int x) {
    if (SCREEN_ROTATION == 3) x = 319 - x;
    return INVERT_X ? 319 - x : x;
  };
  auto screenY = [](int y) {
    if (SCREEN_ROTATION == 3) y = 239 - y;
    return INVERT_Y ? 239 - y : y;
  };
  auto interpolateRawValue = [](int rawA, int posA, int rawB, int posB, int target) {
    return rawA + (long)(rawB - rawA) * (target - posA) / (posB - posA);
  };
  int rawLeft = (ry[0] + ry[2]) / 2, rawRight = (ry[1] + ry[3]) / 2;
  int rawTop = (rx[0] + rx[1]) / 2, rawBottom = (rx[2] + rx[3]) / 2;
  int yMin = interpolateRawValue(rawLeft, screenX(P[0][0]), rawRight, screenX(P[1][0]), 0);
  int yMax = interpolateRawValue(rawLeft, screenX(P[0][0]), rawRight, screenX(P[1][0]), 319);
  int xMin = interpolateRawValue(rawTop, screenY(P[0][1]), rawBottom, screenY(P[2][1]), 0);
  int xMax = interpolateRawValue(rawTop, screenY(P[0][1]), rawBottom, screenY(P[2][1]), 239);

  int centerX = map(ry[4], yMin, yMax, 0, 319);
  int centerY = map(rx[4], xMin, xMax, 0, 239);
  if (SCREEN_ROTATION == 3) { centerX = 319 - centerX; centerY = 239 - centerY; }
  if (INVERT_X) centerX = 319 - centerX;
  if (INVERT_Y) centerY = 239 - centerY;
  int errorX = centerX - P[4][0], errorY = centerY - P[4][1];
  bool axes = abs(yMax - yMin) < 600 || abs(xMax - xMin) < 600;

  char l1[48], l2[48], l3[48], l4[48];
  snprintf(l1, sizeof l1, "RAW_X_MIN %d", xMin);  snprintf(l2, sizeof l2, "RAW_X_MAX %d", xMax);
  snprintf(l3, sizeof l3, "RAW_Y_MIN %d", yMin);  snprintf(l4, sizeof l4, "RAW_Y_MAX %d", yMax);
  tft.fillScreen(TFT_BLACK);
  tft.setTextDatum(TL_DATUM);
  tft.setTextColor(TFT_GREEN, TFT_BLACK);
  tft.drawString("Copia esto en config.h:", 10, 10, 2);
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.drawString(l1, 10, 45, 4); tft.drawString(l2, 10, 80, 4);
  tft.drawString(l3, 10, 115, 4); tft.drawString(l4, 10, 150, 4);
  tft.setTextColor(TFT_YELLOW, TFT_BLACK);
  char err[48];
  snprintf(err, sizeof err, "Error centro: X %d  Y %d", errorX, errorY);
  tft.drawString(err, 10, 190, 2);
  tft.drawString(axes ? "AVISO: revisa las lecturas" : "Copia valores y pon CALIBRAR_TACTIL 0", 10, 215, 2);
  for (;;) {
    Serial.printf("\n#define RAW_X_MIN %d\n#define RAW_X_MAX %d\n#define RAW_Y_MIN %d\n#define RAW_Y_MAX %d\n", xMin, xMax, yMin, yMax);
    Serial.printf("Error en el centro: X=%d px, Y=%d px\n", errorX, errorY);
    if (axes) Serial.println("AVISO: casi no cambia un eje entre esquinas -> repite la calibracion");
    delay(3000);
  }
}
#endif

// Arduino setup
void setup() {
  Serial.begin(115200);
  randomSeed(micros());
  tft.init();
  tft.setRotation(SCREEN_ROTATION);
  tft.writecommand(0x26);   // Gamma Set.
  tft.writedata(0x04);      // Try 0x01, 0x02, 0x04, or 0x08.
  tft.fillScreen(TFT_BLACK);
#if TOUCH_CALIBRATION
  calibrateTouch();                      // Does not return.
#endif
  showStartupScreen();

  Preferences p; p.begin("mascota", true);
  displayMode = p.getUChar("modo", MODE_EYES) == MODE_CLOCK ? MODE_CLOCK : MODE_EYES;
  sleepWindowStart = p.getInt("dormI", SLEEP_WINDOW_START);  sleepWindowEnd = p.getInt("dormF", SLEEP_WINDOW_END);
  wakeWindowStart = p.getInt("despI", WAKE_WINDOW_START); wakeWindowEnd = p.getInt("despF", WAKE_WINDOW_END);
  p.end();
  sleepMinute = randomMinuteInRange(sleepWindowStart, sleepWindowEnd);
  wakeMinute = randomMinuteInRange(wakeWindowStart, wakeWindowEnd);

  lastInteraction = millis();
  eyesInit(tft);
  clockInit(tft);
  enterMode();
  startNetwork();
}

void loop() {
  static uint32_t lastTouchSampleAt;
  uint32_t now = millis();

  // Firmware update in progress: show progress only.
  if (networkState.updating) {
    otaScreenDrawn = true;
    drawOtaProgress(tft, networkState.otaPct);
    delay(40);
    return;
  }
  if (otaScreenDrawn) { otaScreenDrawn = false; resetOtaProgress(); enterMode(); }

  Command c;
  while (pollCommand(c)) applyCommand(c);

  if (now - lastTouchSampleAt >= 20) {
    lastTouchSampleAt = now;
    Point p;
    if (readTouch(p)) {
      if (!touching) { touching = true; touchStartedAt = now; startPoint = p; }
      lastTouchAt = now;
      lastInteraction = now;
      last = p;
      if (displayMode == MODE_EYES && !nightMode) lookAt(p.x, p.y);     // Eyes follow the finger.
#if TOUCH_DEBUG
      tft.fillCircle(p.x, p.y, 3, TFT_YELLOW);
#endif
    } else if (touching && now - lastTouchAt > 80) {
      touching = false;
      handleGesture(startPoint, last, lastTouchAt - touchStartedAt);
    }
  }

  if (reactionEndsAt && now > reactionEndsAt) {
    reactionEndsAt = 0;
    setMood(baseMood());
  }

  runAutonomousBehavior(now);

  if (returnToClock && displayMode == MODE_EYES && !reactionEndsAt && !isEyeAnimationActive() &&
      (int32_t)(now - returnToClockAt) >= 0)
    setDisplayMode(MODE_CLOCK);

  if (displayMode == MODE_EYES) updateEyes();
  else                updateClock(nightMode);
}