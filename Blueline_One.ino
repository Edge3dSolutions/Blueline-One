// Sketch split into tabs (2026-12-22). The Arduino IDE joins them into
// one file: Blueline_One.ino first, then the numbered tabs in name order
// (01_ ... 10_). Globals and constants must come before the code that
// uses them in that order, so shared ones go here, and a new tab must be
// numbered to sit where its code belongs.

#include <Arduino.h>
#include <Wire.h>
#include <lvgl.h>
#include <Preferences.h>
#include <math.h>

#include <BLE.h>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>

#include "Arduino_GFX_Library.h"
#include "pin_config.h"
#include "TouchDrv.hpp"

#include <XPowersLib.h>
#define BLUELINE_HAS_XPOWERS 1

// =====================================================
// BlueLine One firmware version (also in README.md)
// =====================================================

#define FIRMWARE_VERSION "2027.01.04"


// =====================================================
// Fonts
// =====================================================

LV_FONT_DECLARE(Xolonium_pn4D18pt7b);
LV_FONT_DECLARE(Xolonium_pn4D24pt7b);
LV_FONT_DECLARE(Xolonium_pn4D32pt7b);
LV_FONT_DECLARE(Xolonium_pn4D48pt7b);
LV_FONT_DECLARE(Xolonium_pn4D60pt7b);
LV_FONT_DECLARE(Xolonium_pn4D72pt7b);
LV_FONT_DECLARE(Xolonium_digits112);   // digits, "-", ".", "%", "C", "F", "V" and degree sign only
LV_FONT_DECLARE(Xolonium_digits124);   // digits + "-" only, RPM screen (ring on)
LV_FONT_DECLARE(Xolonium_digits134);   // digits + "-" only, RPM screen (ring off) and shift alert
LV_FONT_DECLARE(Xolonium_digits140);   // digits + "-" only, speed screen

// =====================================================
// Splash Image
// =====================================================

LV_IMAGE_DECLARE(splash_image);

const unsigned long SPLASH_HOLD_MS = 2000;

// Boot screen state (see drawBootScreenBase). Reset by createBlueLineUI(),
// which clears the boot screen.
lv_obj_t *bootStatusLabel = nullptr;
bool bootScreenDrawn = false;

// =====================================================
// Display
// =====================================================

Arduino_DataBus *bus = new Arduino_ESP32QSPI(
  LCD_CS,
  LCD_SCLK,
  LCD_SDIO0,
  LCD_SDIO1,
  LCD_SDIO2,
  LCD_SDIO3
);

Arduino_CO5300 *gfx = new Arduino_CO5300(
  bus,
  LCD_RESET,
  0,
  LCD_WIDTH,
  LCD_HEIGHT,
  6, 0, 0, 0
);

// =====================================================
// LVGL
// =====================================================

static lv_display_t *display;
const uint32_t LVGL_REFRESH_MS = 16;   // screen refresh period (see setup)
static lv_color_t draw_buf[LCD_WIDTH * 20];

// Inverted mode rotates LVGL's active partial flush buffer in place.
// This avoids temporary-buffer lifetime / QSPI transfer artifacts.

lv_obj_t *screenRoot = nullptr;
lv_obj_t *ringLayer = nullptr;
lv_obj_t *contentLayer = nullptr;

// Shift-light dot geometry and objects (RPM page keeps its dots, see
// rpmPageDots). Defined here, before any function, for the prototypes.
struct ShiftDotObjects
{
  lv_obj_t *glow;
  lv_obj_t *core;
  int16_t x;
  int16_t y;
  uint8_t level;   // 0 = off .. SHIFT_DOT_FADE_LEVELS = fully lit
};

struct ShiftArcGeometry
{
  int dotCount;
  float startDeg;
  float stepDeg;
  float radius;
  int glowSize;
  int coreSize;
  int offSize;
};

// =====================================================
// Preferences
// =====================================================

Preferences prefs;

// =====================================================
// Touch Mapping
// =====================================================

#define TOUCH_SWAP_XY false
#define TOUCH_FLIP_X  true
#define TOUCH_FLIP_Y  true

// =====================================================
// Touch
// =====================================================

TouchDrvCST92xx touch;
bool touchReady = false;

bool touchActive = false;
bool longPressTriggered = false;
bool pendingTouchRelease = false;
bool touchConsumed = false;   // this touch was the second tap of a double tap: ignore its release

int touchStartX = 0;
int touchStartY = 0;
int touchLastX = 0;
int touchLastY = 0;

unsigned long touchStartTime = 0;
unsigned long lastTouchSeenTime = 0;
unsigned long lastUserTouchActivityTime = 0;

const unsigned long OBD_TOUCH_PAUSE_TIME = 900;
bool obdCommandAbortedForTouch = false;

const int SWIPE_MIN_DISTANCE = 30;
const unsigned long SWIPE_MAX_TIME = 1200;
const unsigned long TOUCH_RELEASE_GRACE = 180;

#define LONG_TARGET_NONE  0
#define LONG_TARGET_MPG_RESET 7

int longPressTarget = LONG_TARGET_NONE;

const unsigned long LONG_PRESS_TIME = 3000;
const int LONG_PRESS_MOVE_LIMIT = 90;

// Shift setup repeat buttons
bool repeatButtonActive = false;
int repeatButtonType = 0;
unsigned long repeatButtonLastTime = 0;

#define REPEAT_NONE  0
#define REPEAT_MINUS 1
#define REPEAT_PLUS  2

const unsigned long REPEAT_BUTTON_DELAY = 450;
const unsigned long REPEAT_BUTTON_INTERVAL = 130;
const int SHIFT_RPM_HOLD_STEP = 250;

// =====================================================
// Screens
// =====================================================

#define SCREEN_BATTERY        0
#define SCREEN_ALL_IN_ONE     13
#define SCREEN_RPM            1
#define SCREEN_SPEED          2
#define SCREEN_COOLANT        3
#define SCREEN_THROTTLE       4
#define SCREEN_INTAKE_AIR     5
#define SCREEN_AIRFLOW        6
#define SCREEN_MPG            7
#define SCREEN_TPMS           9
#define SCREEN_BLE_MENU       11
#define SCREEN_SHIFT_SETTINGS 12
#define SCREEN_SETTINGS       14   // in the swipe rotation after the last gauge
#define SCREEN_SCREENS_SETUP  15
#define SCREEN_UNITS_SETUP    16
#define SCREEN_RING_SETUP     17   // Settings -> SCREENS -> RING, TITLE or NUMBERS (color page)
#define SCREEN_FUEL           18
#define SCREEN_BATTERY_SETUP  19   // Settings -> BATTERY (battery type)
#define SCREEN_NIGHT_SETUP    20   // Settings -> NIGHT (night brightness)
#define SCREEN_PEDALS         21   // clutch / brake / gas bars

