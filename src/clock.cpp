#include "clock.h"
#include "net.h"
#include "config.h"
#include <math.h>

// Flip-clock style. 0 = dark cards with white digits.
// 1 = white cards with black digits.
// (Can be set in config.h.)
#ifndef FLIP_WHITE
#define FLIP_WHITE 0
#endif

static TFT_eSPI *t;
static TFT_eSprite *spr;                 // A card sprite reused for the animation.
static bool spriteReady;
static int spriteWidth, spriteHeight;

static const char *WEEKDAYS[]  = {"DOMINGO", "LUNES", "MARTES", "MIERCOLES", "JUEVES", "VIERNES", "SABADO"};
static const char *MONTHS[] = {"enero", "febrero", "marzo", "abril", "mayo", "junio", "julio",
                              "agosto", "septiembre", "octubre", "noviembre", "diciembre"};

struct Palette { uint16_t time, colon, day, date, bar, track, topCard, bottomCard; };
static Palette pal;

static const int INNER_GAP = 4, OUTER_GAP = 12;     // Gap within each pair / between hours and minutes.
static const int FLIP_DURATION_MS = 340;                // Flip duration.
static const int BAR_X = 40, BAR_W = 240, BAR_Y = 226, BAR_H = 5;

static int digitScale = 2, cardWidth, cardHeight, halfHeight, cardX[4], cardTop, firstLabelY, secondLabelY;
static int lastDay = -1, lastSyncState = -1, barW = -1, lastApproximateTime = -1, lastSecond = -1;
static int lastDrawnMode = -1;
static bool lastNight;

struct Card { char current, next; bool animating; uint32_t animationStartedAt; };
static Card card[4];

enum TimerMode : uint8_t { CLOCK_NORMAL, TIMER_SETTING, TIMER_RUNNING, TIMER_PAUSED, TIMER_FINISHED };
static TimerMode timerMode = CLOCK_NORMAL;
static uint32_t timerSeconds, timerTimestamp;

static void setPalette(bool night) {
  lastNight = night;
  if (!night) {
#if FLIP_WHITE
    pal = { t->color565(15, 15, 15),    t->color565(240, 240, 240), t->color565(240, 240, 240),
            t->color565(150, 150, 150), t->color565(240, 240, 240), t->color565(40, 40, 40),
            t->color565(242, 242, 242), t->color565(218, 218, 218) };
#else
    pal = { t->color565(245, 245, 245), t->color565(240, 240, 240), t->color565(240, 240, 240),
            t->color565(150, 150, 150), t->color565(240, 240, 240), t->color565(40, 40, 40),
            t->color565(22, 22, 22),    t->color565(16, 16, 16) };
#endif
  } else {
    // Night palette: muted blue-gray, without orange.
    pal = { t->color565(95, 105, 125),  t->color565(80, 90, 110),   t->color565(55, 62, 80),
            t->color565(50, 56, 72),    t->color565(70, 80, 105),   t->color565(12, 14, 20),
            t->color565(26, 28, 36),    t->color565(18, 20, 26) };
  }
}

static uint16_t blendColor(uint16_t c, float b) {
  uint16_t r = (uint16_t)(((c >> 11) & 31) * b);
  uint16_t g = (uint16_t)(((c >> 5) & 63) * b);
  uint16_t bl = (uint16_t)((c & 31) * b);
  return (r << 11) | (g << 5) | bl;
}

static void calculateLayout() {
  int dw = 32;
  for (digitScale = 2; digitScale >= 1; digitScale--) {
    t->setTextFont(7);
    t->setTextSize(digitScale);
    dw = t->textWidth("8");
    if (4 * dw + 2 * INNER_GAP + OUTER_GAP <= 276) break;
  }
  if (digitScale < 1) digitScale = 1;
  t->setTextSize(1);

  int cwMax = (306 - 2 * INNER_GAP - OUTER_GAP) / 4;
  cardWidth = dw + 12 < cwMax ? dw + 12 : cwMax;
  cardHeight = 108;
  cardHeight &= ~1;                                    // Even height.
  halfHeight = cardHeight / 2;

  int total = 4 * cardWidth + 2 * INNER_GAP + OUTER_GAP;
  int x0 = (320 - total) / 2;
  cardX[0] = x0;
  cardX[1] = cardX[0] + cardWidth + INNER_GAP;
  cardX[2] = cardX[1] + cardWidth + OUTER_GAP;
  cardX[3] = cardX[2] + cardWidth + INNER_GAP;
  cardTop  = 62;
  firstLabelY = cardTop + cardHeight + 7;
  secondLabelY = firstLabelY + 20;

  // Single-card sprite (16-bit).
  if (!spr) spr = new TFT_eSprite(t);
  if (!spriteReady || spriteWidth != cardWidth || spriteHeight != cardHeight) {
    spr->deleteSprite();
    spr->setColorDepth(16);
    spriteReady = spr->createSprite(cardWidth, cardHeight) != nullptr;
    spriteWidth = cardWidth; spriteHeight = cardHeight;
    if (!spriteReady) Serial.println("Sin RAM para animar el reloj (se pintara sin giro)");
  }
}

