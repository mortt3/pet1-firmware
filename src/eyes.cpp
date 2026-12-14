#include "eyes.h"
#include "config.h"
#include <time.h>

static TFT_eSPI *tft;
static TFT_eSprite *spr;            // One sprite reused for both eyes.
static TFT_eSprite *sceneSprite;
static TFT_eSprite *bookSprite;
static TFT_eSprite *headerSprite;
static bool sceneSpriteReady;
static bool bookSpriteReady;
static bool headerSpriteReady;
struct Confetti {
  int16_t x, y;
  uint16_t color;
  uint8_t speed, width, height;
  bool active;
};
struct GroundConfetti {
  int16_t x, y;
  uint16_t color;
  uint8_t width, height;
  uint32_t expiresAt;
  bool active;
};
struct HangingConfetti { int16_t x, length; uint16_t color; };
static Confetti confettiPieces[28];
static GroundConfetti groundConfetti[28];
static HangingConfetti hangingDecorations[4];
static uint8_t hangingDecorationCount;
static uint32_t hangingDecorationsEndAt;
static bool showEarMuffs;

static const int W = 130, H = 140;
static const int CX = W / 2, CY = H / 2;
static const int POS_X[2] = {18, 172};
static const int POS_Y = 50;

// Target values for each mood; actual values ease toward them.
struct MoodProfile { float openness, happiness, tilt, eyelid, pupil; };
static const MoodProfile MOOD_PROFILES[] = {
  /* NORMAL    */ {1.00f, 0, 0.0f, 0.00f, 1.00f},
  /* HAPPY */ {1.00f, 1, 0.0f, 0.00f, 1.00f},
  /* IN_LOVE */ {1.00f, 1, 0.0f, 0.00f, 1.00f},
  /* ANGRY */ {0.85f, 0, 1.0f, 0.00f, 0.85f},
  /* SLEEPY */ {0.80f, 0, 0.0f, 0.45f, 0.90f},
  /* ASLEEP */ {0.00f, 0, 0.0f, 0.00f, 1.00f},
  /* YAWNING */ {0.72f, 0, 0.0f, 0.28f, 0.90f},
  /* TONGUE_OUT */ {0.80f, 0, 0.0f, 0.18f, 0.90f},
  /* BORED */ {0.78f, 0, 0.0f, 0.62f, 0.82f},
  /* AFFECTION */ {0.88f, 1, 0.0f, 0.04f, 0.90f},
  /* SURPRISED */ {1.00f, 0, 0.0f, 0.00f, 0.55f},
  /* TEASING */ {0.80f, 0, 0.0f, 0.32f, 0.90f},
  /* LAUGHING */ {0.90f, 1, 0.0f, 0.00f, 0.90f},
  /* KISSING */ {0.90f, 1, 0.0f, 0.00f, 0.90f},
  /* LICKING */ {1.00f, 0, 0.0f, 0.12f, 0.90f},
};

static uint16_t EYE_WHITE, EYE_IRIS, EYE_PUPIL, EYE_SLEEP;

static Mood mood = NORMAL, requestedMood = NORMAL;
static float openness = 1, happiness = 0, tilt = 0, eyelid = 0, pupil = 1;
static float closure = 1;                       // 1 = closed during a transition.
static float px, py, targetX, targetY;
static float crossEyeOffset;                            // Pupils directed toward the nose.
static int eyeBounceY;                               // Eye bounce (laughter).
static uint32_t tFrame, nextBlinkAt, nextLookAt, blinkStartedAt;
static bool blinking;
enum AnimationScene : uint8_t { SCENE_NONE, SCENE_BOOK, SCENE_BALL, SCENE_HEARTS, SCENE_EATING, SCENE_COFFEE,
                       SCENE_LOOKING, SCENE_FLY, SCENE_MUSIC, SCENE_THINKING,
                       SCENE_ROLLING, SCENE_CROSSED_EYES, SCENE_DIZZY };
static AnimationScene scene;
static uint32_t sceneEndsAt;
static uint32_t heartsStartedAt;
static uint32_t sceneStartedAt;                  // Start time for local scenes.
static int8_t winkSide = -1;                  // Winking eye (-1 = none).
static uint32_t winkStartedAt;
static bool christmasActive, christmasDay, threeKingsDay;
static uint8_t visitorType;                  // 0 = none, 1 = Santa, 2 = the Three Kings.
static uint32_t visitorStartedAt;

static inline float flyTime(uint32_t now) { return (now - sceneStartedAt) / 1000.0f; }
static inline int flyX(float t) { return 160 + (int)(105 * sinf(t * 1.4f) + 25 * sinf(t * 5.3f)); }
static inline int flyY(float t) { return 22 + (int)(12 * sinf(t * 2.7f) + 5 * sinf(t * 7.1f)); }

static inline float smoothApproach(float x, float target, float k) {
  return x + (target - x) * (1.0f - expf(-k));
}

template <class G>
static void drawHeart(G &g, int x, int y, int r, uint16_t c) {
  int lobe = r / 2;
  g.fillCircle(x - lobe, y + lobe, lobe, c);
  g.fillCircle(x + lobe, y + lobe, lobe, c);
  g.fillTriangle(x - r, y + lobe, x + r, y + lobe, x, y + 2 * r, c);
}

static void decorateEyes() {
  tft->fillRect(40, 0, 220, POS_Y, TFT_BLACK);
  if (mood == ASLEEP) {
    tft->setTextDatum(TL_DATUM);
    tft->setTextPadding(0);
    tft->setTextSize(1);
    tft->setTextColor(tft->color565(70, 90, 140), TFT_BLACK);
    tft->drawString("z", 205, 30, 2);
    tft->drawString("Z", 222, 10, 4);
  }
}

static uint16_t confettiColor(uint8_t i) {
  static const uint8_t rgb[][3] = {
    {220, 105, 120}, {235, 185, 85}, {105, 175, 165},
    {145, 130, 205}, {235, 205, 190}, {115, 155, 205}
  };
  return tft->color565(rgb[i % 6][0], rgb[i % 6][1], rgb[i % 6][2]);
}

static void startConfettiShower(uint32_t now) {
  for (Confetti &piece : confettiPieces) piece.active = false;

  uint8_t count = random(18, 29);
  for (uint8_t i = 0; i < count; i++) {
    confettiPieces[i].x = random(42, 256);
    confettiPieces[i].y = random(-45, 1);
    confettiPieces[i].color = confettiColor(random(0, 6));
    confettiPieces[i].speed = random(1, 4);
    confettiPieces[i].width = random(3, 7);
    confettiPieces[i].height = random(4, 8);
    confettiPieces[i].active = true;
  }

  static const uint8_t hangingOptions[] = {0, 1, 2, 4};
  hangingDecorationCount = hangingOptions[random(0, 4)];
  for (uint8_t i = 0; i < hangingDecorationCount; i++) {
    hangingDecorations[i].x = random(0, 2) ? random(42, 132) : random(190, 256);
    hangingDecorations[i].length = random(12, 27);
    hangingDecorations[i].color = confettiColor(random(0, 6));
  }
  hangingDecorationsEndAt = now + random(18000, 42000);
}