// Swipe order of the gauge screens. Settings always follows the last one.
// Reorder this list to change the rotation. At most 32 entries (bitmask).
const int GAUGE_ORDER[] = {
  SCREEN_ALL_IN_ONE,
  SCREEN_RPM,
  SCREEN_SPEED,
  SCREEN_THROTTLE,
  SCREEN_INTAKE_AIR,
  SCREEN_COOLANT,
  SCREEN_BATTERY,
  SCREEN_TPMS,
  SCREEN_AIRFLOW,
  SCREEN_MPG,
  SCREEN_FUEL,
  SCREEN_PEDALS    // new screens go last so the saved hidden-screen bits of the others keep their places
};
const int GAUGE_COUNT = sizeof(GAUGE_ORDER) / sizeof(GAUGE_ORDER[0]);

// Names shown on the SCREENS setup page, same order as GAUGE_ORDER.
const char *const GAUGE_NAMES[] = {
  "ALL-IN-ONE",
  "RPM",
  "SPEED",
  "TPS",
  "INTAKE AIR",
  "COOLANT",
  "BATTERY",
  "TPMS",
  "AIRFLOW",
  "MPG",
  "FUEL",
  "PEDALS"
};

// Bit i set = GAUGE_ORDER[i] hidden from the rotation. Saved as "hiddenScreens".
uint32_t hiddenScreensMask = 0;
// Ring off per gauge, one bit per GAUGE_ORDER index (like hiddenScreensMask).
// Kept apart from the ring color so turning the ring back on restores it.
uint32_t ringOffMask = 0;
int screensEditIndex = 0;

// DEMO: fills every gauge with 8s while no car is connected, to check the
// layouts on the bench. Not saved; off at power-up and when BLE connects.
bool demoMode = false;
const int DEMO_SPEED = 188;     // widest realistic speed (max 199)
const int DEMO_COOLANT = 201;   // coolant screen, shown in both units
const int DEMO_INTAKE = 101;    // intake air (Intake Air and All-In-One), shown in both units

// UNITS settings page: one quantity at a time, CHANGE cycles its unit.
#define UNITS_ITEM_SPEED    0
#define UNITS_ITEM_TEMP     1
#define UNITS_ITEM_FUEL     2
#define UNITS_ITEM_TIRE     3
#define UNITS_ITEM_AIRFLOW  4
#define UNITS_ITEM_FUEL_SCREEN 5
#define UNITS_ITEM_COUNT    6
int unitsEditIndex = 0;

int currentScreen = SCREEN_ALL_IN_ONE;
int lastGaugeScreen = SCREEN_ALL_IN_ONE;

// =====================================================
// Ring Colors
// =====================================================

#define RING_CYAN      0
#define RING_BLUE      1
#define RING_RED       2
#define RING_YELLOW    3
#define RING_GREEN     4
#define RING_PURPLE    5
#define RING_MAGENTA   6
#define RING_SYNTHWAVE 7
#define RING_OFF       8
#define RING_WHITE     9

const int RING_COLOR_COUNT = 10;   // 0..9 (RING_OFF is not a color to pick, see RING_PRESET_HUES)

// Custom ring color from the RING page slider: stored in the same per-gauge
// ring value as the presets, as RING_CUSTOM_BASE + hue (0..359).
// (Macros, not functions, so the Arduino prototype generator is not
// triggered this early in the file.)
#define RING_CUSTOM_BASE 100
#define isCustomRing(mode)  ((mode) >= RING_CUSTOM_BASE && (mode) < RING_CUSTOM_BASE + 360)
#define customRingHue(mode) ((mode) - RING_CUSTOM_BASE)

int batteryRingColor = RING_CYAN;
int allInOneRingColor = RING_CYAN;
int rpmRingColor = RING_CYAN;
int speedRingColor = RING_CYAN;
int coolantRingColor = RING_CYAN;
int throttleRingColor = RING_CYAN;
int intakeAirRingColor = RING_CYAN;
int airflowRingColor = RING_CYAN;
int mpgRingColor = RING_CYAN;
int tpmsRingColor = RING_CYAN;
int fuelRingColor = RING_CYAN;
int pedalsRingColor = RING_CYAN;

// Title color per gauge, by GAUGE_ORDER index (Settings -> SCREENS -> TITLE).
// The Speed page's MPH / KPH uses it too. Same values as the ring colors;
// Filled by loadSettings(); RING_CYAN is 0.
// Settings pages always have cyan titles. All-In-One has no title.
int titleColors[GAUGE_COUNT] = {};

// Number color per gauge (Settings -> SCREENS -> NUMBERS), same values as
// titleColors, white by default. Only for the gauges in gaugeHasNumberColor():
// the others color their numbers themselves, by the reading.
int numberColors[GAUGE_COUNT] = {};

// =====================================================
// Live OBD Values
// =====================================================

float liveBatteryVoltage = 0.0;
bool hasLiveVoltage = false;

// Battery type (Settings -> BATTERY), saved as "batteryType". The battery
// gauge's 4 bars use resting (engine off) voltages for the type; with the
// engine running the alternator keeps any type at 4 bars.
#define BATTERY_TYPE_LEAD_ACID 0
#define BATTERY_TYPE_AGM       1
#define BATTERY_TYPE_LIFEPO4   2
#define BATTERY_TYPE_COUNT     3

int batteryType = BATTERY_TYPE_LEAD_ACID;

const char *const BATTERY_TYPE_NAMES[BATTERY_TYPE_COUNT] = {
  "LEAD ACID",
  "AGM",
  "LIFEPO4"
};

// Voltage at which 1, 2, 3 and 4 bars light. Below the first: 0 bars.
//                                          1 Low   2 Fair  3 Good  4 High
const float BATTERY_BAR_VOLTS[BATTERY_TYPE_COUNT][4] = {
  {12.0f, 12.2f, 12.4f, 12.6f},   // flooded lead-acid
  {12.0f, 12.3f, 12.6f, 12.8f},   // AGM
  {12.9f, 13.0f, 13.1f, 13.3f}    // LiFePO4
};

// At or above this the alternator is charging: the voltage shows blue.
const float BATTERY_CHARGING_VOLTS[BATTERY_TYPE_COUNT] = {13.2f, 13.3f, 13.6f};

int liveRpm = 0;
bool hasLiveRpm = false;

int liveSpeedKph = 0;
bool hasLiveSpeed = false;
// Same speed unrounded: 0x202 gives 0.01 km/h steps (010D whole km/h), so
// the Speed page converts MPH from this instead of the rounded km/h.
float liveSpeedKphExact = 0.0f;

int liveCoolantTempC = 0;
bool hasLiveCoolantTemp = false;

int liveThrottlePercent = 0;
bool hasLiveThrottle = false;

// Accelerator pedal from the 0x202 broadcast, 0-1000 = 0.0-100.0 %
// (All-In-One while listening; see CAN listen).
int livePedalPermille = 0;
bool hasLivePedal = false;