// Draw one card, either on screen or on the sprite.
template <class G>
static void drawCard(G &g, int x, int y, char d) {
  const int r = 6;
  g.fillRect(x, y, cardWidth, cardHeight, TFT_BLACK);
  g.fillRoundRect(x, y, cardWidth, cardHeight, r, pal.bottomCard);                 // Lower half, slightly darker.
  g.fillRoundRect(x, y, cardWidth, halfHeight + r, r, pal.topCard);           // Upper half.
  g.fillRect(x, y + halfHeight, cardWidth, r, pal.bottomCard);

  if (d == '-') {
    g.fillRect(x, y + halfHeight - 1, cardWidth, 2, TFT_BLACK);
    g.fillRect(x + cardWidth / 2 - 14, y + halfHeight - 3, 28, 6, pal.time);
  } else {
    if (d) {
      char s[2] = {d, 0};
      g.setTextFont(7);
      g.setTextSize(digitScale);
      g.setTextDatum(MC_DATUM);
      g.setTextPadding(0);
      g.setTextColor(pal.time);                                // Transparent text background preserves the card.
      g.drawString(s, x + cardWidth / 2, y + halfHeight);
      g.setTextSize(1);
    }
    g.fillRect(x, y + halfHeight - 1, cardWidth, 2, TFT_BLACK);             // Center slot.
  }
}

static void drawStaticCard(int i, char d) {
  drawCard(*t, cardX[i], cardTop, d);
}

// Flip: the top half falls while the new lower half unfolds.
static inline uint16_t *bufSpr() { return (uint16_t *)spr->getPointer(); }

static void drawRows(int i, int row, int n) {
  if (n > 0) t->pushImage(cardX[i], cardTop + row, cardWidth, n, bufSpr() + row * cardWidth);
}
static void drawRow(int i, int target, int sourceRow) {
  t->pushImage(cardX[i], cardTop + target, cardWidth, 1, bufSpr() + sourceRow * cardWidth);
}

static void drawFlipFrame(int i, float p) {
  Card &f = card[i];
  if (p < 0.5f) {
    int hc = (int)(halfHeight * cosf(p * 3.14159f));                 // Height of the falling half.
    drawCard(*spr, 0, 0, f.next);
    drawRows(i, 0, halfHeight - hc);                                    // New upper half, already visible.
    drawCard(*spr, 0, 0, f.current);
    for (int r = 0; r < hc; r++) drawRow(i, halfHeight - hc + r, r * halfHeight / hc);
  } else {
    int hc = (int)(halfHeight * sinf((p - 0.5f) * 3.14159f));        // Height of the new half.
    drawCard(*spr, 0, 0, f.next);
    drawRows(i, 0, halfHeight);
    for (int r = 0; r < hc; r++) drawRow(i, halfHeight + r, halfHeight + r * halfHeight / hc);
    drawCard(*spr, 0, 0, f.current);
    drawRows(i, halfHeight + hc, cardHeight - halfHeight - hc);                       // Remaining old lower half.
  }
}

static void setDigit(int i, char d) {
  Card &f = card[i];
  if (f.animating) {
    if (f.next == d) return;
    f.current = f.next;                                             // Finish the current flip immediately.
    f.animating = false;
    drawStaticCard(i, f.current);
  }
  if (f.current == d) return;
  bool shouldAnimate = spriteReady && f.current && f.current != '-' && d != '-';
  if (shouldAnimate) { f.next = d; f.animating = true; f.animationStartedAt = millis(); }
  else        { f.current = d; drawStaticCard(i, d); }
}

static void resetCards() {
  for (int i = 0; i < 4; i++) card[i] = {0, 0, false, 0};
}