static void updateConfetti(uint32_t now) {
  for (Confetti &piece : confettiPieces) {
    if (!piece.active) continue;
    piece.y += piece.speed;
    if (piece.y + piece.height < 235) continue;

    for (GroundConfetti &paper : groundConfetti) {
      if (paper.active && (int32_t)(now - paper.expiresAt) >= 0) paper.active = false;
      if (paper.active) continue;
      paper.x = piece.x;
      paper.y = random(44, 49);
      paper.width = random(3, 7);
      paper.height = 2;
      paper.color = piece.color;
      paper.expiresAt = now + random(25000, 75000);
      paper.active = true;
      break;
    }
    piece.active = false;
  }
  for (GroundConfetti &paper : groundConfetti)
    if (paper.active && (int32_t)(now - paper.expiresAt) >= 0) paper.active = false;
}

static void drawGroundConfetti(TFT_eSPI &area, uint32_t now) {
  int yOffset = sceneSpriteReady ? 0 : 190;
  for (GroundConfetti &paper : groundConfetti) {
    if (!paper.active) continue;
    int y = paper.y + yOffset;
    area.fillRect(paper.x, y, paper.width, paper.height, paper.color);
  }
}

static void drawBirthdayHat(TFT_eSprite &g) {
  uint16_t purple = tft->color565(125, 105, 190);
  uint16_t pink = tft->color565(225, 125, 150);
  uint16_t gold = tft->color565(245, 205, 110);
  g.fillTriangle(108, 48, 128, 48, 118, 20, purple);
  g.fillTriangle(108, 48, 118, 48, 118, 20, pink);
  g.fillRoundRect(106, 44, 24, 6, 3, gold);
  g.drawLine(114, 43, 118, 21, tft->color565(250, 225, 165));
  g.fillCircle(118, 18, 4, pink);
  g.fillCircle(117, 17, 2, gold);
}

static void drawWinterAccessories(uint8_t type, TFT_eSprite &g) {
  uint16_t fabric = tft->color565(70, 125, 165);
  uint16_t trim = tft->color565(205, 225, 225);
  if (type == 1 || type == 2) {
    g.fillSmoothRoundRect(101, 31, 34, 21, 12, fabric, TFT_BLACK);
    g.fillRoundRect(99, 45, 38, 7, 3, trim);
    for (int x = 106; x <= 130; x += 8)
      g.drawLine(x, 39, x, 45, tft->color565(100, 155, 190));
    g.fillCircle(118, 26, 6, trim);
    g.fillCircle(118, 26, 3, TFT_WHITE);
  }
  showEarMuffs = type == 0 || type == 2;
}

static void drawChristmasOrnaments(TFT_eSprite &g, uint32_t now) {
  static const int16_t bx[4] = {8, 26, 190, 207};
  static const uint8_t length[4] = {14, 27, 22, 11};
  static const uint8_t colors[4][3] = {{225, 50, 60}, {240, 200, 80}, {70, 130, 220}, {60, 185, 110}};
  uint16_t thread = tft->color565(190, 190, 200), gold = tft->color565(240, 200, 80);
  for (int i = 0; i < 4; i++) {
    int x = bx[i] + (int)(1.5f * sinf(now / 900.0f + i * 1.7f));
    g.drawLine(x, 0, x, length[i], thread);
    g.fillRect(x - 1, length[i], 3, 3, gold);
    g.fillCircle(x, length[i] + 9, 6, tft->color565(colors[i][0], colors[i][1], colors[i][2]));
    g.fillCircle(x - 2, length[i] + 7, 1, TFT_WHITE);
  }
}

static void drawThreeKingsStar(TFT_eSprite &g, uint32_t now) {
  int r = 6 + (int)(2 * sinf(now / 350.0f));
  uint16_t y = tft->color565(255, 225, 90), p = tft->color565(150, 130, 70);
  g.drawLine(172 - 26, 16 + 14, 172, 16, p);                   // Trail.
  g.drawLine(172 - 18, 16 + 10, 172, 16, p);
  g.drawLine(172, 16 - r, 172, 16 + r, y);
  g.drawLine(172 - r, 16, 172 + r, 16, y);
  g.drawLine(172 - r / 2, 16 - r / 2, 172 + r / 2, 16 + r / 2, y);
  g.drawLine(172 + r / 2, 16 - r / 2, 172 - r / 2, 16 + r / 2, y);
  g.fillCircle(172, 16, 2, TFT_WHITE);
}

// Decorations for local scenes in the top strip (214x50 sprite at x=42).
static void drawSceneHeader(TFT_eSprite &g, uint32_t now) {
  if (christmasActive) drawChristmasOrnaments(g, now);
  if (christmasActive && threeKingsDay) drawThreeKingsStar(g, now);
  if (mood == SURPRISED) {
    g.setTextDatum(MC_DATUM);
    g.setTextPadding(0);
    g.setTextSize(1);
    g.setTextColor(tft->color565(255, 210, 90), TFT_BLACK);
    g.drawString("!", 107, 26, 4);
  }
  if (scene == SCENE_MUSIC) {
    static const uint8_t rgb[3][3] = {{255, 150, 190}, {140, 210, 255}, {255, 225, 145}};
    float t = (now - sceneStartedAt) / 1000.0f;
    for (int i = 0; i < 3; i++) {
      float f = fmodf(t * 0.55f + i * 0.33f, 1.0f);             // Moves upward from 0 to 1.
      int y = 46 - (int)(f * 40);
      int x = 30 + i * 70 + (int)(7 * sinf(t * 2.0f + i * 2.0f));
      uint16_t c = tft->color565(rgb[i][0], rgb[i][1], rgb[i][2]);
      g.fillCircle(x, y, 3, c);
      g.drawLine(x + 3, y, x + 3, y - 11, c);
      g.drawLine(x + 3, y - 11, x + 8, y - 8, c);
      g.drawLine(x + 3, y - 10, x + 8, y - 7, c);
    }
  }
  if (scene == SCENE_THINKING) {
    uint32_t dt = now - sceneStartedAt;
    uint16_t c = tft->color565(170, 185, 215);
    int n = (dt / 450) % 4;                                    // 0 to 3 dots.
    if (n > 0) g.fillCircle(140, 40, 2, c);
    if (n > 1) g.fillCircle(152, 31, 3, c);
    if (n > 2) g.fillCircle(167, 20, 4, c);
    if (dt > 3000) {                                           // An idea!
      uint16_t yellow = tft->color565(255, 225, 90);
      g.fillCircle(182, 16, 8, yellow);
      g.fillRect(178, 24, 9, 4, tft->color565(150, 150, 160));
      g.drawLine(182, 2, 182, 0, yellow);
      g.drawLine(170, 8, 167, 5, yellow);
      g.drawLine(194, 8, 197, 5, yellow);
    }
  }
}