// Pedals page (see "Pedal listen" in 06_can_sniff_poll_task.ino), left to
// right like the real pedals. 0-1000 = 0.0-100.0 %. The clutch is only ever
// 0 or 1000 (the car reports pressed or not); the brake is really pressure.
#define PEDAL_CLUTCH 0
#define PEDAL_BRAKE  1
#define PEDAL_GAS    2
#define PEDAL_COUNT  3
volatile int pedalPagePermille[PEDAL_COUNT] = {0, 0, 0};
volatile bool pedalPageValid[PEDAL_COUNT] = {false, false, false};

// Raw brake pressure for an empty and a full brake bar. From another owner's
// car: about 153 at rest, about 415 on a firm press. If a hard stop doesn't
// fill the bar (or it fills too early), change PEDAL_BRAKE_RAW_FULL.
const int PEDAL_BRAKE_RAW_ZERO = 156;
const int PEDAL_BRAKE_RAW_FULL = 412;

int liveIntakeAirTempC = 0;
bool hasLiveIntakeAirTemp = false;

float liveMafGps = 0.0;
bool hasLiveMaf = false;


// =====================================================
// TPMS Values
// =====================================================
//
// UI first: actual Mazda TPMS OBD polling will be added after we confirm
// which extended PIDs your car/adapter returns.
float liveTpmsPsi[4] = {0.0, 0.0, 0.0, 0.0};
bool hasLiveTpms[4] = {false, false, false, false};

#define TPMS_UNIT_PSI 0
#define TPMS_UNIT_KPA 1
#define TPMS_UNIT_BAR 2

int tpmsUnitMode = TPMS_UNIT_PSI;

// =====================================================
// ND2 TPMS Live Data
// =====================================================
//
// Mazda TPMS module request header: 0x720
// Positive replies are returned by module 0x728.
//
// UDS ReadDataByIdentifier requests:
//   FL = 22 2A 05
//   FR = 22 2A 07
//   RL = 22 2A 06
//   RR = 22 2A 08
//
// Verified ND2 pressure conversion used by MiataDigitalGauge:
//   pressure_kPa = rawPressureByte * 1.373
//   pressure_PSI = pressure_kPa / 6.89476
//   pressure_BAR = pressure_kPa / 100.0
//
// The normal response contains two data bytes after the DID.
// The second data byte is the pressure byte; shorter responses
// fall back to the first data byte.
bool tpmsDebugHeaderSet = false;
int tpmsDebugStep = 0;
unsigned long lastTpmsDebugPollTime = 0;
const unsigned long TPMS_DEBUG_POLL_INTERVAL = 750;
unsigned long lastTpmsUpdateMs[4] = {0, 0, 0, 0};
const unsigned long TPMS_STALE_TIME = 10000;

// =====================================================
// Fuel Level
// =====================================================
//
// Primary source: Mazda ReadDataByIdentifier 22 61 B1, header 0x720 (reply
// from 0x728), the same module the TPMS readings come from. The first data
// byte after "62 61 B1" is the level in liters (FUEL_61B1_LITERS_PER_COUNT
// scales it if your car turns out to use another unit; the Serial monitor
// logs every raw reply as [FUEL]).
// Fallback: if 22 61B1 does not answer FUEL_61B1_MAX_FAILURES times in a row,
// standard PID 01 2F (fuel level 0-100%, 100 * A / 255) times the tank size.
// The Mazda PID is tried again each time the fuel screen is opened.
// The level is read every FUEL_POLL_INTERVAL; between reads the fuel screen
// polls speed and MAF like the MPG screen, so the average MPG (and the range
// shown on the fuel screen) keeps updating there too.
const float FUEL_TANK_LITERS = 45.0f;            // ND MX-5: 45 L (11.9 US gal)
const float FUEL_RESERVE_LITERS = 5.6f;          // bar is empty here (1/8 tank); the amount left moves below it
const float FUEL_61B1_LITERS_PER_COUNT = 1.0f;
const float LITERS_PER_US_GALLON = 3.78541f;
const int FUEL_61B1_MAX_FAILURES = 3;

// Fuel bar calibration: liters (as read from 22 61B1) at each mark of the
// car's own fuel gauge, E, 1/4, 1/2, 3/4, F. The bar is linear between
// marks, so it can follow the car's gauge, which is not linear (it stays at F
// for a while after filling up, and E is not an empty tank).
// To refine: note the "[FUEL] 61B1 raw=" value from the Serial monitor when
// the car's needle/bars sit on a mark, and put it here.
// Known: raw 30 = 3/4 (2026-12-22). The others are estimates (straight line
// from E at the reserve through that point).
const float FUEL_GAUGE_MARK_LITERS[5] = {
  FUEL_RESERVE_LITERS,   // E
  13.7f,                 // 1/4  (estimate)
  21.9f,                 // 1/2  (estimate)
  30.0f,                 // 3/4  (seen on the car)
  38.1f                  // F    (estimate; above this the bar stays full)
};
const unsigned long FUEL_POLL_INTERVAL = 10000;  // fuel level changes slowly
const unsigned long FUEL_RETRY_INTERVAL = 2000;  // after a failed read
const unsigned long FUEL_STALE_TIME = 35000;     // ~3 missed reads

// Units on the Fuel screen (Settings -> UNITS -> FUEL SCREEN): range and
// fuel left together. Separate from the SPEED unit. Saved as "fuelRegion".
#define FUEL_UNITS_MI_GAL 0   // miles, US gallons
#define FUEL_UNITS_MI_L 1   // miles, liters
#define FUEL_UNITS_KM_L 2   // kilometers, liters
#define FUEL_UNITS_COUNT 3

int fuelUnitsMode = FUEL_UNITS_MI_GAL;

float liveFuelLiters = 0.0;
bool hasLiveFuel = false;
unsigned long lastFuelUpdateMs = 0;
unsigned long lastFuelPollTime = 0;
bool fuelScreenActive = false;     // fuel screen was shown on the last poll
bool fuelLastReadOk = false;
bool fuelUseStandardPid = false;   // true after 22 61B1 failed; uses 01 2F
int fuel61B1Failures = 0;


// =====================================================
// Hardware Buttons
// =====================================================
//
// BOOT is GPIO0. PWR is read through the AXP2101 PMU interrupt.
// Hold BOOT, then hold PWR until the PMU reports a long press, to
// toggle the 180-degree display rotation.
#define BOOT_BUTTON_PIN 0

#if BLUELINE_HAS_XPOWERS
XPowersPMU pmu;
bool pmuReady = false;
#endif

bool bleConnected = false;
bool obdReady = false;
bool bleStarted = false;

// How long a connect attempt may take. The library default is only 5 s.
const uint32_t BLE_CONNECT_TIMEOUT_MS = 30000;
BLEClient bleClient;
BLERemoteCharacteristic obdCharacteristic;      // notify / RX characteristic
BLERemoteCharacteristic obdWriteCharacteristic; // write / TX characteristic

