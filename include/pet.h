#pragma once
// Values specific to THIS pet (pet1). publicar.ps1 never touches this file.
#define MQTT_ID    "pet1"
#define OTRA_ID    "pet2"
#define OTA_URL    "https://github.com/mortt3/pet1-firmware/releases/latest/download/firmware.bin"

#define PET_NAME   "MIKEL"   // Shown briefly at startup (12 characters max).
#define EYE_COLOR  1       // 0 = blue, 1 = green

// Touch calibration for this screen.
#define RAW_X_MIN 3295
#define RAW_X_MAX 279
#define RAW_Y_MIN 3456
#define RAW_Y_MAX 366