static void drawHeader(uint32_t now, bool birthday, bool winter,
                            uint8_t winterAccessoryType) {
  if (!headerSpriteReady) return;
  headerSprite->fillSprite(TFT_BLACK);
  if (mood == ASLEEP) {
    headerSprite->setTextDatum(TL_DATUM);
    headerSprite->setTextPadding(0);
    headerSprite->setTextSize(1);
    headerSprite->setTextColor(tft->color565(70, 90, 140), TFT_BLACK);
    headerSprite->drawString("z", 163, 30, 2);
    headerSprite->drawString("Z", 180, 10, 4);
  }
  if (birthday) drawBirthdayHat(*headerSprite);
  if (winter) drawWinterAccessories(winterAccessoryType, *headerSprite);

  if ((int32_t)(now - hangingDecorationsEndAt) < 0) {
    for (uint8_t i = 0; i < hangingDecorationCount; i++) {
      int x = hangingDecorations[i].x - 42;
      int length = hangingDecorations[i].length;
      uint16_t c = hangingDecorations[i].color;
      headerSprite->drawLine(x, 0, x, length, c);
      headerSprite->fillRect(x - 2, length, 5, 4, c);
      headerSprite->drawLine(x - 1, length + 1, x + 1, length + 1, TFT_WHITE);
    }
  } else {
    hangingDecorationCount = 0;
  }

  for (const Confetti &piece : confettiPieces) {
    if (!piece.active) continue;
    int x1 = piece.x > 42 ? piece.x : 42;
    int y1 = piece.y > 0 ? piece.y : 0;
    int x2 = piece.x + piece.width < 256 ? piece.x + piece.width : 256;
    int y2 = piece.y + piece.height < 50 ? piece.y + piece.height : 50;
    if (x1 < x2 && y1 < y2)
      headerSprite->fillRect(x1 - 42, y1, x2 - x1, y2 - y1, piece.color);
  }
  drawSceneHeader(*headerSprite, now);
  headerSprite->pushSprite(42, 0);
}

static void drawConfettiOnSprite(TFT_eSprite &sprite, int originX, int originY,
                                   int width, int height) {
  for (const Confetti &piece : confettiPieces) {
    if (!piece.active) continue;
    int x1 = piece.x > originX ? piece.x : originX;
    int y1 = piece.y > originY ? piece.y : originY;
    int x2 = piece.x + piece.width < originX + width
               ? piece.x + piece.width : originX + width;
    int y2 = piece.y + piece.height < originY + height
               ? piece.y + piece.height : originY + height;
    if (x1 < x2 && y1 < y2)
      sprite.fillRect(x1 - originX, y1 - originY, x2 - x1, y2 - y1, piece.color);
  }
}

static void drawSpecialDates(uint32_t now) {
  static int dayKey = -1;
  static bool birthday;
  static bool anniversary;
  static bool winter;
  static uint8_t winterAccessoryType;
  static time_t winterStart;
  static time_t winterEnd;
  static time_t nextEvent;
  static uint8_t remainingEvents;
  static uint32_t nextDemoEvent;
  static uint8_t remainingVisits;
  static time_t nextVisit;

#if ANIMATION_DEMO
  birthday = true;
  winter = true;
  winterAccessoryType = 2;
  christmasActive = true;
  if (!nextDemoEvent) nextDemoEvent = now + random(1500, 4000);
  if ((int32_t)(now - nextDemoEvent) >= 0) {
    startConfettiShower(now);
    static bool alterna;
    alterna = !alterna;
    visitorType = alterna ? 1 : 2;
    threeKingsDay = !alterna;
    visitorStartedAt = now;
    nextDemoEvent = now + random(12000, 24000);
  }
#else
  time_t epoch = time(nullptr);
  if (epoch > 1700000000) {
    struct tm local;
    localtime_r(&epoch, &local);
    int currentDayKey = (local.tm_year + 1900) * 400 + local.tm_yday;
    if (currentDayKey != dayKey) {
      dayKey = currentDayKey;
      birthday = (local.tm_mon == 6 && local.tm_mday == BIRTHDAY_JULY_DAY) ||
                   (local.tm_mon == 7 && local.tm_mday == BIRTHDAY_AUGUST_DAY);
      anniversary = local.tm_mday == ANNIVERSARY_DAY;
      winter = WINTER_ACCESSORIES &&
                 (local.tm_mon == WINTER_START_MONTH || local.tm_mon == 0 ||
                  local.tm_mon == WINTER_END_MONTH);
      nextEvent = 0;
      remainingEvents = birthday ? random(2, 5) : 0;
      christmasActive = CHRISTMAS_ACTIVE &&
                      ((local.tm_mon == 11 && local.tm_mday >= CHRISTMAS_START_DAY) ||
                       (local.tm_mon == 0 && local.tm_mday <= 7));
      christmasDay = local.tm_mon == 11 && local.tm_mday == 25;
      threeKingsDay = local.tm_mon == 0 && local.tm_mday == 6;
      remainingVisits = (christmasDay || threeKingsDay) ? 3 : 0;   // Three visits per day at random times.
      nextVisit = 0;
      if (winter) {
        struct tm startPoint = local;
        startPoint.tm_hour = random(8, 20);
        startPoint.tm_min = random(0, 60);
        startPoint.tm_sec = 0;
        winterStart = mktime(&startPoint);
        winterEnd = winterStart + (time_t)random(2, 6) * 3600;
        winterAccessoryType = random(0, 3);
      } else {
        winterStart = 0;
        winterEnd = 0;
      }
    }

    if (birthday && remainingEvents && !nextEvent) {
      int currentMinute = local.tm_hour * 60 + local.tm_min;
      int first = currentMinute + 45;
      if (first < 8 * 60) first = 8 * 60;
      int last = 21 * 60;
      if (first <= last) {
        struct tm event = local;
        int minute = random(first, last + 1);
        event.tm_hour = minute / 60;
        event.tm_min = minute % 60;
        event.tm_sec = 0;
        nextEvent = mktime(&event);
      } else {
        remainingEvents = 0;
      }
    }
    if (birthday && nextEvent && epoch >= nextEvent) {
      startConfettiShower(now);
      remainingEvents--;
      nextEvent = 0;
    }
    if (remainingVisits && !nextVisit) {
      int currentMinute = local.tm_hour * 60 + local.tm_min;
      int first = currentMinute + 20;
      if (first < 9 * 60) first = 9 * 60;
      int last = 21 * 60;
      if (first <= last) {
        struct tm event = local;
        int minute = random(first, last + 1);
        event.tm_hour = minute / 60;
        event.tm_min = minute % 60;
        event.tm_sec = 0;
        nextVisit = mktime(&event);
      } else {
        remainingVisits = 0;
      }
    }
    if (remainingVisits && nextVisit && epoch >= nextVisit) {
      visitorType = threeKingsDay ? 2 : 1;
      visitorStartedAt = now;
      remainingVisits--;
      nextVisit = 0;
    }
    winter = winter && epoch >= winterStart && epoch < winterEnd;
  } else {
    birthday = false;
    anniversary = false;
    winter = false;
    christmasActive = christmasDay = threeKingsDay = false;
    visitorType = 0;
  }
#endif

  showEarMuffs = winter && (winterAccessoryType == 0 || winterAccessoryType == 2);
  drawHeader(now, birthday, winter, winterAccessoryType);

#if !ANIMATION_DEMO
  if (anniversary) {
    int pulse = (sinf(now / 2800.0f) > 0.85f) ? 4 : 3;
    drawHeart(*tft, 292, 22, pulse, tft->color565(125, 65, 80));
  }
#endif
}