// =====================================================
// BLE OBD Profiles
// =====================================================
//
// Different BLE ELM327-style adapters expose different GATT layouts.
// BlueLine One automatically tries several common profiles.
//
// Profile 1: FFE0 / FFE1 shared RX+TX (LELink-style)
// Profile 2: FFF0 / FFF1 notify / FFF2 write
// Profile 3: 18F0 / 2AF0 notify / 2AF1 write
// Profile 4: Nordic UART Service (NUS)

BLEUUID BLE_SERVICE_FFE0("0000ffe0-0000-1000-8000-00805f9b34fb");
BLEUUID BLE_CHAR_FFE1("0000ffe1-0000-1000-8000-00805f9b34fb");

BLEUUID BLE_SERVICE_FFF0("0000fff0-0000-1000-8000-00805f9b34fb");
BLEUUID BLE_CHAR_FFF1("0000fff1-0000-1000-8000-00805f9b34fb");
BLEUUID BLE_CHAR_FFF2("0000fff2-0000-1000-8000-00805f9b34fb");

BLEUUID BLE_SERVICE_18F0("000018f0-0000-1000-8000-00805f9b34fb");
BLEUUID BLE_CHAR_2AF0("00002af0-0000-1000-8000-00805f9b34fb");
BLEUUID BLE_CHAR_2AF1("00002af1-0000-1000-8000-00805f9b34fb");

BLEUUID BLE_SERVICE_NUS("6e400001-b5a3-f393-e0a9-e50e24dcca9");
BLEUUID BLE_CHAR_NUS_RX("6e400002-b5a3-f393-e0a9-e50e24dcca9"); // app writes to adapter
BLEUUID BLE_CHAR_NUS_TX("6e400003-b5a3-f393-e0a9-e50e24dcca9"); // adapter notifies app

String connectedBleProfile = "";
bool obdWriteWithResponse = false;

#define BLE_MAX_RESULTS 8

struct BleCandidate
{
  String name;
  String address;
  int rssi;
  int score;
};

BleCandidate bleResults[BLE_MAX_RESULTS];
int bleResultCount = 0;
int bleSelectIndex = 0;   // device shown on the SCAN result page (PREV / NEXT)

// SCAN result page: PREV / CONNECT / NEXT row, BACK centered below (screen
// pixels, same row as the shift setup page). Touch areas: x - 44, y - 37, 88 x 92.
const int BLE_SELECT_PREV_X    = 120;
const int BLE_SELECT_CONNECT_X = 233;
const int BLE_SELECT_NEXT_X    = 346;
const int BLE_SELECT_ROW_Y     = 250;
const int BLE_SELECT_BACK_X    = 233;
const int BLE_SELECT_BACK_Y    = 355;

String bleStatusText = "READY";
String connectedBleName = "";
String connectedBleAddress = "";

#define BLE_MENU_MAIN       0
#define BLE_MENU_SELECT     1
#define BLE_MENU_CONNECTING 2

int bleMenuState = BLE_MENU_MAIN;
String bleConnectMessage = "READY";
String bleConnectingName = "";

// =====================================================
// BLE Auto Reconnect
// =====================================================

bool autoReconnectEnabled = false; // boot screen handles the one visible auto reconnect attempt
bool autoReconnectInProgress = false;
int autoReconnectAttempts = 0;

unsigned long bootCompleteTime = 0;
unsigned long lastAutoReconnectAttemptTime = 0;

const int AUTO_RECONNECT_MAX_ATTEMPTS = 1;
const unsigned long AUTO_RECONNECT_START_DELAY = 1000;
const unsigned long AUTO_RECONNECT_RETRY_DELAY = 1500;

// =====================================================
// OBD polling
// =====================================================

// Filled by the BLE stack's notify callback (its own task). Always go through
// the obdRx* helpers below, which guard it with obdRxMutex.
String obdRxBuffer = "";
bool obdNotifyReady = false;

// =====================================================
// Dual-core OBD polling
// =====================================================
//
// Core 1 (Arduino loop): touch, buttons, LVGL drawing, BLE scan/connect.
// Core 0 (obdPollTask):  live-data + TPMS polling over the connected link.
//
// Rules:
//  - Only core 1 may touch LVGL or call redrawUI(). The poll task raises
//    obdLiveDataChanged / obdLinkLost and loop() acts on them.
//  - obdLinkMutex is held by whoever is using the BLE link: one poll
//    iteration, a connect, or a disconnect. The task can never poll a
//    half-built or half-torn-down connection. It is recursive because the
//    connect code calls disconnect/send helpers that also take it.
//  - Settings (Preferences/NVS) are only saved from core 1.
TaskHandle_t obdPollTaskHandle = nullptr;
SemaphoreHandle_t obdLinkMutex = nullptr;
SemaphoreHandle_t obdRxMutex = nullptr;
volatile bool obdLiveDataChanged = false;
volatile bool obdLinkLost = false;

// OBD round-trip latency (Settings -> LATENCY). Measured in sendObdCommand
// on core 0 (poll task only): from just before the command is written until
// the ELM '>' prompt arrives. Kept as a running average over ~8 commands,
// stored x8 so the integer math keeps a fraction. Timeouts are not averaged
// in; they set obdLatencyTimedOut so the label shows "-- ms" for that cycle.
bool showObdLatency = false;              // saved setting, core 1 only
volatile uint32_t obdLatencyAvgX8 = 0;
volatile bool obdLatencyHasValue = false;
volatile bool obdLatencyTimedOut = false;

struct ObdLinkGuard
{
  ObdLinkGuard()  { if (obdLinkMutex) xSemaphoreTakeRecursive(obdLinkMutex, portMAX_DELAY); }
  ~ObdLinkGuard() { if (obdLinkMutex) xSemaphoreGiveRecursive(obdLinkMutex); }
};

bool inObdPollTask()
{
  return obdPollTaskHandle != nullptr &&
         xTaskGetCurrentTaskHandle() == obdPollTaskHandle;
}

void obdRxLock()   { if (obdRxMutex) xSemaphoreTake(obdRxMutex, portMAX_DELAY); }
void obdRxUnlock() { if (obdRxMutex) xSemaphoreGive(obdRxMutex); }

String obdRxSnapshot()
{
  obdRxLock();
  String copy = obdRxBuffer;
  obdRxUnlock();
  return copy;
}

bool obdRxHasPrompt()
{
  obdRxLock();
  bool hasPrompt = obdRxBuffer.indexOf('>') >= 0;
  obdRxUnlock();
  return hasPrompt;
}
bool obdInitDone = false;

unsigned long lastObdPollTime = 0;
const unsigned long OBD_POLL_INTERVAL = 120;

// RPM Turbo Mode: when the RPM gauge is active, poll only RPM faster.
// OBD over BLE still has hardware limits, but this reduces intentional wait time.
#define RPM_TURBO_MODE true
const unsigned long RPM_TURBO_INTERVAL = 50;

