#pragma once
#include "pet.h"   // Per-pet values: MQTT_ID, OTRA_ID, OTA_URL, PET_NAME, EYE_COLOR, RAW_*

#define FW_VERSION    "1.2.0"

#define TOUCH_CALIBRATION  0       // 1: calibrate using the four corners and center.

#define SCREEN_ROTATION      1     // 1 or 3 = landscape.
#define TOUCH_DEBUG  0     // 1: draw a point and print values to Serial.

// Timezone (POSIX format). Madrid daylight saving time is automatic.
// Can be changed remotely with the "tz ..." command.
#define DEFAULT_TIMEZONE "CET-1CEST,M3.5.0,M10.5.0/3"

// Autonomous routine: sleeps at night, gets sleepy beforehand, takes naps, and more.
#define AUTONOMOUS_LIFE   1
// A random time is selected within each window each day (minutes after midnight).
// A one-minute window (start == end) represents a fixed time.
#define SLEEP_WINDOW_START     (22 * 60 + 30)  // Sleep starts between 22:30...
#define SLEEP_WINDOW_END     (0 * 60 + 30)   // ...and 00:30.
#define WAKE_WINDOW_START  (7 * 60)        // Wake-up is between 07:00...
#define WAKE_WINDOW_END  (9 * 60)        // ...and 09:00.
#define SLEEPY_LEAD_MINUTES 30               // Minutes of sleepiness before bedtime.

// Optional daily nap at a random time within this window.
#define NAP_PROBABILITY 60           // Percentage of days with a nap (0 = never).
#define NAP_WINDOW_START        (15 * 60)    // 15:00
#define NAP_WINDOW_END        (17 * 60)    // 17:00
#define NAP_MIN_MINUTES  65           // Minimum duration: 1 h 5 min.
#define NAP_MAX_MINUTES  180          // Maximum duration: 3 h.

// Local special dates.
#define BIRTHDAY_JULY_DAY  3
#define BIRTHDAY_AUGUST_DAY 4
#define ANNIVERSARY_DAY       3

// Winter accessories: one random daily period lasting 2 to 5 hours.
#define WINTER_ACCESSORIES   1
#define WINTER_START_MONTH   11  // December (tm_mon: January = 0).
#define WINTER_END_MONTH      1   // February.

// Christmas tree and hanging ornaments from CHRISTMAS_START_DAY in December through January 7,
// Santa appears on December 25 and the Three Kings on January 6.
#define CHRISTMAS_ACTIVE      1
#define CHRISTMAS_START_DAY  1

// Local animation frequency. At each interval, a random chance determines whether
// the animation plays (probability in %). Increase the intervals or lower the probability to reduce activity.
#define MICRO_ANIMATION_MIN_MS    35000   // Small actions (wink, look, laugh, kiss, etc.).
#define MICRO_ANIMATION_MAX_MS    90000
#define MICRO_ANIMATION_PROBABILITY      55
#define SCENE_MIN_MS   120000  // Longer scenes (fly, music, thinking, dizziness, etc.).
#define SCENE_MAX_MS   300000
#define SCENE_PROBABILITY     60

// Clock screen: small eyes occasionally peek out at the top.
#define PEEK_EYES_MIN_MS   60000
#define PEEK_EYES_MAX_MS   180000
#define PEEK_EYES_PROBABILITY     70
// When a command arrives in clock mode, show the eyes and return to the clock after this delay.
#define CLOCK_RETURN_DELAY_MS 45000

// Play animations in sequence for inspection. Set to 0 when finished.
#define ANIMATION_DEMO   0

// Eye colors, chosen by EYE_COLOR (defined in each pet's pet.h).
#if EYE_COLOR == 1
  #define IRIS_RGB     40, 175, 95
  #define PUPIL_RGB   6, 45, 25
#else
  #define IRIS_RGB     40, 110, 210
  #define PUPIL_RGB   8, 16, 50
#endif

// Eye sprite: 16 = smoother colors (36 KB RAM), 8 = lower RAM use (18 KB).
#define EYE_BITS      16

// Touch calibration.
#define INVERT_X  false   // Set to true if the point is mirrored horizontally.
#define INVERT_Y  false   // Set to true if the point is mirrored vertically.
#define MIN_PRESSURE 350