static void drawEye(int lado, float totalClosure, uint32_t now) {
  spr->fillSprite(TFT_BLACK);

  if (mood == ASLEEP) {
    int h = 5 + (int)(2 * sinf(now / 600.0f));            // Breathing.
    spr->fillSmoothRoundRect(CX - 40, CY - h / 2, 80, h, h / 2, EYE_SLEEP, TFT_BLACK);
  } else {
    float resp = 1.0f + 0.015f * sinf(now / 700.0f);
    int height = (int)(120 * openness * (1.0f - totalClosure) * resp);
    if (height < 6) height = 6;
    int rad = height / 2 < 34 ? height / 2 : 34;
    spr->fillSmoothRoundRect(CX - 52, CY - height / 2, 104, height, rad, EYE_WHITE, TFT_BLACK);

    if (height > 46 && scene == SCENE_HEARTS) {                 // Heart-shaped pupils.
      int r = 17 + (int)(3 * sinf(now / 190.0f));
      int hx = CX + (int)px / 2, hy = CY + (int)py / 2;
      drawHeart(*spr, hx, hy - r, r, tft->color565(255, 80, 140));
      spr->fillSmoothCircle(hx - r / 2, hy - r / 2, 3, TFT_WHITE, tft->color565(255, 80, 140));
    } else if (height > 46 && scene == SCENE_DIZZY) {               // Spiral eyes.
      float rot = now / 230.0f * (lado == 0 ? 1.0f : -1.0f);
      for (float a = 0; a < 12.5f; a += 0.3f) {
        float rr = a * 3.6f;
        spr->fillCircle(CX + (int)(rr * cosf(a + rot)), CY + (int)(rr * sinf(a + rot)), 2, EYE_IRIS);
      }
    } else if (height > 46) {
      int r = (int)(26 * pupil);
      if (r > height / 3) r = height / 3;
      int maxY = height / 2 - r - 4;
      int x = CX + (int)px + (lado == 0 ? (int)crossEyeOffset : -(int)crossEyeOffset);
      int y = CY + constrain((int)py, -maxY, maxY);
      spr->fillSmoothCircle(x, y, r, EYE_IRIS, EYE_WHITE);
      spr->fillSmoothCircle(x, y, (int)(r * 0.55f), EYE_PUPIL, EYE_IRIS);
      spr->fillSmoothCircle(x + (int)(r * 0.35f), y - (int)(r * 0.35f), (int)(r * 0.28f) + 1, TFT_WHITE, EYE_IRIS);
      spr->fillSmoothCircle(x - (int)(r * 0.30f), y + (int)(r * 0.30f), (int)(r * 0.12f) + 1, TFT_WHITE, EYE_PUPIL);
    }

    int top = CY - height / 2;
    if (eyelid > 0.01f)                                        // Sleepy eyelid.
      spr->fillRect(0, 0, W, top + (int)(eyelid * height), TFT_BLACK);
    if (tilt > 0.01f) {                                         // Angry brow.
      int d = (int)(tilt * CY);
      if (lado == 0) spr->fillTriangle(0, 0, W, 0, W, d, TFT_BLACK);
      else           spr->fillTriangle(0, 0, W, 0, 0, d, TFT_BLACK);
    }
    if (happiness > 0.01f)                                          // Cheeks: eyes form an arc.
      spr->fillCircle(CX, CY + 75 + (int)((1.0f - happiness) * 80), 75, TFT_BLACK);
  }
  if (showEarMuffs) {
    int x = lado == 0 ? 2 : 108;
    uint16_t fabric = tft->color565(70, 125, 165);
    uint16_t trim = tft->color565(205, 225, 225);
    spr->fillSmoothRoundRect(x, 43, 20, 38, 9, fabric, TFT_BLACK);
    spr->fillSmoothRoundRect(x + 4, 48, 12, 28, 6, trim, fabric);
  }
  drawConfettiOnSprite(*spr, POS_X[lado], POS_Y, W, H);
  spr->pushSprite(POS_X[lado], POS_Y + eyeBounceY);
}

static void drawMouthCurve(TFT_eSPI &g, int cx, int cy, int w, int height, uint16_t c) {
  int ax = cx - w, ay = cy;
  for (int i = -w + 1; i <= w; i++) {
    float u = (float)i / w;
    int y = cy + (int)(height * (1.0f - u * u));
    g.drawLine(ax, ay, cx + i, y, c);
    g.drawLine(ax, ay + 1, cx + i, y + 1, c);
    ax = cx + i; ay = y;
  }
}