// OBD answer timeouts (getCurrentGaugeObdTimeout). They are only a ceiling:
// a request moves on as soon as the adapter's '>' prompt arrives, so a
// generous timeout costs nothing when the answer is on time. Too tight
// (55 ms before) cuts off normal answers: after the car replies, the adapter
// keeps listening up to ~40 ms (ATST0A / adaptive timing) for other ECUs.
const unsigned long OBD_FAST_TIMEOUT = 150;   // RPM, speed, throttle, MAF
const unsigned long OBD_SLOW_TIMEOUT = 250;   // coolant, intake air, 0142

// After a timeout, wait up to this long for the late '>' before the next
// request. Sending while the adapter is still busy interrupts it ("STOPPED")
// or mixes its late answer into the next reply, so one miss would spoil two.
const unsigned long OBD_RESYNC_MS = 200;

// A missed reading keeps the last value on screen for this long before the
// gauge shows "---", so a single miss doesn't flash the value.
const unsigned long OBD_VALUE_HOLD_MS = 1000;      // always hold a missed value this long
const int OBD_VALUE_HOLD_MISSES = 3;               // ...or until this many misses in a row
const unsigned long OBD_VALUE_HOLD_MAX_MS = 3000;  // but never longer than this

int mpgPollStep = 0; // 0 = speed, 1 = MAF for Average MPG screen

// All-In-One RPM-priority polling, back to back like the RPM page:
// 0 = RPM, 1 = Speed, 2 = RPM, 3 = Throttle.
// Intake air changes slowly: about once a second it takes the place of
// speed or throttle in slot 1 or 3.
// While the shift alert shows, only RPM is polled and the rotation waits.
const unsigned long ALL_IN_ONE_INTAKE_INTERVAL = 1000;
int allInOnePollStep = 0;
unsigned long allInOneIntakePollMs = 0;   // last intake air poll, 0 = not yet

// =====================================================
// Average MPG
// =====================================================
//
// Average MPG uses trip distance / estimated fuel used.
// Distance comes from speed. Fuel estimate comes from MAF.
// This is stored as trip miles and trip gallons instead of
// averaging instant MPG values, which is more stable.
float mpgTripMiles = 0.0;
float mpgTripGallons = 0.0;

unsigned long lastMpgAverageUpdateTime = 0;
unsigned long lastMpgAverageSaveTime = 0;

const unsigned long MPG_AVERAGE_UPDATE_INTERVAL = 1000;
const unsigned long MPG_AVERAGE_SAVE_INTERVAL = 60000;

// =====================================================
// Speed / Temperature Units
// =====================================================

#define SPEED_UNIT_MPH 0
#define SPEED_UNIT_KPH 1

int speedUnitMode = SPEED_UNIT_MPH;

#define MPG_UNIT_MPG 0
#define MPG_UNIT_L_PER_100KM 1

int mpgUnitMode = MPG_UNIT_MPG;

#define AIRFLOW_UNIT_GPS 0
#define AIRFLOW_UNIT_LPS 1

int airflowUnitMode = AIRFLOW_UNIT_GPS;

// Approximate standard air density at 20 C and sea level.
// MAF is measured in g/s; L/s is an estimated volume-flow display.
const float STANDARD_AIR_DENSITY_G_PER_L = 1.2041f;

#define TEMP_UNIT_F 0
#define TEMP_UNIT_C 1

int coolantUnitMode = TEMP_UNIT_F;
int intakeAirUnitMode = TEMP_UNIT_F;

// =====================================================
// Brightness Settings
// =====================================================

// Full brightness by default. A double tap on a gauge screen switches every
// screen to the night level from Settings -> NIGHT (saved as "nightBright",
// percent) and back. Night mode itself is not saved: it starts at full.
const int NIGHT_BRIGHTNESS_MIN = 10;
const int NIGHT_BRIGHTNESS_MAX = 100;
const int NIGHT_BRIGHTNESS_STEP = 10;
int nightBrightnessPercent = 40;

bool nightModeOn = false;   // core 1 only (double tap)

int appliedBrightness = -1;   // last value sent to the panel

// =====================================================
// Display Rotation
// =====================================================
//
// Hold PWR + BOOT together. The AXP2101 PWR long-press IRQ fires after
// the hardware long-press interval while BOOT is still held.
// 0 = normal, 2 = true 180-degree rotation for upside-down mounting.
#define DISPLAY_ROTATION_NORMAL   0
#define DISPLAY_ROTATION_INVERTED 2

int displayRotationMode = DISPLAY_ROTATION_NORMAL;
bool rotationComboLatched = false;

const unsigned long DOUBLE_TAP_TIME = 400;
// A finger that comes back down this long after lifting, inside the
// TOUCH_RELEASE_GRACE wait, is a second tap, not a touch-controller dropout.
const unsigned long DOUBLE_TAP_MIN_GAP = 50;
const int DOUBLE_TAP_DISTANCE = 90;

unsigned long lastTapTime = 0;
int lastTapX = 0;
int lastTapY = 0;

// =====================================================
// Shift Light Settings
// =====================================================

// One shift point drives everything:
//  - the shift-light dots spread evenly from shiftLightStartRpm up to shiftRpm
//  - at shiftRpm the All-In-One and RPM screens turn solid red (see Shift Alert)
int shiftRpm = 6500;
int shiftLightStartRpm = 4500;

#define SHIFT_EDIT_SHIFT 0
#define SHIFT_EDIT_START 1
int shiftEditField = SHIFT_EDIT_SHIFT;

const int SHIFT_RPM_MIN = 4500;
const int SHIFT_RPM_MAX = 9000;
const int SHIFT_START_RPM_MIN = 700;
const int SHIFT_START_GAP_MIN = 500;   // lights start at least this far below the shift point
const int SHIFT_RPM_STEP = 50;         // tap; SHIFT_RPM_HOLD_STEP is used while holding

const int SHIFT_ALERT_HYSTERESIS = 200;            // RPM below shiftRpm before the alert clears
const unsigned long SHIFT_ALERT_RPM_STALE_MS = 1500;
bool shiftAlertActive = false;
bool shiftAlertDrawn = false;
int shiftAlertDrawnScreen = -1;
int shiftAlertDrawnRpm = -1;

// Live-data redraw pacing (see redrawLiveData). 100 ms = up to 10 updates
// per second on screen, plenty for the eye; polling can run faster.
const unsigned long LIVE_REDRAW_MIN_MS = 100;
unsigned long lastLiveRedrawMs = 0;
unsigned long lastRpmUpdateMs = 0;

// RPM and Speed pages: RPM and speed from the car's own CAN broadcast (ID
// 0x202, ~100 frames/s on an ND2) instead of 010C / 010D requests. See "CAN listen" in 06_can_sniff_poll_task.ino.
// false = always use 010C requests.
#define CAN_LISTEN_ENABLED true
volatile bool canListenActive = false;          // adapter is monitoring 0x202
volatile uint32_t canFrameIntervalAvgX8 = 0;    // average ms between frames, x8
volatile bool canFrameIntervalHasValue = false;

