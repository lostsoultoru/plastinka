// Plastinka — ESP32-2432S028 (two USB ports), ST7789 + XPT2046, Arduino-ESP32 3.3.0.
#include <Arduino.h>
#include <SPI.h>
#include <SD.h>
#include <sd_diskio.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7789.h>
#include <Preferences.h>
#include <atomic>
#include <algorithm>
#include <vector>
#define VERSION "0.5.0"
SET_LOOP_TASK_STACK_SIZE(6144);
#include "assets.h"
#include "Gfx.h"      // tile renderer, text, shapes
#include "Touch.h"    // XPT2046 task, filtering, calibration mapping
#include "SdRead.h"   // fast SD sector reads
#include "Library.h"  // card index, ID3, cover art
#include "Audio.h"    // Helix decoder task, resampler, playlist, speaker
#include "Radio.h"    // Bluetooth A2DP source + AVRCP buttons
#include "Ui.h"       // screens and animation
#include "Service.h"  // serial commands, screenshots, USB update
void setup(){ appSetup(); }
void loop(){ appLoop(); }