// Mouths and tongues for the newer moods and local scenes (bottom strip).
static void drawExtraMouth(TFT_eSPI &g, int baseY, uint32_t now) {
  uint16_t labio = tft->color565(225, 90, 115);
  uint16_t interior = tft->color565(42, 8, 18);
  uint16_t tongue = tft->color565(235, 75, 110);
  uint16_t mutedPink = tft->color565(175, 125, 135);
  bool unobstructed = scene == SCENE_NONE || scene == SCENE_HEARTS;

  if (mood == HAPPY && unobstructed) {
    drawMouthCurve(g, 160, baseY + 12, 14, 7, labio);
  } else if ((mood == IN_LOVE || mood == AFFECTION) && unobstructed) {
    drawMouthCurve(g, 160, baseY + 16, 10, 5, labio);
    g.fillSmoothCircle(83, baseY + 8, 6, tft->color565(190, 70, 100), TFT_BLACK);   // Blush.
    g.fillSmoothCircle(237, baseY + 8, 6, tft->color565(190, 70, 100), TFT_BLACK);
  } else if (mood == ANGRY && unobstructed) {
    drawMouthCurve(g, 160, baseY + 24, 12, -6, labio);
  } else if (mood == TEASING) {
    float s = sinf(now / 120.0f);
    int tx = 160 + (int)(5 * s), th = 17 + (int)(4 * sinf(now / 120.0f + 1.0f));
    drawMouthCurve(g, 160, baseY + 10, 16, 5, labio);
    g.fillSmoothRoundRect(tx - 7, baseY + 13, 14, th, 6, tongue, TFT_BLACK);
    g.drawLine(tx, baseY + 15, tx, baseY + 9 + th, tft->color565(180, 45, 80));
  } else if (mood == LAUGHING) {
    int h = 22 + (int)(6 * fabsf(sinf(now / 110.0f)));
    int y = baseY + 6;
    g.fillSmoothRoundRect(142, y, 36, h, 10, interior, TFT_BLACK);
    g.fillRect(146, y + 1, 28, 4, tft->color565(245, 245, 245));
    g.fillSmoothCircle(160, y + h - 6, 6, tongue, interior);
  } else if (mood == KISSING) {
    g.fillSmoothCircle(160, baseY + 14, 6, labio, TFT_BLACK);
    g.fillSmoothCircle(160, baseY + 14, 2, interior, labio);
    for (int k = 0; k < 2; k++) {                                   // Flying kisses.
      float f = fmodf(now / 1500.0f + k * 0.5f, 1.0f);
      int hx = 160 + (k ? -1 : 1) * (int)(f * 130);
      int hy = baseY + 14 - (int)(8 * sinf(f * 3.14159f));
      int r = 2 + (int)(f * 5);
      drawHeart(g, hx, hy - r, r, tft->color565(255, 120, 165));
    }
  } else if (mood == LICKING) {
    drawMouthCurve(g, 160, baseY + 12, 14, 6, labio);
    g.fillSmoothCircle(160 + (int)(12 * sinf(now / 230.0f)), baseY + 21, 4, tongue, TFT_BLACK);
  }

  if (scene == SCENE_MUSIC) {                                    // Singing.
    int h = 4 + (int)(11 * fabsf(sinf(now / 170.0f)));
    g.fillSmoothRoundRect(151, baseY + 10, 18, h, h / 2 < 8 ? h / 2 : 8, interior, TFT_BLACK);
    if (h > 10) g.fillSmoothCircle(160, baseY + 7 + h, 4, tongue, interior);
  } else if (scene == SCENE_FLY) {                              // Catches the fly with its tongue.
    float t = flyTime(now);
    int fx = flyX(t), fy = baseY + flyY(t);
    g.fillSmoothRoundRect(153, baseY + 9, 14, 14, 7, interior, TFT_BLACK);
    if (abs(fx - 160) < 40) {
      for (int o = -1; o <= 1; o++) g.drawLine(160 + o, baseY + 16, fx + o, fy, tongue);
      g.fillSmoothCircle(fx, fy, 3, tongue, TFT_BLACK);
    }
  } else if (scene == SCENE_THINKING) {
    g.drawLine(152, baseY + 21, 166, baseY + 17, mutedPink);
  } else if (scene == SCENE_ROLLING) {
    g.drawLine(152, baseY + 20, 168, baseY + 20, mutedPink);
  } else if (scene == SCENE_CROSSED_EYES) {
    g.fillSmoothRoundRect(155, baseY + 10, 10, 15, 5, tongue, TFT_BLACK);
    g.drawLine(160, baseY + 12, 160, baseY + 21, tft->color565(180, 45, 80));
  } else if (scene == SCENE_DIZZY) {
    int ay = baseY + 18;
    for (int i = -16; i < 16; i++) {
      int y0 = baseY + 18 + (int)(3 * sinf(i * 0.55f + now / 90.0f));
      g.drawLine(160 + i, ay, 161 + i, y0, mutedPink);
      ay = y0;
    }
  }
}

static void drawChristmasTree(TFT_eSPI &g, int x, int baseY, uint32_t now) {
  int by = baseY + 49;
  uint16_t green = tft->color565(30, 125, 60), lightGreen = tft->color565(45, 155, 80);
  g.fillRect(x - 4, by - 6, 8, 6, tft->color565(110, 70, 35));
  g.fillTriangle(x - 22, by - 5, x + 22, by - 5, x, by - 26, green);
  g.fillTriangle(x - 18, by - 19, x + 18, by - 19, x, by - 37, lightGreen);
  g.fillTriangle(x - 13, by - 31, x + 13, by - 31, x, by - 45, green);
  int star = 3 + (((now / 500) & 1) ? 1 : 0);
  g.fillCircle(x, by - 46, star, tft->color565(255, 225, 90));
  static const int8_t lx[9] = {-14, 13, -4, 5, -10, 10, 0, -6, 4};
  static const int8_t ly[9] = {-9, -10, -17, -21, -24, -26, -33, -30, -38};
  static const uint8_t colors[4][3] = {{255, 70, 80}, {255, 225, 90}, {90, 160, 255}, {255, 140, 200}};
  for (int i = 0; i < 9; i++) {
    bool on = ((now / 450) + i) % 2 == 0;
    const uint8_t *c = colors[i % 4];
    uint16_t color = on ? tft->color565(c[0], c[1], c[2]) : tft->color565(c[0] / 4, c[1] / 4, c[2] / 4);
    g.fillCircle(x + lx[i], by + ly[i], 2, color);
  }
  g.fillRect(x + 25, by - 8, 9, 8, tft->color565(200, 50, 60));                  // Gifts.
  g.drawLine(x + 29, by - 8, x + 29, by - 1, tft->color565(245, 205, 110));
  g.fillRect(x + 35, by - 6, 7, 6, tft->color565(70, 130, 220));
  g.drawLine(x + 38, by - 6, x + 38, by - 1, tft->color565(245, 245, 245));
}