// Faster Bluetooth link. The library asks for one exchange every 30-50 ms.
// Once a page has listened to the car's broadcast for FAST_BLE_AFTER_MS,
// pollFastBle() asks the adapter for 7.5-15 ms, once per connection. If it
// says no, the link stays up at the normal speed.
const unsigned long FAST_BLE_AFTER_MS = 1000;
const unsigned long FAST_BLE_DROP_MS = 15000;    // link lost this soon after asking: don't ask again
const uint16_t FAST_BLE_MIN_INTERVAL = 6;        // x 1.25 ms = 7.5 ms
const uint16_t FAST_BLE_MAX_INTERVAL = 12;       // x 1.25 ms = 15 ms
const uint16_t FAST_BLE_TIMEOUT = 256;           // x 10 ms, same as the library's
volatile unsigned long fastBleRequestMs = 0;     // when we asked on this connection, 0 = not yet
volatile bool fastBleBlocked = false;            // dropped the link once; until restart

const int OBD_LATENCY_LABEL_Y = 188;
const int PEDALS_LATENCY_LABEL_Y = 186;          // two lines

// RPM page objects, kept so new readings update the page in place (only the
// dots that change and the number) instead of rebuilding it. Valid while
// rpmPageBuilt is true; clearLayer(contentLayer) sets it false.
const int RPM_PAGE_DOT_COUNT = 32;
ShiftDotObjects rpmPageDots[RPM_PAGE_DOT_COUNT];
lv_obj_t *rpmPageValueLabel = nullptr;
lv_obj_t *rpmPageLatencyLabel = nullptr;   // nullptr = page built without it
bool rpmPageBuilt = false;

// All-In-One objects, kept the same way (updateAllInOneInPlace).
const int ALL_IN_ONE_THROTTLE_SEGMENTS = 10;
ShiftDotObjects allInOneDots[RPM_PAGE_DOT_COUNT];
lv_obj_t *allInOneSpeedLabel = nullptr;
lv_obj_t *allInOneUnitLabel = nullptr;
lv_obj_t *allInOneThrottleSegments[ALL_IN_ONE_THROTTLE_SEGMENTS];
uint8_t allInOneThrottleSegmentLevel[ALL_IN_ONE_THROTTLE_SEGMENTS];
lv_obj_t *allInOneThrottleValueLabel = nullptr;
lv_obj_t *allInOneRpmValueLabel = nullptr;
lv_obj_t *allInOneLatencyLabel = nullptr;   // nullptr = page built without it
bool allInOneBuiltWithPedal = false;        // PEDAL % (true) or TPS % title
bool allInOnePageBuilt = false;

// Pedals page objects, kept the same way (updatePedalsInPlace).
lv_obj_t *pedalFills[PEDAL_COUNT];
lv_obj_t *pedalValueLabels[PEDAL_COUNT];
lv_obj_t *pedalsLatencyLabel = nullptr;     // nullptr = page built without it
int pedalFillHeight[PEDAL_COUNT];
bool pedalsPageBuilt = false;

volatile bool pedalListenActive = false;    // adapter is monitoring for the Pedals page
// How the Pedals page listens, best way first (see "Pedal listen"), and why
// better ways were given up (R, O, X, N; 0 = not given up).
const char PEDAL_WAY_LETTERS[] = "LMPT";
volatile int pedalListenWay = 0;
volatile char pedalWayFail[4] = {0, 0, 0, 0};
volatile int pedalFramesPerSec[PEDAL_COUNT] = {0, 0, 0};

// Non-RPM gauge screens can alternate RPM with their own PID (see
// screenNeedsRpmInterleave; currently off, the shift alert is only on
// All-In-One and RPM).
bool obdRpmInterleaveTurn = false;

// =====================================================
// Forward Declarations
// =====================================================

void redrawUI();
void redrawLiveData();
void drawRings();
void drawCurrentScreen();

void showBatteryGauge();
void showAllInOneGauge();
void showRpmGauge();
void showSpeedGauge();
void showCoolantGauge();
void showThrottleGauge();
void showIntakeAirGauge();
void showAirflowGauge();
void showMpgGauge();
void showTpmsGauge();
void showFuelGauge();
void showPedalsGauge();
bool updatePedalsInPlace();
void showBleMenu();
void showShiftSettings();
lv_obj_t *createHeadline(const char *text, int y);
uint32_t getTitleColor();
uint32_t textColorFromMode(int mode);
uint32_t getNumberColor();
bool gaugeHasNumberColor(int screen);
int getStoredRingColor(int screen);
void saveNumberColorSettings();
void saveTitleColorSettings();
void textColorKey(const char *prefix, int gaugeIndex, char *key, size_t size);

void nextGauge();
void previousGauge();

void setupTouch();
void handleTouch();
bool readTouchPoint(int &x, int &y);
void handleTap(int x, int y);
void handleSwipe(int dx, int dy, unsigned long duration);

int getLongPressTargetFromStart(int x, int y);
void triggerLongPressTarget();

void handleRepeatButtonHold();
void adjustSelectedShiftRpm(int amount);
void setupHardwareButtons();
void handleHardwareButtons();
void toggleDisplayRotation();
void applyDisplayRotation();
void saveDisplayRotationSettings();
bool calculateAverageMpg(float &mpgOut);
void updateAverageMpg();
void resetAverageMpg();
void saveMpgAverageSettings();

void loadSettings();
void saveRingSettings();
void saveSpeedSettings();
void saveMpgUnitSettings();
void saveAirflowUnitSettings();
void saveCoolantUnitSettings();
void saveIntakeAirUnitSettings();
void saveFuelUnitsSettings();
void saveBatteryTypeSettings();
void showBatterySetup();
void saveTpmsUnitSettings();
void loadShiftLightSettings();
void saveShiftLightSettings();

void openBleMenu();
void openSettings();
void showSettings();
void showScreensSetup();
void applyDemoValues();
void setDemoMode(bool on);
int demoTempValue(int unitMode);
void clearLiveData();
void showUnitsSetup();
void cycleUnitsItem(int item);
const char *getUnitsItemName(int item);
const char *getUnitsItemValue(int item);
void saveScreenSettings();
int gaugeOrderIndex(int screen);
bool isScreenShown(int screen);
int firstShownScreen();
int stepRotation(int fromScreen, int direction);
void enterRotationScreen(int screen);
void drawAllInOneThrottleBars(int permille, bool hasData, uint32_t activeColor, bool keep = false);
bool updateAllInOneInPlace();
void formatRpmPageValue(char *text, size_t size, uint32_t *color);
uint32_t getThrottleColor(int percent, bool hasData);
void drawAllInOneDivider();
void drawCoolantIcon(uint32_t iconColor);
void drawIntakeAirIcon(uint32_t iconColor);
void drawTpmsTire(int x, int y, const char *cornerLabel, float psi, bool hasData, uint32_t color);
uint32_t getTpmsColor(float psi, bool hasData);
void saveTpmsUnitSettings();
void drawThrottleSegments(int permille, bool hasData, uint32_t activeColor);
void showSplashScreen();
void showBootReconnectStatus(const char *statusText, uint32_t statusColor);
void runBootAutoReconnect();