// ----------------------------------------------------------------
static void drawText(const char *s, int x, int y, uint16_t colors, uint8_t datum, uint8_t font = 2) {
  t->setTextSize(1);
  t->setTextDatum(datum);
  t->setTextPadding(0);
  t->setTextColor(colors, TFT_BLACK);
  t->drawString(s, x, y, font);
}

static void showDigits(uint32_t totalSeconds) {
  int minutes = totalSeconds / 60;
  int secondsPart = totalSeconds % 60;
  setDigit(0, '0' + minutes / 10);
  setDigit(1, '0' + minutes % 10);
  setDigit(2, '0' + secondsPart / 10);
  setDigit(3, '0' + secondsPart % 10);
}

static void updateTimer(uint32_t now) {
  if (timerMode != TIMER_RUNNING) return;
  uint32_t elapsedSeconds = (now - timerTimestamp) / 1000;
  if (elapsedSeconds >= timerSeconds) {
    timerSeconds = 0;
    timerMode = TIMER_FINISHED;
    timerTimestamp = now;
  } else {
    timerSeconds -= elapsedSeconds;
    timerTimestamp += elapsedSeconds * 1000;
  }
}

// Small eyes occasionally peek out at the top center.
static TFT_eSprite *peekEyesSprite;
static bool peekEyesCreated, peekEyesReady, peekEyesActive;
static uint32_t nextPeekEyesAt, peekEyesStartedAt, peekEyesDuration;

static void updatePeekEyes(uint32_t now, bool allowed) {
  if (!peekEyesCreated) {
    peekEyesCreated = true;
    peekEyesSprite = new TFT_eSprite(t);
    peekEyesSprite->setColorDepth(16);
    peekEyesReady = peekEyesSprite->createSprite(90, 36) != nullptr;
  }
  if (!peekEyesReady) return;
  if (!peekEyesActive) {
    if (!allowed || (int32_t)(now - nextPeekEyesAt) < 0) return;
    if ((int)random(100) >= PEEK_EYES_PROBABILITY) {
      nextPeekEyesAt = now + random(PEEK_EYES_MIN_MS, PEEK_EYES_MAX_MS);
      return;
    }
    peekEyesActive = true;
    peekEyesStartedAt = now;
    peekEyesDuration = random(3500, 6500);
  }
  uint32_t dt = now - peekEyesStartedAt;
  bool end = dt >= peekEyesDuration || !allowed;
  peekEyesSprite->fillSprite(TFT_BLACK);
  if (!end) {
    float openAmount = 1.0f;
    if (dt < 350) openAmount = dt / 350.0f;
    else if (dt + 350 > peekEyesDuration) openAmount = (peekEyesDuration - dt) / 350.0f;
    float blinkFactor = 1.0f;
    uint32_t ph = dt % 2300;
    if (dt > 600 && ph < 180) blinkFactor = 1.0f - sinf(ph / 180.0f * 3.14159f);
    int h = (int)(28 * openAmount * blinkFactor);
    if (h < 2) h = 2;
    int gx = (int)(4 * sinf(dt / 650.0f));
    uint16_t white = t->color565(245, 245, 255), iris = t->color565(IRIS_RGB);
    uint16_t pupil = t->color565(PUPIL_RGB);
    for (int k = 0; k < 2; k++) {
      int cx = k == 0 ? 27 : 63;
      peekEyesSprite->fillSmoothRoundRect(cx - 11, 18 - h / 2, 22, h, h / 2 < 11 ? h / 2 : 11, white, TFT_BLACK);
      if (h > 14) {
        peekEyesSprite->fillSmoothCircle(cx + gx, 18, 6, iris, white);
        peekEyesSprite->fillSmoothCircle(cx + gx, 18, 3, pupil, iris);
        peekEyesSprite->fillCircle(cx + gx + 2, 16, 1, TFT_WHITE);
      }
    }
  }
  peekEyesSprite->pushSprite(115, 2);
  if (end) {
    peekEyesActive = false;
    nextPeekEyesAt = now + random(PEEK_EYES_MIN_MS, PEEK_EYES_MAX_MS);
  }
}

void clockInit(TFT_eSPI &screen) {
  t = &screen;
}

void clockEnter(bool night) {
  setPalette(night);
  calculateLayout();
  lastDay = lastSyncState = -1;
  lastSecond = -1;
  lastDrawnMode = -1;
  barW = -1;
  lastApproximateTime = -1;
  resetCards();
  peekEyesActive = false;
  nextPeekEyesAt = millis() + random(15000, 40000);
}