static void drawCharacter(TFT_eSPI &g, int x, int baseY, uint32_t now, bool king, uint8_t idx) {
  static const uint8_t kingOutfitColors[3][3] = {{130, 70, 170}, {40, 130, 120}, {170, 40, 60}};
  static const uint8_t kingBeardColors[3][3] = {{235, 235, 235}, {125, 85, 45}, {35, 28, 28}};
  static const uint8_t giftColors[3][3] = {{245, 205, 110}, {110, 190, 235}, {235, 120, 150}};
  int by = baseY + 48 - (int)(2 * fabsf(sinf(now / 150.0f + idx * 1.3f)));
  uint16_t clothing = king ? tft->color565(kingOutfitColors[idx][0], kingOutfitColors[idx][1], kingOutfitColors[idx][2])
                      : tft->color565(200, 30, 40);
  uint16_t beard = king ? tft->color565(kingBeardColors[idx][0], kingBeardColors[idx][1], kingBeardColors[idx][2])
                       : tft->color565(240, 240, 240);
  uint16_t skin = (king && idx == 2) ? tft->color565(125, 80, 50) : tft->color565(240, 200, 170);
  uint16_t gold = tft->color565(245, 205, 110);
  uint16_t white = tft->color565(245, 245, 245);

  g.fillRect(x - 7, by - 4, 6, 4, tft->color565(40, 30, 30));                  // Boots.
  g.fillRect(x + 1, by - 4, 6, 4, tft->color565(40, 30, 30));
  g.fillRoundRect(x - 10, by - 24, 20, 21, 5, clothing);                           // Body.
  if (!king) g.fillRect(x - 1, by - 22, 2, 12, white);                         // Trim.
  g.fillRect(x - 10, by - 10, 20, 3, tft->color565(30, 25, 25));               // Belt.
  g.fillRect(x - 2, by - 11, 4, 5, gold);
  g.fillCircle(x, by - 30, 6, skin);                                           // Head.
  g.fillRoundRect(x - 6, by - 29, 12, 9, 4, beard);                            // Beard.
  g.fillCircle(x - 2, by - 31, 1, tft->color565(30, 30, 40));                  // Eyes.
  g.fillCircle(x + 2, by - 31, 1, tft->color565(30, 30, 40));
  if (!king) {                                                                  // Hat.
    g.fillTriangle(x - 7, by - 34, x + 7, by - 34, x + 5, by - 46, tft->color565(200, 30, 40));
    g.fillRect(x - 8, by - 35, 16, 3, white);
    g.fillCircle(x + 5, by - 46, 2, white);
    g.fillCircle(x + 14, by - 12, 8, tft->color565(140, 90, 40));              // Sack.
    g.drawLine(x + 11, by - 19, x + 17, by - 19, gold);
  } else {                                                                     // Crown.
    g.fillRect(x - 6, by - 37, 12, 4, gold);
    g.fillTriangle(x - 6, by - 37, x - 3, by - 37, x - 5, by - 42, gold);
    g.fillTriangle(x - 2, by - 37, x + 2, by - 37, x, by - 43, gold);
    g.fillTriangle(x + 3, by - 37, x + 6, by - 37, x + 5, by - 42, gold);
    uint16_t c = tft->color565(giftColors[idx][0], giftColors[idx][1], giftColors[idx][2]);
    g.fillRect(x + 10, by - 14, 9, 9, c);                                      // Gift.
    g.drawLine(x + 14, by - 14, x + 14, by - 6, white);
  }
}

static void drawChristmasFooter(TFT_eSPI &g, uint32_t now) {
  int baseY = sceneSpriteReady ? 0 : 190;
  if (christmasActive) drawChristmasTree(g, 32, baseY, now);
  if (!visitorType) return;
  uint32_t dt = now - visitorStartedAt;
  if (dt >= 9000) { visitorType = 0; return; }
  int x = 345 - (int)(dt * 0.055f);
  if (visitorType == 1) drawCharacter(g, x, baseY, now, false, 0);
  else for (uint8_t i = 0; i < 3; i++) drawCharacter(g, x + i * 42, baseY, now, true, i);
}

void eyesInit(TFT_eSPI &screen) {
  tft = &screen;
  EYE_WHITE = tft->color565(245, 245, 255);
  EYE_IRIS   = tft->color565(IRIS_RGB);
  EYE_PUPIL = tft->color565(PUPIL_RGB);
  EYE_SLEEP  = tft->color565(0, 70, 110);

  spr = new TFT_eSprite(tft);
  spr->setColorDepth(EYE_BITS);
  if (!spr->createSprite(W, H)) Serial.println("Sin RAM para el sprite (prueba EYE_BITS 8)");

  sceneSprite = new TFT_eSprite(tft);
  sceneSprite->setColorDepth(16);
  sceneSpriteReady = sceneSprite->createSprite(320, 50) != nullptr;
  if (!sceneSpriteReady) Serial.println("Sin RAM para el sprite inferior; se dibujaran los objetos directamente");

  bookSprite = new TFT_eSprite(tft);
  bookSprite->setColorDepth(16);
  bookSpriteReady = bookSprite->createSprite(160, 45) != nullptr;
  if (!bookSpriteReady) Serial.println("Sin RAM para girar el texto del libro");

  headerSprite = new TFT_eSprite(tft);
  headerSprite->setColorDepth(16);
  headerSpriteReady = headerSprite->createSprite(214, 50) != nullptr;
  if (!headerSpriteReady) Serial.println("Sin RAM para la cabecera de la mascota");
}

void eyesEnter() {
  scene = SCENE_NONE;
  requestedMood = mood;
  closure = 1;                                   // Opens smoothly.
  const MoodProfile &p = MOOD_PROFILES[mood];
  openness = p.openness; happiness = p.happiness; tilt = p.tilt; eyelid = p.eyelid; pupil = p.pupil;
  blinking = false;
  nextBlinkAt = millis() + 2500;
  nextLookAt = 0;
  tFrame = 0;
  decorateEyes();
}

void setMood(Mood a) {
  requestedMood = a;
  scene = SCENE_NONE;
}

void readBook(uint32_t duration) {
  scene = SCENE_BOOK;
  sceneEndsAt = millis() + duration;
  targetX = 0;
  targetY = 12;
}

void playBall(uint32_t duration) {
  scene = SCENE_BALL;
  sceneEndsAt = millis() + duration;
}

void showHearts(uint32_t duration) {
  scene = SCENE_HEARTS;
  sceneEndsAt = millis() + duration;
  heartsStartedAt = millis();
  targetX = 0;
  targetY = 0;
}

void eat(uint32_t duration) {
  scene = SCENE_EATING;
  sceneEndsAt = millis() + duration;
  targetX = 0;
  targetY = 12;
}

void drinkCoffee(uint32_t duration) {
  scene = SCENE_COFFEE;
  sceneEndsAt = millis() + duration;
  targetX = 0;
  targetY = 10;
}

void wink() {
  if (mood == ASLEEP || requestedMood != mood) return;
  winkSide = random(2);
  winkStartedAt = millis();
}

void lookAround(uint32_t duration) {
  scene = SCENE_LOOKING;
  sceneEndsAt = millis() + duration;
  sceneStartedAt = millis();
}

void followFly(uint32_t duration) {
  scene = SCENE_FLY;
  sceneEndsAt = millis() + duration;
  sceneStartedAt = millis();
}

void playMusic(uint32_t duration) {
  scene = SCENE_MUSIC;
  sceneEndsAt = millis() + duration;
  sceneStartedAt = millis();
}