void initBleIfNeeded();
void forceLvglRefresh();
void scanBleDevices();
int scoreBleDevice(BLEAdvertisedDevice device);
void sortBleResults();
bool connectToBleResult(int index, int failReturnState = BLE_MENU_SELECT);
bool connectToSavedBle();
bool connectToSavedBleQuiet();
bool configureObdBleProfile();
bool tryObdBleProfile(
  const char *profileName,
  BLEUUID serviceUuid,
  BLEUUID notifyUuid,
  BLEUUID writeUuid,
  bool sharedCharacteristic
);
bool verifyCurrentObdBleProfile();
bool waitForObdTestResponse(unsigned long timeoutMs);
void handleAutoReconnect();
void disconnectBle();
String shortenBleName(String name, int maxLen);
void clearLiveData();

int targetBrightness();
void updateDisplayBrightness();
bool isGaugeScreen();
void saveNightBrightnessSettings();
void showNightSetup();

void onObdNotify(BLERemoteCharacteristic &characteristic, const uint8_t *data, size_t length, BLESubscription kind);
void clearObdRxBuffer();
bool sendObdCommandRaw(const String &command, bool addCr = true);
String sendObdCommand(const String &command, unsigned long timeoutMs = 350);
void recordObdLatency(bool gotPrompt, unsigned long elapsedMs);
void resetObdLatency();
lv_obj_t *drawObdLatencyLabel();
void saveObdLatencySettings();
bool initializeObdAdapter();
String getCurrentGaugeObdCommand();
unsigned long getCurrentGaugePollInterval(const String &command);
unsigned long getCurrentGaugeObdTimeout(const String &command);
int hexByteToInt(const String &token);

bool parseTpmsResponse(int wheelIndex, const String &response)
{
  if (wheelIndex < 0 || wheelIndex > 3)
  {
    return false;
  }

  String clean = response;
  clean.toUpperCase();
  clean.replace("\r", "");
  clean.replace("\n", "");
  clean.replace(">", "");
  clean.replace(" ", "");

  const char *didPrefixes[] = {
    "622A05", // FL
    "622A07", // FR
    "622A06", // RL
    "622A08"  // RR
  };

  String prefix = didPrefixes[wheelIndex];
  int idx = clean.indexOf(prefix);

  if (idx < 0)
  {
    Serial.println("[TPMS] Positive 62 2A xx response not found");
    return false;
  }

  int dataStart = idx + prefix.length();

  // Normal response: two data bytes after the DID. Pressure is the second.
  // Shorter reply: fall back to the first data byte.
  String rawText = "";

  if (clean.length() >= dataStart + 4)
  {
    rawText = clean.substring(dataStart + 2, dataStart + 4);
  }
  else if (clean.length() >= dataStart + 2)
  {
    rawText = clean.substring(dataStart, dataStart + 2);
  }
  else
  {
    Serial.println("[TPMS] Response contained no pressure data byte");
    return false;
  }

  int raw = hexByteToInt(rawText);

  if (raw < 0 || raw > 255)
  {
    return false;
  }

  float kpa = raw * 1.373f;
  float psi = kpa / 6.89476f;

  // Reject obviously invalid values while allowing normal automotive ranges.
  if (psi < 5.0f || psi > 80.0f)
  {
    Serial.print("[TPMS] Raw pressure outside expected range: ");
    Serial.print(raw);
    Serial.print(" -> ");
    Serial.print(psi, 1);
    Serial.println(" PSI");
    return false;
  }

  liveTpmsPsi[wheelIndex] = psi;
  hasLiveTpms[wheelIndex] = true;
  lastTpmsUpdateMs[wheelIndex] = millis();

  Serial.print("[TPMS] ");
  Serial.print(wheelIndex == 0 ? "FL" :
               wheelIndex == 1 ? "FR" :
               wheelIndex == 2 ? "RL" : "RR");
  Serial.print(" raw=");
  Serial.print(raw);
  Serial.print(" psi=");
  Serial.print(psi, 1);
  Serial.print(" kPa=");
  Serial.println(kpa, 0);

  return true;
}

void pollTpmsDebug()
{
  if (!bleConnected || !obdReady || !obdInitDone || !obdCharacteristic)
  {
    return;
  }

  if (currentScreen != SCREEN_TPMS)
  {
    if (tpmsDebugHeaderSet)
    {
      Serial.println("[TPMS] Leaving TPMS screen, restoring OBD header AT SH 7DF");
      sendObdCommand("AT SH 7DF", 350);
    }

    tpmsDebugHeaderSet = false;
    tpmsDebugStep = 0;
    return;
  }

  unsigned long now = millis();

  // Mark readings stale if a wheel has not answered recently.
  for (int i = 0; i < 4; i++)
  {
    if (hasLiveTpms[i] &&
        lastTpmsUpdateMs[i] > 0 &&
        now - lastTpmsUpdateMs[i] > TPMS_STALE_TIME)
    {
      hasLiveTpms[i] = false;
    }
  }

  // Runs on core 0 (obdPollTask), so no touch pause is needed: the UI keeps
  // running on core 1 while this waits for the adapter.
  if (now - lastTpmsDebugPollTime < TPMS_DEBUG_POLL_INTERVAL)
  {
    return;
  }

  lastTpmsDebugPollTime = now;

  if (!tpmsDebugHeaderSet)
  {
    Serial.println();
    Serial.println("[TPMS] Setting Mazda TPMS request header: AT SH 720");
    String headerResponse = sendObdCommand("AT SH 720", 700);
    Serial.print("[TPMS] Header response: ");
    Serial.println(headerResponse);

    tpmsDebugHeaderSet = true;
    tpmsDebugStep = 0;
    return;
  }

  const char *labels[] = {"FL", "FR", "RL", "RR"};
  const char *commands[] = {"222A05", "222A07", "222A06", "222A08"};

  int wheel = tpmsDebugStep;
  const char *label = labels[wheel];
  const char *command = commands[wheel];

  Serial.print("[TPMS] ");
  Serial.print(label);
  Serial.print(" request ");
  Serial.print(command);
  Serial.print(" -> ");

  String response = sendObdCommand(String(command), 900);
  Serial.println(response);

  bool parsed = parseTpmsResponse(wheel, response);

  if (!parsed &&
      lastTpmsUpdateMs[wheel] > 0 &&
      now - lastTpmsUpdateMs[wheel] > TPMS_STALE_TIME)
  {
    hasLiveTpms[wheel] = false;
  }

  tpmsDebugStep++;
  if (tpmsDebugStep >= 4)
  {
    tpmsDebugStep = 0;
  }

  obdLiveDataChanged = true;   // loop() redraws on core 1
}

// Removes spaces, line breaks and the ">" prompt; upper case.
String cleanFuelResponse(const String &response)
{
  String clean = response;
  clean.toUpperCase();
  clean.replace("\r", "");
  clean.replace("\n", "");
  clean.replace(">", "");
  clean.replace(" ", "");
  return clean;
}