void updateClock(bool night) {
  static uint32_t tPrev;
  uint32_t now = millis();

  bool animating = false;
  for (int i = 0; i < 4; i++) if (card[i].animating) animating = true;
  if (now - tPrev < (animating ? 25UL : 60UL)) return;   // Smooth during flips, slower otherwise.
  tPrev = now;

  if (night != lastNight) {                     // Palette change: redraw everything.
    setPalette(night);
    t->fillRect(0, 40, 320, 200, TFT_BLACK);
    lastDay = lastSyncState = -1;
    lastSecond = -1;
    lastDrawnMode = -1;
    barW = -1;
    lastApproximateTime = -1;
    resetCards();
  }

  updateTimer(now);

  // Advance active flips.
  for (int i = 0; i < 4; i++) {
    Card &f = card[i];
    if (!f.animating) continue;
    float p = (now - f.animationStartedAt) / (float)FLIP_DURATION_MS;
    if (p >= 1.0f) { f.current = f.next; f.animating = false; drawStaticCard(i, f.current); }
    else drawFlipFrame(i, p);
  }

  struct tm tm;
  long us = 0;
  bool ok = getLocalTime(tm, &us);
  int sync = ok ? 1 : (networkState.wifiConnected ? 2 : 3);       // 1 = time available, 2 = synchronizing, 3 = no Wi-Fi.

  if (sync != lastSyncState) {                       // State change: force a redraw.
    lastSyncState = sync;
    lastSecond = -1;
    if (timerMode == CLOCK_NORMAL) {
      lastDay = -2;
      t->fillRect(0, firstLabelY - 2, 320, 70, TFT_BLACK);
    }
  }

  int ap = (ok && networkState.approximateTime) ? 1 : 0;
  if (ap != lastApproximateTime) {
    lastApproximateTime = ap;
    t->fillRect(60, 6, 200, 24, TFT_BLACK);
    if (ap) {
      t->setTextSize(1);
      t->setTextDatum(TC_DATUM);
      t->setTextPadding(0);
      t->setTextColor(pal.date, TFT_BLACK);
      t->drawString("hora sin sincronizar", 160, 12, 2);
    }
  }

  if ((int)timerMode != lastDrawnMode) {
    t->fillRect(0, 40, 320, 21, TFT_BLACK);
    t->fillRect(0, firstLabelY - 2, 320, 44, TFT_BLACK);
    lastDrawnMode = timerMode;
    if (timerMode == CLOCK_NORMAL) {
      lastDay = -1;
      lastSecond = -1;
    } else {
      t->fillRect(BAR_X, BAR_Y, BAR_W, BAR_H, TFT_BLACK);
    }
    barW = -1;
  }

  if (timerMode != CLOCK_NORMAL) {
    showDigits(timerSeconds);
  } else if (ok) {
    setDigit(0, '0' + tm.tm_hour / 10);
    setDigit(1, '0' + tm.tm_hour % 10);
    setDigit(2, '0' + tm.tm_min / 10);
    setDigit(3, '0' + tm.tm_min % 10);
    if (tm.tm_mday != lastDay) {
      char date[40];
      lastDay = tm.tm_mday;
      t->fillRect(0, 40, 320, 21, TFT_BLACK);
      snprintf(date, sizeof date, "%d de %s", tm.tm_mday, MONTHS[tm.tm_mon]);
      drawText(date, 18, 44, pal.date, TL_DATUM);
      drawText(WEEKDAYS[tm.tm_wday], 302, 44, pal.date, TR_DATUM);
    }
    if (tm.tm_sec != lastSecond) {
      char seconds[3];
      lastSecond = tm.tm_sec;
      snprintf(seconds, sizeof seconds, "%02d", tm.tm_sec);
      t->fillRect(0, firstLabelY - 2, 320, 44, TFT_BLACK);
      drawText("HORA", 18, firstLabelY, pal.day, TL_DATUM);
      drawText(seconds, 302, firstLabelY, pal.day, TR_DATUM);
    }
  } else if (lastDay == -2) {
    lastDay = -3;
    for (int i = 0; i < 4; i++) setDigit(i, '-');
    t->fillRect(0, 40, 320, 21, TFT_BLACK);
    t->fillRect(0, firstLabelY - 2, 320, 44, TFT_BLACK);
    drawText("SIN HORA", 160, firstLabelY, pal.day, TC_DATUM);
    drawText(sync == 2 ? "sincronizando..." : "buscando WiFi...", 160, secondLabelY, pal.date, TC_DATUM);
  }

  // Colon between hours and minutes pulses once per second.
  float frac = us / 1000000.0f;
  float br = ok ? 0.30f + 0.70f * (0.5f + 0.5f * cosf(6.2832f * frac)) : 0.35f;
  uint16_t cc = blendColor(pal.colon, br);
  int sz = 5;
  int cx = cardX[1] + cardWidth + OUTER_GAP / 2;
  t->fillSmoothRoundRect(cx - sz / 2, cardTop + cardHeight * 32 / 100, sz, sz, 2, cc, TFT_BLACK);
  t->fillSmoothRoundRect(cx - sz / 2, cardTop + cardHeight * 68 / 100, sz, sz, 2, cc, TFT_BLACK);

  // Continuous seconds bar.
  if (timerMode == CLOCK_NORMAL && barW < 0) {
    t->fillRect(BAR_X, BAR_Y, BAR_W, BAR_H, pal.track);
    barW = 0;
  }
  if (ok && timerMode == CLOCK_NORMAL) {
    int w = (int)(((tm.tm_sec + frac) / 60.0f) * BAR_W);
    if (w < barW) { t->fillRect(BAR_X, BAR_Y, BAR_W, BAR_H, pal.track); barW = 0; }
    if (w > barW) { t->fillRect(BAR_X + barW, BAR_Y, w - barW, BAR_H, pal.bar); barW = w; }
  }

  updatePeekEyes(now, timerMode == CLOCK_NORMAL && !night && lastApproximateTime == 0);
}