void think(uint32_t duration) {
  scene = SCENE_THINKING;
  sceneEndsAt = millis() + duration;
  sceneStartedAt = millis();
}

void rollEyes(uint32_t duration) {
  scene = SCENE_ROLLING; sceneEndsAt = millis() + duration; sceneStartedAt = millis();
}

void crossEyes(uint32_t duration) {
  scene = SCENE_CROSSED_EYES; sceneEndsAt = millis() + duration; sceneStartedAt = millis();
}

void showDizziness(uint32_t duration) {
  scene = SCENE_DIZZY; sceneEndsAt = millis() + duration; sceneStartedAt = millis();
}

bool isEyeAnimationActive() {
  return scene != SCENE_NONE &&
         (int32_t)(millis() - sceneEndsAt) < 0;
}

void lookAt(int sx, int sy) {
  targetX = constrain((sx - 160) * 18 / 160, -18, 18);
  targetY = constrain((sy - 140) * 14 / 100, -14, 14);
  nextLookAt = millis() + 1200;
}

void updateEyes() {
  uint32_t now = millis();
  if (tFrame && now - tFrame < 33) return;     // ~30 fps
  float dt = tFrame ? (now - tFrame) / 1000.0f : 0.033f;
  if (dt > 0.1f) dt = 0.1f;
  tFrame = now;
  updateConfetti(now);

  // Mood change: close, switch, then open.
  bool changingMood = (requestedMood != mood);
  closure = smoothApproach(closure, changingMood ? 1.0f : 0.0f, 16.0f * dt);
  if (changingMood && closure > 0.92f) {
    mood = requestedMood;
    decorateEyes();
  }

  const MoodProfile &p = MOOD_PROFILES[mood];
  float k = 9.0f * dt;
  openness = smoothApproach(openness, p.openness, k);
  happiness    = smoothApproach(happiness,    p.happiness,    k);
  tilt     = smoothApproach(tilt,     p.tilt,     k);
  eyelid  = smoothApproach(eyelid,  p.eyelid,  k);
  pupil   = smoothApproach(pupil,   p.pupil,   k);

  if (scene != SCENE_NONE && (int32_t)(now - sceneEndsAt) >= 0)
    scene = SCENE_NONE;

  // Gaze.
  if (scene == SCENE_BOOK) {
    targetX = 0;
    targetY = 13;
  } else if (scene == SCENE_BALL) {
    int ballX = 160 + (int)(112 * sinf(now / 500.0f));
    targetX = constrain((ballX - 160) * 18 / 160, -18, 18);
    targetY = 13;
  } else if (scene == SCENE_EATING || scene == SCENE_COFFEE) {
    targetX = 0;
    targetY = 13;
  } else if (scene == SCENE_LOOKING) {
    static const int8_t rutaX[] = {-17, -17, 0, 17, 17, 0};
    static const int8_t rutaY[] = {-4, 4, 0, -4, 4, 0};
    int step = ((now - sceneStartedAt) / 650) % 6;
    targetX = rutaX[step];
    targetY = rutaY[step];
  } else if (scene == SCENE_FLY) {
    targetX = constrain((flyX(flyTime(now)) - 160) * 18 / 160, -18, 18);
    targetY = 13;
  } else if (scene == SCENE_MUSIC) {
    targetX = 11 * sinf((now - sceneStartedAt) / 420.0f);
    targetY = -4;
  } else if (scene == SCENE_THINKING) {
    targetX = 15;
    targetY = -12;
  } else if (scene == SCENE_ROLLING) {
    float t = (now - sceneStartedAt) / 1000.0f;
    targetX = 16 * cosf(t * 5.5f);
    targetY = 11 * sinf(t * 5.5f);
  } else if (scene == SCENE_CROSSED_EYES || scene == SCENE_DIZZY) {
    targetX = 0;
    targetY = 2;
  } else
  if (now > nextLookAt) {
    if (random(10) < 3) { targetX = 0; targetY = 0; }
    else { targetX = random(-18, 19); targetY = random(-14, 15); }
    nextLookAt = now + random(800, 3000);
  }
  px = smoothApproach(px, targetX, 12.0f * dt);
  py = smoothApproach(py, targetY, 12.0f * dt);
  crossEyeOffset = smoothApproach(crossEyeOffset, scene == SCENE_CROSSED_EYES ? 15.0f : 0.0f, 12.0f * dt);
  eyeBounceY = (mood == LAUGHING) ? -(int)(3 * fabsf(sinf(now / 110.0f))) : 0;

  // Blink (sometimes double).
  float blink = 0;
  if (mood != ASLEEP) {
    if (!blinking && now > nextBlinkAt) { blinking = true; blinkStartedAt = now; }
    if (blinking) {
      float t = (now - blinkStartedAt) / 180.0f;
      if (t >= 1) {
        blinking = false;
        nextBlinkAt = now + (random(10) < 2 ? 250 : random(2500, 6000));
      } else blink = sinf(t * 3.14159f);
    }
  }
  float total = blink > closure ? blink : closure;
  float total0 = total, total1 = total;
  if (winkSide >= 0) {
    float t = (now - winkStartedAt) / 450.0f;
    if (t >= 1) winkSide = -1;
    else {
      float g = sinf(t * 3.14159f) * 1.6f;                     // Stays closed briefly.
      if (g > 1) g = 1;
      if (winkSide == 0 && g > total0) total0 = g;
      if (winkSide == 1 && g > total1) total1 = g;
    }
  }
  drawEye(0, total0, now);
  drawEye(1, total1, now);

  TFT_eSPI &area = sceneSpriteReady ? *sceneSprite : *tft;
  if (sceneSpriteReady) sceneSprite->fillSprite(TFT_BLACK);
  else tft->fillRect(0, 190, 320, 50, TFT_BLACK);
  const int baseY = sceneSpriteReady ? 0 : 190;
  if (mood == YAWNING) {
    float mouthOpenness = 0.5f + 0.5f * sinf(now / 180.0f);
    int width = 24 + (int)(12 * mouthOpenness);
    int height = 25 + (int)(17 * mouthOpenness);
    uint16_t mouth = tft->color565(42, 8, 18);
    int x = 160 - width / 2;
    int y = sceneSpriteReady ? 4 : 194;
    area.fillSmoothRoundRect(x, y, width, height, width / 2, mouth, TFT_BLACK);
    area.fillSmoothRoundRect(160 - width / 3, y + height * 2 / 3,
                             2 * width / 3, height / 4, height / 8,
                             tft->color565(225, 75, 105), mouth);
  } else if (mood == TONGUE_OUT) {
    uint16_t mouth = tft->color565(42, 8, 18);
    int y = sceneSpriteReady ? 9 : 199;
    area.fillSmoothRoundRect(151, y, 18, 9, 5, mouth, TFT_BLACK);
    area.fillSmoothRoundRect(156, y + 6, 8, 12, 4, tft->color565(235, 75, 110), mouth);
    area.drawLine(160, y + 12, 160, y + 16, tft->color565(180, 45, 80));
  } else if (mood == SURPRISED) {
    int y = sceneSpriteReady ? 6 : 196;
    area.fillSmoothRoundRect(151, y, 18, 24, 9, tft->color565(42, 8, 18), TFT_BLACK);
    area.fillSmoothRoundRect(154, y + 3, 12, 18, 6, tft->color565(120, 30, 50), tft->color565(42, 8, 18));
  } else if (mood == BORED) {
    uint16_t mouth = tft->color565(175, 125, 135);
    int y = sceneSpriteReady ? 22 : 212;
    area.drawLine(153, y, 160, y + 2, mouth);
    area.drawLine(160, y + 2, 167, y, mouth);
  } else if (scene == SCENE_BOOK) {
    uint16_t lid = tft->color565(90, 48, 28);
    uint16_t flap = tft->color565(225, 214, 180);
    int y = sceneSpriteReady ? 2 : 192;
    area.fillRoundRect(80, y, 160, 45, 3, lid);
    area.fillRoundRect(85, y, 70, 38, 2, flap);
    area.fillRoundRect(165, y, 70, 38, 2, flap);
    area.drawLine(160, y + 1, 160, y + 38, tft->color565(120, 100, 75));
    if (bookSpriteReady && sceneSpriteReady) {
      bookSprite->fillSprite(TFT_BLACK);
      bookSprite->setTextFont(1);
      bookSprite->setTextSize(1);
      bookSprite->setTextPadding(0);
      bookSprite->setTextDatum(TL_DATUM);
      bookSprite->setTextColor(tft->color565(60, 45, 35), TFT_BLACK);
      bookSprite->drawString("DERECHO", 10, 12);
      bookSprite->drawString("ADE", 10, 20);
      bookSprite->drawString("CONSTI", 10, 28);
      bookSprite->setTextFont(0);
      bookSprite->drawString("tqm @mortt3_", 10, 36);
      bookSprite->setTextDatum(MC_DATUM);
      bookSprite->setTextColor(tft->color565(150, 35, 30), TFT_BLACK);
      bookSprite->drawString("10", 120, 22, 1);
      bookSprite->pushRotated(sceneSprite, 180, TFT_BLACK);
    }
  } else if (scene == SCENE_BALL) {
    int x = 160 + (int)(112 * sinf(now / 500.0f));
    int y = (sceneSpriteReady ? 30 : 220) + (int)(5 * fabsf(sinf(now / 250.0f)));
    uint16_t color = tft->color565(190, 220, 45);
    area.fillSmoothCircle(x, y, 13, color, TFT_BLACK);
    uint16_t stitching = tft->color565(235, 245, 175);
    area.drawArc(x, y, 10, 8, 35, 145, stitching, TFT_BLACK);
    area.drawArc(x, y, 10, 8, 215, 325, stitching, TFT_BLACK);
    area.fillSmoothCircle(x - 4, y - 5, 3, tft->color565(225, 240, 115), TFT_BLACK);
  } else if (scene == SCENE_HEARTS) {
    float t = (now - heartsStartedAt) / 1000.0f;
    int y1 = 4 + (int)(2 * sinf(t * 1.1f));
    int y2 = 7 + (int)(2 * sinf(t * 0.9f + 2.1f));
    int y3 = 5 + (int)(2 * sinf(t * 1.0f + 4.0f));
    drawHeart(area, 116, y1, 7, tft->color565(255, 105, 160));
    drawHeart(area, 160, y2, 8, tft->color565(255, 150, 190));
    drawHeart(area, 204, y3, 6, tft->color565(255, 195, 215));
    area.fillSmoothCircle(136, 2 + (int)(2 * sinf(t * 1.3f)), 2,
                          tft->color565(255, 225, 145), TFT_BLACK);
    area.fillSmoothCircle(184, 3 + (int)(2 * sinf(t * 1.2f)), 2,
                          tft->color565(255, 225, 145), TFT_BLACK);
  } else if (scene == SCENE_FLY) {
    float t = flyTime(now);
    int baseY = sceneSpriteReady ? 0 : 190;
    for (int k = 3; k >= 1; k--) {                            // Trail.
      float tk = t - 0.06f * k;
      area.fillCircle(flyX(tk), baseY + flyY(tk), 1, tft->color565(60 + 20 * (3 - k), 60 + 20 * (3 - k), 80 + 20 * (3 - k)));
    }
    int x = flyX(t), y = baseY + flyY(t);
    int ala = ((now / 40) & 1) ? 5 : 2;
    uint16_t alaC = tft->color565(150, 180, 230);
    area.drawLine(x - 1, y - 1, x - 5, y - 1 - ala, alaC);
    area.drawLine(x + 1, y - 1, x + 5, y - 1 - ala, alaC);
    area.fillCircle(x, y, 2, tft->color565(220, 220, 230));
  } else if (scene == SCENE_EATING) {
    uint16_t plate = tft->color565(90, 155, 190);
    uint16_t border = tft->color565(165, 215, 230);
    int y = sceneSpriteReady ? 21 : 211;
    area.fillSmoothRoundRect(110, y, 100, 21, 8, plate, TFT_BLACK);
    area.drawRoundRect(113, y, 94, 15, 6, border);
    area.drawLine(118, y + 20, 202, y + 20, border);
    uint16_t food = tft->color565(160, 105, 50);
    area.fillCircle(139, y + 3, 4, food);
    area.fillCircle(152, y + 5, 4, food);
    area.fillCircle(166, y + 2, 4, food);
    area.fillCircle(180, y + 5, 4, food);
  } else if (scene == SCENE_COFFEE) {
    uint16_t cup = tft->color565(225, 225, 220);
    uint16_t coffee = tft->color565(105, 60, 35);
    int y = sceneSpriteReady ? 14 : 204;
    area.fillSmoothRoundRect(139, y, 42, 29, 5, cup, TFT_BLACK);
    area.fillRect(143, y + 3, 34, 6, coffee);
    area.drawCircle(183, y + 13, 8, cup);
    area.drawCircle(183, y + 13, 5, cup);
    area.drawLine(147, y - 5, 144, y - 10, tft->color565(160, 160, 160));
    area.drawLine(160, y - 5, 157, y - 10, tft->color565(160, 160, 160));
  }
  drawExtraMouth(area, baseY, now);
  drawChristmasFooter(area, now);
  drawGroundConfetti(area, now);
  if (sceneSpriteReady) {
    drawConfettiOnSprite(*sceneSprite, 0, 190, 320, 50);
    sceneSprite->pushSprite(0, 190);
  }
  drawSpecialDates(now);
}