bool setFuelLiters(float liters)
{
  // Allow a little over the nominal size (filler neck), reject garbage.
  if (liters < 0.0f || liters > FUEL_TANK_LITERS * 1.3f)
  {
    Serial.print("[FUEL] Value outside expected range: ");
    Serial.print(liters, 1);
    Serial.println(" L");
    return false;
  }

  liveFuelLiters = liters;
  hasLiveFuel = true;
  lastFuelUpdateMs = millis();
  return true;
}

// Mazda 22 61B1 reply: 62 61 B1 <liters> ...
bool parseFuel61B1Response(const String &response)
{
  String clean = cleanFuelResponse(response);
  int idx = clean.indexOf("6261B1");

  if (idx < 0 || (int)clean.length() < idx + 8)
  {
    return false;
  }

  int raw = hexByteToInt(clean.substring(idx + 6, idx + 8));

  if (raw < 0 || raw > 255)
  {
    return false;
  }

  Serial.print("[FUEL] 61B1 raw=");
  Serial.print(raw);
  Serial.print(" -> ");
  Serial.print(raw * FUEL_61B1_LITERS_PER_COUNT, 1);
  Serial.println(" L");

  return setFuelLiters(raw * FUEL_61B1_LITERS_PER_COUNT);
}

// Standard 01 2F reply: 41 2F <A>, level % = 100 * A / 255.
bool parseFuelPercentResponse(const String &response)
{
  String clean = cleanFuelResponse(response);
  int idx = clean.indexOf("412F");

  if (idx < 0 || (int)clean.length() < idx + 6)
  {
    return false;
  }

  int A = hexByteToInt(clean.substring(idx + 4, idx + 6));

  if (A < 0 || A > 255)
  {
    return false;
  }

  float percent = A * 100.0f / 255.0f;

  Serial.print("[FUEL] 012F A=");
  Serial.print(A);
  Serial.print(" -> ");
  Serial.print(percent, 1);
  Serial.println(" %");

  return setFuelLiters(percent * FUEL_TANK_LITERS / 100.0f);
}

// Core 0 (obdPollTask). Only while the fuel screen is shown: reads the level
// right away, then every FUEL_POLL_INTERVAL (FUEL_RETRY_INTERVAL after a
// failure). A Mazda read switches to header 0x720 and straight back to 7DF,
// so the speed / MAF / RPM polling in between (pollObdLiveData) keeps the
// normal header, and leaving the screen needs no cleanup.
void pollFuelLevel()
{
  if (!bleConnected || !obdReady || !obdInitDone || !obdCharacteristic ||
      currentScreen != SCREEN_FUEL)
  {
    fuelScreenActive = false;
    fuelUseStandardPid = false;   // try the Mazda PID again next time
    fuel61B1Failures = 0;
    return;
  }

  unsigned long now = millis();
  bool readNow = false;

  if (!fuelScreenActive)
  {
    fuelScreenActive = true;
    readNow = true;               // first read as soon as the screen opens
  }

  if (hasLiveFuel && lastFuelUpdateMs > 0 && now - lastFuelUpdateMs > FUEL_STALE_TIME)
  {
    hasLiveFuel = false;
    obdLiveDataChanged = true;
  }

  unsigned long interval = fuelLastReadOk ? FUEL_POLL_INTERVAL : FUEL_RETRY_INTERVAL;

  if (!readNow && now - lastFuelPollTime < interval)
  {
    return;
  }

  lastFuelPollTime = now;

  bool ok = false;

  if (!fuelUseStandardPid)
  {
    sendObdCommand("AT SH 720", 700);
    String response = sendObdCommand("2261B1", 900);
    sendObdCommand("AT SH 7DF", 350);   // back to the normal header right away

    Serial.print("[FUEL] 2261B1 -> ");
    Serial.println(response);

    ok = parseFuel61B1Response(response);

    if (ok)
    {
      fuel61B1Failures = 0;
    }
    else if (++fuel61B1Failures >= FUEL_61B1_MAX_FAILURES)
    {
      Serial.println("[FUEL] 22 61B1 not answering, switching to standard PID 012F");
      fuelUseStandardPid = true;
    }
  }
  else
  {
    String response = sendObdCommand("012F", 350);
    ok = parseFuelPercentResponse(response);
  }

  fuelLastReadOk = ok;
  obdLiveDataChanged = true;   // loop() redraws on core 1
}

void pollObdLiveData();
void pollCanListen();
void stopCanListen();
void resetCanListen();
void pollPedalListen();
void stopPedalListen();
void resetPedalListen();
void clearPedalPageValues();
void stopObdMonitor();
bool updateRpmGaugeInPlace();
int shownSpeedFromKph(float kph);
int displayedRpm(int rpm);
bool obdLatencyLabelText(char *text, size_t size, uint32_t *color);
ShiftArcGeometry getShiftArcGeometry(int arcStyle);
void drawShiftLights(int rpm, bool showLights, int arcStyle, ShiftDotObjects *keep = nullptr);
void setShiftDotLevel(ShiftDotObjects &dot, int level, uint32_t color, const ShiftArcGeometry &g);
int getShiftDotLevel(int rpm, bool showLights, int pair, int pairCount);
bool parseObdResponse(const String &command, const String &response);
void resetObdMultiPid();
bool checkDoubleTap(int x, int y);
void toggleNightMode();
void parseObdResponseRaw(const String &command, const String &response);
void resetObdValueHold();
void parseBatteryVoltage(const String &response);
void parseControlModuleVoltage(const String &response);
void parseRpm(const String &response);
void parseSpeed(const String &response);
void parseCoolantTemp(const String &response);
void parseThrottlePosition(const String &response);
void parseIntakeAirTemp(const String &response);
void parseMafAirflow(const String &response);
void pollTpmsDebug();
bool parseTpmsResponse(int wheelIndex, const String &response);
int hexByteToInt(const String &token);

lv_obj_t *createCircleMenuButton(
  lv_obj_t *parent,
  const char *symbol,
  const char *labelText,
  int cx,
  int cy,
  uint32_t borderColor,
  uint32_t symbolColor,
  uint32_t labelColor
);

lv_obj_t *createCircleButtonCustom(
  lv_obj_t *parent,
  const char *symbol,
  const char *labelText,
  int cx,
  int cy,
  int circleSize,
  int labelOffsetY,
  const lv_font_t *symbolFont,
  const lv_font_t *labelFont,
  uint32_t borderColor,
  uint32_t symbolColor,
  uint32_t labelColor
);

int wrapRingColor(int colorMode);
int getCurrentRingColor();
void applyRingColorForScreen(int screen, int colorMode);

uint32_t getRingGlowColor(int mode);
uint32_t getRingMainColor(int mode);
uint32_t getRingHighlightColor(int mode);
uint32_t getRingInnerColor(int mode);