bool handleClockGesture(Point startPoint, Point endPoint, uint32_t duration) {
  int dx = endPoint.x - startPoint.x;
  int dy = endPoint.y - startPoint.y;
  bool shortTouch = abs(dx) < 30 && abs(dy) < 30;

  if (timerMode != CLOCK_NORMAL && abs(dx) > 80 && abs(dy) < 70 && duration < 800) {
    timerMode = CLOCK_NORMAL;
    timerSeconds = 0;
    barW = -1;
    resetCards();
    lastDay = lastSecond = -1;
    lastDrawnMode = -1;
    return true;
  }

  int digit = -1;
  if (startPoint.y >= cardTop && startPoint.y < cardTop + cardHeight) {
    for (int i = 0; i < 4; i++) {
      if (startPoint.x >= cardX[i] && startPoint.x < cardX[i] + cardWidth) {
        digit = i;
        break;
      }
    }
  }

  if (digit >= 0) {
    if (abs(dy) < 35 || abs(dy) <= abs(dx) ||
        timerMode == TIMER_RUNNING || timerMode == TIMER_FINISHED)
      return timerMode != CLOCK_NORMAL;

    if (timerMode == CLOCK_NORMAL) {
      timerMode = TIMER_SETTING;
      timerSeconds = 0;
      barW = -1;
    }

    static const uint32_t unidades[] = {600, 60, 10, 1};
    uint32_t unidad = unidades[digit];
    if (dy < 0) {
      uint32_t maximo = 99 * 60 + 59;
      timerSeconds = timerSeconds > maximo - unidad
                               ? maximo : timerSeconds + unidad;
    } else if (timerSeconds >= unidad) {
      timerSeconds -= unidad;
    } else {
      timerSeconds = 0;
    }
    resetCards();
    return true;
  }

  if (timerMode == CLOCK_NORMAL || !shortTouch) return false;

  if (duration >= 800) {
    timerMode = CLOCK_NORMAL;
    timerSeconds = 0;
    barW = -1;
    resetCards();
    lastDay = lastSecond = -1;
    return true;
  }
  if (timerMode == TIMER_SETTING || timerMode == TIMER_PAUSED) {
    if (timerSeconds > 0) {
      timerMode = TIMER_RUNNING;
      timerTimestamp = millis();
    }
  } else if (timerMode == TIMER_RUNNING) {
    timerMode = TIMER_PAUSED;
  } else if (timerMode == TIMER_FINISHED) {
    timerMode = CLOCK_NORMAL;
    barW = -1;
    resetCards();
    lastDay = lastSecond = -1;
  }
  return timerMode != CLOCK_NORMAL;
}