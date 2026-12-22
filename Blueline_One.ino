#include <Arduino.h>
#include <Wire.h>
#include <lvgl.h>
#include <Preferences.h>
#include <math.h>

#include <BLEDevice.h>
#include <BLEUtils.h>
#include <BLEScan.h>
#include <BLEAdvertisedDevice.h>
#include <BLEClient.h>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>

#include "Arduino_GFX_Library.h"
#include "pin_config.h"
#include "TouchDrv.hpp"

#include <XPowersLib.h>
#define BLUELINE_HAS_XPOWERS 1

// =====================================================
// BlueLine One v156.1 - v156 + centered sun brightness overlay
// =====================================================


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
static lv_color_t draw_buf[LCD_WIDTH * 20];

// Inverted mode rotates LVGL's active partial flush buffer in place.
// This avoids temporary-buffer lifetime / QSPI transfer artifacts.

lv_obj_t *screenRoot = nullptr;
lv_obj_t *ringLayer = nullptr;
lv_obj_t *contentLayer = nullptr;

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
#define SCREEN_RING_SETUP     17   // Settings -> SCREENS -> RING (ring color page)
#define SCREEN_FUEL           18
#define SCREEN_BATTERY_SETUP  19   // Settings -> BATTERY (battery type)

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
  SCREEN_FUEL      // added last so the saved hidden-screen bits of the others keep their places
};
const int GAUGE_COUNT = sizeof(GAUGE_ORDER) / sizeof(GAUGE_ORDER[0]);

// Names shown on the SCREENS setup page, same order as GAUGE_ORDER.
const char *const GAUGE_NAMES[] = {
  "ALL-IN-ONE",
  "RPM",
  "SPEED",
  "THROTTLE",
  "INTAKE AIR",
  "COOLANT",
  "BATTERY",
  "TPMS",
  "AIRFLOW",
  "MPG",
  "FUEL"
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
#define UNITS_ITEM_FUEL_LEVEL 5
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

const int RING_COLOR_COUNT = 9;   // presets 0..8, OFF last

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

// =====================================================
// Live OBD Values
// =====================================================

float liveBatteryVoltage = 0.0;
bool hasLiveVoltage = false;

const float BATTERY_MIN_VOLTAGE = 11.8;
const float BATTERY_MAX_VOLTAGE = 13.6;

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

int liveCoolantTempC = 0;
bool hasLiveCoolantTemp = false;

int liveThrottlePercent = 0;
bool hasLiveThrottle = false;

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
const float FUEL_RESERVE_LITERS = 5.6f;          // bar is empty here (1/8 tank); the amount left shows below it
const float FUEL_61B1_LITERS_PER_COUNT = 1.0f;
const float LITERS_PER_US_GALLON = 3.78541f;
const int FUEL_61B1_MAX_FAILURES = 3;
const unsigned long FUEL_POLL_INTERVAL = 10000;  // fuel level changes slowly
const unsigned long FUEL_RETRY_INTERVAL = 2000;  // after a failed read
const unsigned long FUEL_STALE_TIME = 35000;     // ~3 missed reads

#define FUEL_LEVEL_UNIT_GAL 0
#define FUEL_LEVEL_UNIT_L   1

int fuelLevelUnitMode = FUEL_LEVEL_UNIT_GAL;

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

BLEClient *bleClient = nullptr;
BLERemoteCharacteristic *obdCharacteristic = nullptr;      // notify / RX characteristic
BLERemoteCharacteristic *obdWriteCharacteristic = nullptr; // write / TX characteristic

// =====================================================
// BLE OBD Profiles
// =====================================================
//
// Different BLE ELM327-style adapters expose different GATT layouts.
// BlueLine One v141 automatically tries several common profiles.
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
const unsigned long OBD_VALUE_HOLD_MS = 1000;

#define OBD_POLL_VOLTAGE  0
#define OBD_POLL_RPM      1
#define OBD_POLL_SPEED    2
#define OBD_POLL_COOLANT  3
#define OBD_POLL_THROTTLE 4
#define OBD_POLL_INTAKE_AIR 5
#define OBD_POLL_AIRFLOW    6

int obdPollStep = OBD_POLL_VOLTAGE;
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

// Keep saved v155 manual mode IDs. Legacy DIM (0) is migrated to BRIGHT.
#define BRIGHTNESS_MEDIUM 1
#define BRIGHTNESS_BRIGHT 2
#define BRIGHTNESS_AUTO   3

const int BRIGHTNESS_MEDIUM_VALUE = 150;
const int BRIGHTNESS_BRIGHT_VALUE = 255;
int brightnessMode = BRIGHTNESS_BRIGHT;  // Core 1 only
int appliedBrightness = -1;              // Core 1 only

// The UI publishes AUTO selection; the OBD task publishes a timestamped
// lighting sample. A generation prevents an in-flight read from a previous
// selection or connection from being applied to a new AUTO session.
portMUX_TYPE autoBrightnessMux = portMUX_INITIALIZER_UNLOCKED;
bool autoBrightnessEnabled = false;
uint32_t autoBrightnessGeneration = 0;
int autoTailState = -1;  // -1 unknown, 0 off, 1 on
uint32_t autoTailSampleMs = 0;
const uint32_t AUTO_TAIL_POLL_MS = 5000;
const uint32_t AUTO_TAIL_RETRY_MS = 10000;
const uint32_t AUTO_TAIL_STALE_MS = 15000;
const uint32_t AUTO_TAIL_MONITOR_MS = 750;

// Transient brightness confirmation; owned exclusively by the UI core.
const uint32_t BRIGHTNESS_OVERLAY_MS = 1200;
lv_obj_t *brightnessOverlay = nullptr;
lv_obj_t *brightnessOverlayLabel = nullptr;
uint32_t brightnessOverlayShownMs = 0;

void resetAutoBrightnessState(bool enabled)
{
  portENTER_CRITICAL(&autoBrightnessMux);
  autoBrightnessEnabled = enabled;
  ++autoBrightnessGeneration;
  autoTailState = -1;
  autoTailSampleMs = 0;
  portEXIT_CRITICAL(&autoBrightnessMux);
}

bool getAutoBrightnessRequest(uint32_t &generation)
{
  portENTER_CRITICAL(&autoBrightnessMux);
  bool enabled = autoBrightnessEnabled;
  generation = autoBrightnessGeneration;
  portEXIT_CRITICAL(&autoBrightnessMux);
  return enabled;
}

void publishAutoTailState(uint32_t generation, int state)
{
  uint32_t now = millis();
  portENTER_CRITICAL(&autoBrightnessMux);
  if (autoBrightnessEnabled && autoBrightnessGeneration == generation)
  {
    autoTailState = state;
    autoTailSampleMs = now;
  }
  portEXIT_CRITICAL(&autoBrightnessMux);
}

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

const int SHIFT_RPM_MIN = 5000;
const int SHIFT_RPM_MAX = 9000;
const int SHIFT_START_RPM_MIN = 750;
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
void showBleMenu();
void showShiftSettings();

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
float getLiveSpeedMph();
float getCurrentMpgEstimate(bool &hasMpg);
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
void saveFuelLevelUnitSettings();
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
void drawAllInOneThrottleBars(int percent, bool hasData, uint32_t activeColor);
void drawAllInOneDivider();
void drawCoolantIcon(uint32_t iconColor);
void drawIntakeAirIcon(uint32_t iconColor);
void drawAirflowIcon(uint32_t iconColor);
void drawTpmsTire(int x, int y, const char *cornerLabel, float psi, bool hasData, uint32_t color);
uint32_t getTpmsColor(float psi, bool hasData);
uint32_t getTpmsStatusLineColor(float psi, bool hasData);
void saveTpmsUnitSettings();
void drawThrottleSegments(int percent, bool hasData, uint32_t activeColor);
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

int getBrightnessValue();
void applyBrightness();
void cycleBrightness();
bool isGaugeScreen();
bool checkDoubleTap(int x, int y);
void saveBrightnessSettings();

void onObdNotify(BLERemoteCharacteristic *characteristic, uint8_t *data, size_t length, bool isNotify);
void clearObdRxBuffer();
bool sendObdCommandRaw(const String &command);
String sendObdCommand(const String &command, unsigned long timeoutMs = 350);
void recordObdLatency(bool gotPrompt, unsigned long elapsedMs);
void resetObdLatency();
void drawObdLatencyLabel();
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
  if (!bleConnected || !obdReady || !obdInitDone || obdCharacteristic == nullptr)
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
  if (!bleConnected || !obdReady || !obdInitDone || obdCharacteristic == nullptr ||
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
bool parseObdResponse(const String &command, const String &response);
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

lv_obj_t *createButton(
  lv_obj_t *parent,
  const char *text,
  int x,
  int y,
  int w,
  int h,
  uint32_t borderColor,
  uint32_t textColor
);

lv_obj_t *createBigButton(
  lv_obj_t *parent,
  const char *text,
  int x,
  int y,
  int w,
  int h,
  uint32_t borderColor,
  uint32_t textColor
);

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

// =====================================================
// LVGL Flush
// =====================================================

// The CO5300 can only write windows that start on an even column/row and
// span an even number of pixels. Odd-aligned partial updates land shifted
// and leave garbled glyph fragments, so round every invalidated area out to
// even bounds before LVGL renders it. (Full-screen redraws are always
// aligned, which is why this only showed once pages redrew partially.)
// The 180-degree flip in my_disp_flush keeps the alignment: 465 - odd x2 is even.
void roundInvalidArea(lv_event_t *e)
{
  lv_area_t *area = (lv_area_t *)lv_event_get_param(e);

  area->x1 &= ~1;   // start down to even
  area->y1 &= ~1;
  area->x2 |= 1;    // end up to odd, so the width/height is even
  area->y2 |= 1;
}

void my_disp_flush(lv_display_t *disp, const lv_area_t *area, uint8_t *px_map)
{
  int32_t w = lv_area_get_width(area);
  int32_t h = lv_area_get_height(area);
  uint16_t *src = (uint16_t *)px_map;

  if (displayRotationMode == DISPLAY_ROTATION_INVERTED)
  {
    // Stable true 180-degree rotation.
    //
    // Reverse the active LVGL flush buffer IN PLACE. Because this is the
    // same buffer LVGL owns for the duration of the flush, the pixel data
    // remains valid until lv_display_flush_ready() is called.
    //
    // Reversing all pixels performs both axes at once:
    //   [top-left ... bottom-right]
    // becomes
    //   [bottom-right ... top-left]
    //
    // Then place the rotated rectangle at its 180-degree destination.
    int32_t pixelCount = w * h;

    for (int32_t i = 0, j = pixelCount - 1; i < j; i++, j--)
    {
      uint16_t temp = src[i];
      src[i] = src[j];
      src[j] = temp;
    }

    int32_t dstX = (LCD_WIDTH - 1) - area->x2;
    int32_t dstY = (LCD_HEIGHT - 1) - area->y2;

    gfx->draw16bitRGBBitmap(
      dstX,
      dstY,
      src,
      w,
      h
    );
  }
  else
  {
    gfx->draw16bitRGBBitmap(
      area->x1,
      area->y1,
      src,
      w,
      h
    );
  }

  lv_display_flush_ready(disp);
}

// =====================================================
// Utility
// =====================================================

bool isInRect(int touchX, int touchY, int x, int y, int w, int h)
{
  return touchX >= x &&
         touchX <= x + w &&
         touchY >= y &&
         touchY <= y + h;
}

// Deletes the children one by one instead of lv_obj_clean(), which
// invalidates the whole (full-screen) layer first. This way only the areas
// the old and new objects cover get re-rendered. (LVGL still falls back to a
// full-screen redraw when a page has more than ~32 separate objects, e.g.
// the shift-light dots.)
void clearLayer(lv_obj_t *layer)
{
  if (layer == nullptr)
  {
    return;
  }

  uint32_t count = lv_obj_get_child_count(layer);

  while (count > 0)
  {
    count--;
    lv_obj_delete(lv_obj_get_child(layer, (int32_t)count));
  }
}

lv_obj_t *createSolidRect(
  lv_obj_t *parent,
  int w,
  int h,
  int x,
  int y,
  uint32_t color,
  lv_opa_t opacity,
  int radius
)
{
  lv_obj_t *obj = lv_obj_create(parent);
  lv_obj_set_size(obj, w, h);
  lv_obj_align(obj, LV_ALIGN_CENTER, x, y);
  lv_obj_set_style_bg_color(obj, lv_color_hex(color), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(obj, opacity, LV_PART_MAIN);
  lv_obj_set_style_border_width(obj, 0, LV_PART_MAIN);
  lv_obj_set_style_radius(obj, radius, LV_PART_MAIN);
  lv_obj_set_style_pad_all(obj, 0, LV_PART_MAIN);
  lv_obj_clear_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
  return obj;
}

// =====================================================
// LVGL Helpers
// =====================================================

lv_obj_t *createRing(
  lv_obj_t *parent,
  int size,
  int borderWidth,
  uint32_t color,
  lv_opa_t opacity
)
{
  lv_obj_t *ring = lv_obj_create(parent);

  lv_obj_set_size(ring, size, size);
  lv_obj_center(ring);

  lv_obj_set_style_bg_opa(ring, LV_OPA_TRANSP, LV_PART_MAIN);
  lv_obj_set_style_border_color(ring, lv_color_hex(color), LV_PART_MAIN);
  lv_obj_set_style_border_width(ring, borderWidth, LV_PART_MAIN);
  lv_obj_set_style_border_opa(ring, opacity, LV_PART_MAIN);
  lv_obj_set_style_radius(ring, LV_RADIUS_CIRCLE, LV_PART_MAIN);
  lv_obj_set_style_pad_all(ring, 0, LV_PART_MAIN);
  lv_obj_set_style_outline_width(ring, 0, LV_PART_MAIN);
  lv_obj_set_style_shadow_width(ring, 0, LV_PART_MAIN);

  lv_obj_clear_flag(ring, LV_OBJ_FLAG_SCROLLABLE);

  return ring;
}

lv_obj_t *createLabel(
  lv_obj_t *parent,
  const char *text,
  const lv_font_t *font,
  uint32_t color,
  int x,
  int y
)
{
  lv_obj_t *label = lv_label_create(parent);

  lv_label_set_text(label, text);
  lv_obj_set_style_text_font(label, font, LV_PART_MAIN);
  lv_obj_set_style_text_color(label, lv_color_hex(color), LV_PART_MAIN);
  lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
  lv_obj_align(label, LV_ALIGN_CENTER, x, y);

  return label;
}

lv_obj_t *createButton(
  lv_obj_t *parent,
  const char *text,
  int x,
  int y,
  int w,
  int h,
  uint32_t borderColor,
  uint32_t textColor
)
{
  lv_obj_t *btn = lv_obj_create(parent);

  lv_obj_set_size(btn, w, h);
  lv_obj_align(btn, LV_ALIGN_TOP_LEFT, x, y);

  lv_obj_set_style_bg_opa(btn, LV_OPA_TRANSP, LV_PART_MAIN);
  lv_obj_set_style_border_color(btn, lv_color_hex(borderColor), LV_PART_MAIN);
  lv_obj_set_style_border_width(btn, 2, LV_PART_MAIN);
  lv_obj_set_style_radius(btn, 10, LV_PART_MAIN);
  lv_obj_set_style_pad_all(btn, 0, LV_PART_MAIN);

  lv_obj_clear_flag(btn, LV_OBJ_FLAG_SCROLLABLE);

  lv_obj_t *label = lv_label_create(btn);
  lv_label_set_text(label, text);
  lv_obj_set_style_text_font(label, &Xolonium_pn4D18pt7b, LV_PART_MAIN);
  lv_obj_set_style_text_color(label, lv_color_hex(textColor), LV_PART_MAIN);

  lv_obj_center(label);

  return btn;
}

lv_obj_t *createBigButton(
  lv_obj_t *parent,
  const char *text,
  int x,
  int y,
  int w,
  int h,
  uint32_t borderColor,
  uint32_t textColor
)
{
  lv_obj_t *btn = lv_obj_create(parent);

  lv_obj_set_size(btn, w, h);
  lv_obj_align(btn, LV_ALIGN_TOP_LEFT, x, y);

  lv_obj_set_style_bg_opa(btn, LV_OPA_TRANSP, LV_PART_MAIN);
  lv_obj_set_style_border_color(btn, lv_color_hex(borderColor), LV_PART_MAIN);
  lv_obj_set_style_border_width(btn, 2, LV_PART_MAIN);
  lv_obj_set_style_radius(btn, 10, LV_PART_MAIN);
  lv_obj_set_style_pad_all(btn, 0, LV_PART_MAIN);

  lv_obj_clear_flag(btn, LV_OBJ_FLAG_SCROLLABLE);

  lv_obj_t *label = lv_label_create(btn);
  lv_label_set_text(label, text);

  // Bigger + / - text
  lv_obj_set_style_text_font(label, &Xolonium_pn4D32pt7b, LV_PART_MAIN);
  lv_obj_set_style_text_color(label, lv_color_hex(textColor), LV_PART_MAIN);

  lv_obj_center(label);

  return btn;
}


lv_obj_t *createCircleMenuButton(
  lv_obj_t *parent,
  const char *symbol,
  const char *labelText,
  int cx,
  int cy,
  uint32_t borderColor,
  uint32_t symbolColor,
  uint32_t labelColor
)
{
  const int circleSize = 76;

  int offsetX = cx - (LCD_WIDTH / 2);
  int offsetY = cy - (LCD_HEIGHT / 2);

  // Circle tap target
  lv_obj_t *circle = lv_obj_create(parent);
  lv_obj_set_size(circle, circleSize, circleSize);
  lv_obj_align(circle, LV_ALIGN_CENTER, offsetX, offsetY);

  lv_obj_set_style_bg_opa(circle, LV_OPA_TRANSP, LV_PART_MAIN);
  lv_obj_set_style_border_color(circle, lv_color_hex(borderColor), LV_PART_MAIN);
  lv_obj_set_style_border_width(circle, 3, LV_PART_MAIN);
  lv_obj_set_style_radius(circle, LV_RADIUS_CIRCLE, LV_PART_MAIN);
  lv_obj_set_style_pad_all(circle, 0, LV_PART_MAIN);
  lv_obj_clear_flag(circle, LV_OBJ_FLAG_SCROLLABLE);

  // Soft inner glow
  lv_obj_t *glow = lv_obj_create(parent);
  lv_obj_set_size(glow, circleSize - 12, circleSize - 12);
  lv_obj_align(glow, LV_ALIGN_CENTER, offsetX, offsetY);
  lv_obj_set_style_bg_color(glow, lv_color_hex(borderColor), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(glow, LV_OPA_20, LV_PART_MAIN);
  lv_obj_set_style_border_width(glow, 0, LV_PART_MAIN);
  lv_obj_set_style_radius(glow, LV_RADIUS_CIRCLE, LV_PART_MAIN);
  lv_obj_set_style_pad_all(glow, 0, LV_PART_MAIN);
  lv_obj_clear_flag(glow, LV_OBJ_FLAG_SCROLLABLE);

  // Keep the border above the glow
  lv_obj_move_foreground(circle);

  lv_obj_t *symbolLabel = lv_label_create(circle);
  lv_label_set_text(symbolLabel, symbol);
  lv_obj_set_style_text_font(symbolLabel, &Xolonium_pn4D24pt7b, LV_PART_MAIN);
  lv_obj_set_style_text_color(symbolLabel, lv_color_hex(symbolColor), LV_PART_MAIN);
  lv_obj_center(symbolLabel);

  lv_obj_t *textLabel = lv_label_create(parent);
  lv_label_set_text(textLabel, labelText);

  // Keep all BLE menu labels the same size, including RECONNECT
  lv_obj_set_style_text_font(textLabel, &Xolonium_pn4D18pt7b, LV_PART_MAIN);

  lv_obj_set_style_text_color(textLabel, lv_color_hex(labelColor), LV_PART_MAIN);
  lv_obj_set_style_text_align(textLabel, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
  lv_obj_align(textLabel, LV_ALIGN_CENTER, offsetX, offsetY + 56);

  return circle;
}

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
)
{
  int offsetX = cx - (LCD_WIDTH / 2);
  int offsetY = cy - (LCD_HEIGHT / 2);

  lv_obj_t *circle = lv_obj_create(parent);
  lv_obj_set_size(circle, circleSize, circleSize);
  lv_obj_align(circle, LV_ALIGN_CENTER, offsetX, offsetY);

  lv_obj_set_style_bg_opa(circle, LV_OPA_TRANSP, LV_PART_MAIN);
  lv_obj_set_style_border_color(circle, lv_color_hex(borderColor), LV_PART_MAIN);
  lv_obj_set_style_border_width(circle, 3, LV_PART_MAIN);
  lv_obj_set_style_radius(circle, LV_RADIUS_CIRCLE, LV_PART_MAIN);
  lv_obj_set_style_pad_all(circle, 0, LV_PART_MAIN);
  lv_obj_clear_flag(circle, LV_OBJ_FLAG_SCROLLABLE);

  lv_obj_t *glow = lv_obj_create(parent);
  lv_obj_set_size(glow, circleSize - 12, circleSize - 12);
  lv_obj_align(glow, LV_ALIGN_CENTER, offsetX, offsetY);
  lv_obj_set_style_bg_color(glow, lv_color_hex(borderColor), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(glow, LV_OPA_20, LV_PART_MAIN);
  lv_obj_set_style_border_width(glow, 0, LV_PART_MAIN);
  lv_obj_set_style_radius(glow, LV_RADIUS_CIRCLE, LV_PART_MAIN);
  lv_obj_set_style_pad_all(glow, 0, LV_PART_MAIN);
  lv_obj_clear_flag(glow, LV_OBJ_FLAG_SCROLLABLE);

  lv_obj_move_foreground(circle);

  lv_obj_t *symbolLabel = lv_label_create(circle);
  lv_label_set_text(symbolLabel, symbol);
  lv_obj_set_style_text_font(symbolLabel, symbolFont, LV_PART_MAIN);
  lv_obj_set_style_text_color(symbolLabel, lv_color_hex(symbolColor), LV_PART_MAIN);
  lv_obj_center(symbolLabel);

  lv_obj_t *textLabel = lv_label_create(parent);
  lv_label_set_text(textLabel, labelText);
  lv_obj_set_style_text_font(textLabel, labelFont, LV_PART_MAIN);
  lv_obj_set_style_text_color(textLabel, lv_color_hex(labelColor), LV_PART_MAIN);
  lv_obj_set_style_text_align(textLabel, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
  lv_obj_align(textLabel, LV_ALIGN_CENTER, offsetX, offsetY + labelOffsetY);

  return circle;
}

lv_obj_t *createDot(
  lv_obj_t *parent,
  int x,
  int y,
  int size,
  uint32_t color,
  lv_opa_t opacity
)
{
  lv_obj_t *dot = lv_obj_create(parent);

  lv_obj_set_size(dot, size, size);
  lv_obj_align(dot, LV_ALIGN_CENTER, x, y);

  lv_obj_set_style_bg_color(dot, lv_color_hex(color), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(dot, opacity, LV_PART_MAIN);
  lv_obj_set_style_border_width(dot, 0, LV_PART_MAIN);
  lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, LV_PART_MAIN);
  lv_obj_set_style_pad_all(dot, 0, LV_PART_MAIN);

  lv_obj_clear_flag(dot, LV_OBJ_FLAG_SCROLLABLE);

  return dot;
}

// =====================================================
// Bluetooth / Gear Icons
// =====================================================

void openBleMenu()
{
  bleMenuState = BLE_MENU_MAIN;
  bleStatusText = bleConnected ? "CONNECTED" : "READY";
  currentScreen = SCREEN_BLE_MENU;
  redrawUI();
}

void drawCoolantIcon(uint32_t iconColor)
{
  // Simple dashboard-style coolant thermometer icon.
  // Uses LVGL shapes instead of emoji so it renders consistently.

  const int stemX = 0;
  const int stemY = 96;   // +30 px lower than the original 66
  const int bulbY = 130;  // +30 px lower than the original 100

  // Soft glow behind the thermometer bulb.
  createDot(contentLayer, stemX, bulbY, 38, iconColor, LV_OPA_20);

  // Thermometer stem and bulb.
  createSolidRect(contentLayer, 10, 58, stemX, stemY, iconColor, LV_OPA_COVER, 5);
  createDot(contentLayer, stemX, bulbY, 28, iconColor, LV_OPA_COVER);

  // Thermometer tick marks.
  createSolidRect(contentLayer, 17, 4, stemX + 14, stemY - 18, iconColor, LV_OPA_COVER, 2);
  createSolidRect(contentLayer, 14, 4, stemX + 12, stemY - 5, iconColor, LV_OPA_COVER, 2);
  createSolidRect(contentLayer, 17, 4, stemX + 14, stemY + 8, iconColor, LV_OPA_COVER, 2);

  // Coolant wave lines below the bulb.
  createSolidRect(contentLayer, 20, 4, -24, 153, iconColor, LV_OPA_COVER, 2);
  createSolidRect(contentLayer, 24, 4, 0, 153, iconColor, LV_OPA_COVER, 2);
  createSolidRect(contentLayer, 20, 4, 24, 153, iconColor, LV_OPA_COVER, 2);

  createSolidRect(contentLayer, 20, 4, -14, 164, iconColor, LV_OPA_80, 2);
  createSolidRect(contentLayer, 24, 4, 10, 164, iconColor, LV_OPA_80, 2);
}

void drawIntakeAirIcon(uint32_t iconColor)
{
  // Simple intake-air icon drawn with LVGL shapes:
  // filter box on the left, airflow lines and dots moving right.

  const int iconY = 102;  // +20 px lower

  // Soft glow behind the intake icon.
  createDot(contentLayer, 0, iconY, 96, iconColor, LV_OPA_10);

  // Filter box outline.
  lv_obj_t *filterBox = lv_obj_create(contentLayer);
  lv_obj_set_size(filterBox, 64, 56);
  lv_obj_align(filterBox, LV_ALIGN_CENTER, -52, iconY);
  lv_obj_set_style_bg_opa(filterBox, LV_OPA_TRANSP, LV_PART_MAIN);
  lv_obj_set_style_border_color(filterBox, lv_color_hex(iconColor), LV_PART_MAIN);
  lv_obj_set_style_border_width(filterBox, 4, LV_PART_MAIN);
  lv_obj_set_style_radius(filterBox, 6, LV_PART_MAIN);
  lv_obj_set_style_pad_all(filterBox, 0, LV_PART_MAIN);
  lv_obj_clear_flag(filterBox, LV_OBJ_FLAG_SCROLLABLE);

  // Filter ribs.
  createSolidRect(contentLayer, 5, 38, -70, iconY, iconColor, LV_OPA_COVER, 2);
  createSolidRect(contentLayer, 5, 38, -58, iconY, iconColor, LV_OPA_COVER, 2);
  createSolidRect(contentLayer, 5, 38, -46, iconY, iconColor, LV_OPA_COVER, 2);
  createSolidRect(contentLayer, 5, 38, -34, iconY, iconColor, LV_OPA_COVER, 2);

  // Intake neck / airflow path.
  createSolidRect(contentLayer, 34, 7, -6, iconY - 17, iconColor, LV_OPA_COVER, 4);
  createSolidRect(contentLayer, 34, 7, -6, iconY + 17, iconColor, LV_OPA_COVER, 4);

  // Airflow lines.
  createSolidRect(contentLayer, 42, 5, 42, iconY - 20, iconColor, LV_OPA_COVER, 3);
  createSolidRect(contentLayer, 34, 5, 48, iconY, iconColor, LV_OPA_COVER, 3);
  createSolidRect(contentLayer, 42, 5, 42, iconY + 20, iconColor, LV_OPA_COVER, 3);

  // Air dots.
  createDot(contentLayer, 78, iconY - 20, 9, iconColor, LV_OPA_COVER);
  createDot(contentLayer, 86, iconY, 9, iconColor, LV_OPA_90);
  createDot(contentLayer, 78, iconY + 20, 9, iconColor, LV_OPA_80);
}

// =====================================================
// Ring Color Helpers
// =====================================================

int wrapRingColor(int colorMode)
{
  // Custom slider colors are kept as they are.
  if (isCustomRing(colorMode))
  {
    return colorMode;
  }

  if (colorMode < 0)
  {
    return RING_COLOR_COUNT - 1;
  }

  if (colorMode >= RING_COLOR_COUNT)
  {
    return 0;
  }

  return colorMode;
}

// Which gauge's ring color a screen uses. Non-gauge screens borrow one:
// shift setup uses RPM, the BLE menu uses the last gauge, and SCREENS and
// its RING page use the gauge being edited (so the ring previews it).
int ringColorScreenFor(int screen)
{
  if (screen == SCREEN_SHIFT_SETTINGS) return SCREEN_RPM;
  if (screen == SCREEN_BLE_MENU) return lastGaugeScreen;
  if (screen == SCREEN_SCREENS_SETUP || screen == SCREEN_RING_SETUP)
  {
    return GAUGE_ORDER[screensEditIndex];
  }
  return screen;
}

int getRingColorForScreen(int screen)
{
  int gaugeIndex = gaugeOrderIndex(screen);
  if (gaugeIndex >= 0 && (ringOffMask & (1UL << gaugeIndex)))
  {
    return RING_OFF;
  }

  switch (screen)
  {
    case SCREEN_ALL_IN_ONE: return allInOneRingColor;
    case SCREEN_RPM:        return rpmRingColor;
    case SCREEN_SPEED:      return speedRingColor;
    case SCREEN_COOLANT:    return coolantRingColor;
    case SCREEN_THROTTLE:   return throttleRingColor;
    case SCREEN_INTAKE_AIR: return intakeAirRingColor;
    case SCREEN_AIRFLOW:    return airflowRingColor;
    case SCREEN_MPG:        return mpgRingColor;
    case SCREEN_TPMS:       return tpmsRingColor;
    case SCREEN_FUEL:       return fuelRingColor;
    default:                return batteryRingColor;
  }
}

// Changes a gauge's ring color in memory only. The RING page uses this for
// its live preview and saves once, on OK.
void applyRingColorForScreen(int screen, int colorMode)
{
  colorMode = wrapRingColor(colorMode);

  switch (screen)
  {
    case SCREEN_ALL_IN_ONE: allInOneRingColor = colorMode;  break;
    case SCREEN_RPM:        rpmRingColor = colorMode;       break;
    case SCREEN_SPEED:      speedRingColor = colorMode;     break;
    case SCREEN_COOLANT:    coolantRingColor = colorMode;   break;
    case SCREEN_THROTTLE:   throttleRingColor = colorMode;  break;
    case SCREEN_INTAKE_AIR: intakeAirRingColor = colorMode; break;
    case SCREEN_AIRFLOW:    airflowRingColor = colorMode;   break;
    case SCREEN_MPG:        mpgRingColor = colorMode;       break;
    case SCREEN_TPMS:       tpmsRingColor = colorMode;      break;
    case SCREEN_FUEL:       fuelRingColor = colorMode;      break;
    default:                batteryRingColor = colorMode;   break;
  }
}

int getCurrentRingColor()
{
  return getRingColorForScreen(ringColorScreenFor(currentScreen));
}

// Fully saturated, full brightness color for a hue (0..359) as 0xRRGGBB.
uint32_t hueToRgb(int hue)
{
  hue = ((hue % 360) + 360) % 360;

  int sector = hue / 60;
  int f = (hue % 60) * 255 / 60;   // 0..255 ramp within the sector
  int up = f;
  int down = 255 - f;
  int r, g, b;

  switch (sector)
  {
    case 0:  r = 255;  g = up;   b = 0;    break;   // red -> yellow
    case 1:  r = down; g = 255;  b = 0;    break;   // yellow -> green
    case 2:  r = 0;    g = 255;  b = up;   break;   // green -> cyan
    case 3:  r = 0;    g = down; b = 255;  break;   // cyan -> blue
    case 4:  r = up;   g = 0;    b = 255;  break;   // blue -> magenta
    default: r = 255;  g = 0;    b = down; break;   // magenta -> red
  }

  return ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
}

// Each channel scaled by percent (0..100): darker shades.
uint32_t scaleRgb(uint32_t color, int percent)
{
  uint32_t r = ((color >> 16) & 0xFF) * percent / 100;
  uint32_t g = ((color >> 8) & 0xFF) * percent / 100;
  uint32_t b = (color & 0xFF) * percent / 100;
  return (r << 16) | (g << 8) | b;
}

// Each channel moved percent (0..100) of the way to white: lighter shades.
uint32_t tintRgb(uint32_t color, int percent)
{
  uint32_t r = (color >> 16) & 0xFF;
  uint32_t g = (color >> 8) & 0xFF;
  uint32_t b = color & 0xFF;
  r += (255 - r) * percent / 100;
  g += (255 - g) * percent / 100;
  b += (255 - b) * percent / 100;
  return (r << 16) | (g << 8) | b;
}

// Custom colors use the same proportions as the hand-tuned presets:
// glow ~25% (red 0x400000), highlight ~55% toward white (red 0xFF8888),
// inner ~55% (red 0x990000, green 0x008800).
uint32_t getRingGlowColor(int mode)
{
  if (isCustomRing(mode)) return scaleRgb(hueToRgb(customRingHue(mode)), 25);

  switch (wrapRingColor(mode))
  {
    case RING_BLUE:      return 0x001040;
    case RING_RED:       return 0x400000;
    case RING_YELLOW:    return 0x403800;
    case RING_GREEN:     return 0x003000;
    case RING_PURPLE:    return 0x201040;
    case RING_MAGENTA:   return 0x400040;
    case RING_SYNTHWAVE: return 0x201040;
    case RING_OFF:       return 0x000000;
    case RING_CYAN:
    default:             return 0x004A55;
  }
}

uint32_t getRingMainColor(int mode)
{
  if (isCustomRing(mode)) return hueToRgb(customRingHue(mode));

  switch (wrapRingColor(mode))
  {
    case RING_BLUE:      return 0x0095FF;
    case RING_RED:       return 0xFF0000;
    case RING_YELLOW:    return 0xFFFF00;
    case RING_GREEN:     return 0x00FF00;
    case RING_PURPLE:    return 0x8000FF;
    case RING_MAGENTA:   return 0xFF00FF;
    case RING_SYNTHWAVE: return 0xFF00FF;
    case RING_OFF:       return 0xB0B0B0;   // ring is hidden, but buttons/labels still use this color
    case RING_CYAN:
    default:             return 0x00FFFF;
  }
}

uint32_t getRingHighlightColor(int mode)
{
  if (isCustomRing(mode)) return tintRgb(hueToRgb(customRingHue(mode)), 55);

  switch (wrapRingColor(mode))
  {
    case RING_BLUE:      return 0xAAFFFF;
    case RING_RED:       return 0xFF8888;
    case RING_YELLOW:    return 0xFFF6AA;
    case RING_GREEN:     return 0xAAFFAA;
    case RING_PURPLE:    return 0xC080FF;
    case RING_MAGENTA:   return 0xFFAAFF;
    case RING_SYNTHWAVE: return 0x00FFFF;
    case RING_OFF:       return 0xFFFFFF;
    case RING_CYAN:
    default:             return 0xAAFFFF;
  }
}

uint32_t getRingInnerColor(int mode)
{
  if (isCustomRing(mode)) return scaleRgb(hueToRgb(customRingHue(mode)), 55);

  switch (wrapRingColor(mode))
  {
    case RING_BLUE:      return 0x0033FF;
    case RING_RED:       return 0x990000;
    case RING_YELLOW:    return 0xBBAA00;
    case RING_GREEN:     return 0x008800;
    case RING_PURPLE:    return 0x400088;
    case RING_MAGENTA:   return 0x880088;
    case RING_SYNTHWAVE: return 0x8000FF;
    case RING_OFF:       return 0x707070;   // ring is hidden, but buttons/labels still use this color
    case RING_CYAN:
    default:             return 0x0095FF;
  }
}

// =====================================================
// Ring Drawing
// =====================================================

void drawRings()
{
  clearLayer(ringLayer);

  int mode = getCurrentRingColor();

  // No color / ring-off mode keeps the screen clean with no outer light ring.
  // The main Settings page never has a ring: its 3 rows of buttons use the
  // space up to the screen edge.
  if (mode == RING_OFF || currentScreen == SCREEN_SETTINGS)
  {
    return;
  }

  uint32_t glow = getRingGlowColor(mode);
  uint32_t main = getRingMainColor(mode);
  uint32_t highlight = getRingHighlightColor(mode);
  uint32_t inner = getRingInnerColor(mode);

  createRing(ringLayer, 456, 8, glow, LV_OPA_50);
  createRing(ringLayer, 446, 5, main, LV_OPA_COVER);
  createRing(ringLayer, 438, 2, highlight, LV_OPA_COVER);
  createRing(ringLayer, 430, 3, inner, LV_OPA_90);

  if (mode == RING_SYNTHWAVE)
  {
    createRing(ringLayer, 422, 2, 0x00FFFF, LV_OPA_70);
    createRing(ringLayer, 414, 2, 0x8000FF, LV_OPA_70);
  }
}

// =====================================================
// Shift Lights
// =====================================================

#define SHIFT_ARC_TOP  0   // 22 dots across the top half (All-In-One, shift setup)
#define SHIFT_ARC_WIDE 1   // 32 dots over 270 degrees, down past the middle (RPM screen)

// Color of a mirrored dot pair. pair 0 is the outermost pair (first to light).
// Smooth gradient: green -> yellow (red rises) -> red (green falls).
// The last pair is pure red, leading into the full-screen red shift alert.
uint32_t getShiftLightColor(int pair, int pairCount)
{
  float t = pairCount > 1 ? (float)pair / (pairCount - 1) : 1.0f;   // 0..1

  uint8_t r, g;

  if (t < 0.5f)
  {
    r = (uint8_t)(255.0f * t * 2.0f + 0.5f);
    g = 255;
  }
  else
  {
    r = 255;
    g = (uint8_t)(255.0f * (1.0f - t) * 2.0f + 0.5f);
  }

  return ((uint32_t)r << 16) | ((uint32_t)g << 8);
}

// RPM at which a pair lights. Pairs are spread evenly from the lights-start
// RPM up to the shift RPM; the last pair lights one step before the shift
// point, and at the shift point itself the whole screen turns red.
int getShiftLightThreshold(int pair, int pairCount)
{
  return shiftLightStartRpm + (int)((long)(shiftRpm - shiftLightStartRpm) * pair / pairCount);
}


// Full-screen layouts: a gauge whose ring color is OFF has no ring, so the
// gauges that support it (All-In-One, RPM) spread out toward the screen edge.
bool useFullScreenLayout()
{
  return getCurrentRingColor() == RING_OFF;
}

// Full-screen shift-light arc. Glow edge = 212 + 15.5 = 227.5, leaving ~5 px
// to the edge of the 466 px (radius 233) screen. Lower EDGE_DOT_RADIUS if the
// enclosure covers the outer edge of the glass.
const float EDGE_DOT_RADIUS = 212.0f;

void drawShiftLights(int rpm, bool showLights, int arcStyle)
{
  const bool wide = arcStyle == SHIFT_ARC_WIDE;
  const bool edge = wide && useFullScreenLayout();
  const int dotCount = wide ? 32 : 22;
  const float startDeg = wide ? 135.0f : 180.0f;   // 135 = 45 degrees below the middle, left side
  const float endDeg = wide ? 405.0f : 360.0f;
  // RPM screen: dots pushed out toward the ring lines (innermost ring line is
  // at radius 212-215) and made bigger. Glow edge = 195 + 14 = 209, a ~3 px gap.
  // Full-screen (no ring): out at the screen edge and as big as the spacing
  // allows. Centers are ~32 px apart there: 27 px cores leave a ~5 px gap and
  // the 31 px glows nearly touch, like a continuous light bar.
  const float RADIUS = edge ? EDGE_DOT_RADIUS : (wide ? 195.0f : 188.0f);
  const int glowSize = edge ? 31 : (wide ? 28 : 26);
  const int coreSize = edge ? 27 : (wide ? 22 : 20);
  const int offSize  = edge ? 25 : (wide ? 20 : 18);
  const int pairCount = dotCount / 2;
  const float stepDeg = (endDeg - startDeg) / (dotCount - 1);

  for (int i = 0; i < dotCount; i++)
  {
    float rad = (startDeg + i * stepDeg) * 0.01745329252f;

    int x = (int)(cosf(rad) * RADIUS);
    int y = (int)(sinf(rad) * RADIUS);

    // Dots light in mirrored pairs from both ends toward the top center.
    int pair = min(i, dotCount - 1 - i);
    uint32_t color = getShiftLightColor(pair, pairCount);
    bool lit = showLights && rpm >= getShiftLightThreshold(pair, pairCount);

    // Dot centers are ~28 px apart (top arc) / ~30 px apart (RPM arc); the glow
    // leaves a ~2 px gap so neighbouring dots still read as separate lights.
    if (lit)
    {
      createDot(contentLayer, x, y, glowSize, color, LV_OPA_50);
      createDot(contentLayer, x, y, coreSize, color, LV_OPA_COVER);
    }
    else
    {
      createDot(contentLayer, x, y, offSize, 0x252525, LV_OPA_COVER);
    }
  }
}


// =====================================================
// Shift Alert
// =====================================================
//
// At the shift RPM the All-In-One and RPM screens turn solid white (brightest
// the AMOLED can show) with only the RPM title and value on it, in red. No
// ring, no dots. Steady, not blinking, so it reads instantly.
// It clears once RPM drops SHIFT_ALERT_HYSTERESIS below the shift point, so
// hovering right at the shift point does not flicker.

void updateShiftAlert()
{
  bool rpmFresh = hasLiveRpm && (millis() - lastRpmUpdateMs < SHIFT_ALERT_RPM_STALE_MS);

  if (!rpmFresh)
  {
    shiftAlertActive = false;
  }
  else if (!shiftAlertActive && liveRpm >= shiftRpm)
  {
    shiftAlertActive = true;
  }
  else if (shiftAlertActive && liveRpm < shiftRpm - SHIFT_ALERT_HYSTERESIS)
  {
    shiftAlertActive = false;
  }
}

bool shiftAlertApplies()
{
  // Only the screens that show RPM (and the shift-light dots) show the alert.
  return shiftAlertActive && !demoMode &&
         (currentScreen == SCREEN_ALL_IN_ONE || currentScreen == SCREEN_RPM);
}

void showShiftAlert()
{
  // Already showing this RPM on this screen: nothing to redraw.
  if (shiftAlertDrawn && shiftAlertDrawnScreen == currentScreen &&
      shiftAlertDrawnRpm == liveRpm)
  {
    return;
  }

  clearLayer(ringLayer);
  clearLayer(contentLayer);
  createSolidRect(contentLayer, LCD_WIDTH, LCD_HEIGHT, 0, 0, 0xFFFFFF, LV_OPA_COVER, 0);

  // Same title and value layout as the RPM screen (ring off positions,
  // since the ring is cleared), in red on the white background.
  char rpmText[16];
  snprintf(rpmText, sizeof(rpmText), "%d", liveRpm);

  createLabel(contentLayer, "RPM", &Xolonium_pn4D60pt7b, 0xFF0000, 0, -120);
  createLabel(contentLayer, rpmText, &Xolonium_digits134, 0xFF0000, 0, -10);

  shiftAlertDrawn = true;
  shiftAlertDrawnScreen = currentScreen;
  shiftAlertDrawnRpm = liveRpm;
}

// =====================================================
// Gauge Screens
// =====================================================

void drawAllInOneDivider()
{
  int mode = getCurrentRingColor();
  uint32_t main = getRingMainColor(mode);
  const bool full = useFullScreenLayout();

  // Separator line between the top speed area and bottom data area.
  createSolidRect(contentLayer, full ? 340 : 300, 3, 0, 10, main, LV_OPA_80, 2);

  // Bottom vertical split between throttle and intake air.
  // Shorter than before so it ends above the lowest shift-light dots.
  // Full-screen: the dots moved out, so it runs down past the bigger values.
  if (full)
  {
    createSolidRect(contentLayer, 3, 110, 0, 74, main, LV_OPA_60, 2);
  }
  else
  {
    createSolidRect(contentLayer, 3, 90, 0, 64, main, LV_OPA_60, 2);
  }
}

void drawAllInOneThrottleBars(int percent, bool hasData, uint32_t activeColor)
{
  // Larger throttle bar visuals, matching the individual throttle gauge proportions.
  // Full-screen: 354 px wide (ends ~20 px inside the edge dots) and taller.
  const bool full = useFullScreenLayout();
  const int segmentCount = 10;
  const int segmentW = full ? 30 : 28;
  const int segmentH = full ? 16 : 14;
  const int gap = full ? 6 : 7;
  const int totalW = segmentCount * segmentW + (segmentCount - 1) * gap;

  // Center the full bar group underneath the speed number.
  const int startX = -(totalW / 2) + (segmentW / 2);

  // Between the speed number (baseline -35) and the divider (y = 10).
  const int barY = -12;

  int filledSegments = 0;

  if (hasData)
  {
    filledSegments = (percent + 9) / 10;

    if (percent > 0 && filledSegments < 1)
    {
      filledSegments = 1;
    }

    if (filledSegments > segmentCount)
    {
      filledSegments = segmentCount;
    }
  }

  for (int i = 0; i < segmentCount; i++)
  {
    uint32_t color = 0x252525;

    if (hasData && i < filledSegments)
    {
      color = activeColor;
    }

    createSolidRect(
      contentLayer,
      segmentW,
      segmentH,
      startX + i * (segmentW + gap),
      barY,
      color,
      LV_OPA_COVER,
      5
    );
  }
}

void showAllInOneGauge()
{
  clearLayer(contentLayer);

  int mode = getCurrentRingColor();
  uint32_t highlight = getRingHighlightColor(mode);
  uint32_t main = getRingMainColor(mode);

  // Same 32-dot, 270-degree shift-light arc as the RPM screen.
  drawShiftLights(liveRpm, hasLiveRpm, SHIFT_ARC_WIDE);

  // No "BlueLine One" text here; keep the screen cleaner.

  // RPM number removed from All-In-One.
  // Shift lights remain active and still use saved shift-step preferences.

  int shownSpeed = 0;

  if (hasLiveSpeed)
  {
    if (speedUnitMode == SPEED_UNIT_KPH)
    {
      shownSpeed = liveSpeedKph;
    }
    else
    {
      shownSpeed = (int)(liveSpeedKph * 0.621371 + 0.5);
    }
  }

  char speedText[16];
  const char *speedUnit = speedUnitMode == SPEED_UNIT_KPH ? "KPH" : "MPH";

  if (hasLiveSpeed)
  {
    if (demoMode) shownSpeed = DEMO_SPEED;
    snprintf(speedText, sizeof(speedText), "%d", shownSpeed);
  }
  else
  {
    snprintf(speedText, sizeof(speedText), "---");
  }

  // Big speed number (RPM-screen digits, 74 px tall) with a 32pt MPH/KPH
  // right after it, sharing its baseline. The number is right-aligned to a
  // fixed edge so it grows to the left and the unit never moves. A leading
  // "1" (100-199) still clears the upper-left shift dots.
  const int speedBaselineY = -35;   // 16 px above the throttle bars (top -19)
  const int speedRightX = 90;       // right edge of the number
  const int speedUnitGap = 3;

  lv_obj_t *speedLabel = createLabel(contentLayer, speedText, &Xolonium_digits124,
                                     hasLiveSpeed ? 0xFFFFFF : 0x666666,
                                     0, speedBaselineY - 37);
  // 32pt box is 28 px with the baseline 7 px above its bottom:
  // center = baseline + 7 - 14.
  lv_obj_t *unitLabel = createLabel(contentLayer, speedUnit, &Xolonium_pn4D32pt7b,
                                    highlight, 0, speedBaselineY - 7);

  lv_obj_update_layout(speedLabel);
  lv_obj_update_layout(unitLabel);
  int speedW = lv_obj_get_width(speedLabel);
  int unitW = lv_obj_get_width(unitLabel);

  lv_obj_align(speedLabel, LV_ALIGN_CENTER, speedRightX - speedW / 2, speedBaselineY - 37);
  lv_obj_align(unitLabel, LV_ALIGN_CENTER, speedRightX + speedUnitGap + unitW / 2,
               speedBaselineY - 7);

  drawAllInOneDivider();

  // Bottom row positions. Full-screen (ring off): the shift dots moved out to
  // the edge, so the values grow 48pt -> 60pt (digits 34 -> 43 px wide) and
  // move outward/down. "188" at 60pt is 128 px wide; at x = +-85, y = 95 its
  // outer bottom corner stays ~12 px clear of the lower edge dots.
  const bool full = useFullScreenLayout();
  const int bottomX = full ? 85 : 80;
  const int bottomLabelY = full ? 38 : 32;
  const int bottomValueY = full ? 95 : 78;
  const lv_font_t *bottomValueFont = full ? &Xolonium_pn4D60pt7b : &Xolonium_pn4D48pt7b;

  // Bottom left: throttle with % and horizontal bars.
  uint32_t throttleColor = getThrottleColor(liveThrottlePercent, hasLiveThrottle);

  // Units live in the small labels so the big values (max 3 digits) stay
  // narrow enough to clear the lower shift-light dots.
  createLabel(contentLayer, "TPS %", &Xolonium_pn4D24pt7b, main, -bottomX, bottomLabelY);

  char throttleText[18];

  if (hasLiveThrottle)
  {
    snprintf(throttleText, sizeof(throttleText), "%d", liveThrottlePercent);
  }
  else
  {
    snprintf(throttleText, sizeof(throttleText), "---");
  }

  // With the ring the value is centered under its label (label x = -bottomX);
  // full-screen it sits 6 px left of the label center. A 3-digit "100"
  // still clears the lower-left shift dots.
  // "100" ink spans about -128..-32 (48pt) / -152..-31 (60pt), still clear of
  // the 3 px divider at 0 (only "100" gets that close; 0-99 is narrower).
  const int throttleValueX = full ? -91 : -80;
  createLabel(contentLayer, throttleText, bottomValueFont, throttleColor, throttleValueX, bottomValueY);
  // Filled bar segments and the throttle number are both white (grey number
  // with no data).
  drawAllInOneThrottleBars(liveThrottlePercent, hasLiveThrottle, 0xFFFFFF);

  // Bottom right: intake air, no symbol.
  int intakeAirF = 0;
  int shownTemp = 0;
  const char *degreeSymbol = "\xC2\xB0";
  const char *unitText = intakeAirUnitMode == TEMP_UNIT_C ? "C" : "F";

  if (hasLiveIntakeAirTemp)
  {
    intakeAirF = (int)((liveIntakeAirTempC * 9.0 / 5.0) + 32.0 + 0.5);

    if (intakeAirUnitMode == TEMP_UNIT_C)
    {
      shownTemp = liveIntakeAirTempC;
    }
    else
    {
      shownTemp = intakeAirF;
    }

    // Demo: show the widest value, and color it by that value (in F).
    if (demoMode)
    {
      shownTemp = demoTempValue(intakeAirUnitMode);
      intakeAirF = intakeAirUnitMode == TEMP_UNIT_C ? shownTemp * 9 / 5 + 32 : shownTemp;
    }
  }

  uint32_t intakeColor = getIntakeAirColor(intakeAirF, hasLiveIntakeAirTemp);

  char intakeLabel[20];
  snprintf(intakeLabel, sizeof(intakeLabel), "INTAKE %s%s", degreeSymbol, unitText);
  createLabel(contentLayer, intakeLabel, &Xolonium_pn4D24pt7b, main, bottomX, bottomLabelY);

  char intakeText[20];

  if (hasLiveIntakeAirTemp)
  {
    snprintf(intakeText, sizeof(intakeText), "%d", shownTemp);
  }
  else
  {
    snprintf(intakeText, sizeof(intakeText), "---");
  }

  createLabel(contentLayer, intakeText, bottomValueFont, intakeColor, bottomX, bottomValueY);
}

int validBatteryType()
{
  return (batteryType >= 0 && batteryType < BATTERY_TYPE_COUNT) ? batteryType : BATTERY_TYPE_LEAD_ACID;
}

// 0..4 bars for a voltage, using the selected battery type.
int getBatteryBars(float volts)
{
  const int type = validBatteryType();
  int bars = 0;

  for (int i = 0; i < 4; i++)
  {
    if (volts >= BATTERY_BAR_VOLTS[type][i])
    {
      bars = i + 1;
    }
  }

  return bars;
}

// Blue = charging, otherwise by bars: 0 red, 1-2 yellow, 3-4 green.
uint32_t getBatteryVoltageColor(float volts, bool hasData)
{
  if (!hasData)
  {
    return 0x666666;
  }

  if (volts >= BATTERY_CHARGING_VOLTS[validBatteryType()])
  {
    return 0x0095FF;     // alternator charging
  }

  int bars = getBatteryBars(volts);

  if (bars == 0) return 0xFF0000;   // discharged
  if (bars <= 2) return 0xFFFF00;   // low / fair
  return 0x00FF00;                  // good / high
}

void showBatteryGauge()
{
  clearLayer(contentLayer);

  int mode = getCurrentRingColor();
  uint32_t highlight = getRingHighlightColor(mode);

  createLabel(contentLayer, "BATTERY", &Xolonium_pn4D60pt7b, highlight, 0, -120);

  char voltageText[16];

  if (hasLiveVoltage)
  {
    snprintf(voltageText, sizeof(voltageText), "%.1fV", liveBatteryVoltage);
  }
  else
  {
    snprintf(voltageText, sizeof(voltageText), "--.-V");
  }

  // Color and bars follow the battery type (Settings -> BATTERY).
  uint32_t voltageColor = getBatteryVoltageColor(liveBatteryVoltage, hasLiveVoltage);

  createLabel(contentLayer, voltageText, &Xolonium_digits112, voltageColor, 0, -10);

  // =====================================================
  // White dashboard battery icon with 1/4 segmented fill
  // =====================================================

  const uint32_t iconWhite = 0xFFFFFF;
  const uint32_t fillColor = voltageColor;

  const int batteryY = 120;

  const int bodyW = 180;
  const int bodyH = 90;

  const int postW = 34;
  const int postH = 18;

  const int leftPostX = -52;
  const int rightPostX = 52;
  const int postY = batteryY - (bodyH / 2) - (postH / 2) + 3;

  const int innerPad = 11;
  const int innerW = bodyW - innerPad * 2;
  const int innerH = bodyH - innerPad * 2;

  // Interior fill in 1/4 segments, by the battery type's resting voltages.
  if (hasLiveVoltage)
  {
    int filledSegments = getBatteryBars(liveBatteryVoltage);

    const int segmentGap = 5;
    const int segmentW = (innerW - segmentGap * 3) / 4;

    for (int i = 0; i < filledSegments; i++)
    {
      int segmentX = -innerW / 2 + segmentW / 2 + i * (segmentW + segmentGap);

      lv_obj_t *segment = lv_obj_create(contentLayer);
      lv_obj_set_size(segment, segmentW, innerH);
      lv_obj_align(segment, LV_ALIGN_CENTER, segmentX, batteryY);
      lv_obj_set_style_bg_color(segment, lv_color_hex(fillColor), LV_PART_MAIN);
      lv_obj_set_style_bg_opa(segment, LV_OPA_80, LV_PART_MAIN);
      lv_obj_set_style_border_width(segment, 0, LV_PART_MAIN);
      lv_obj_set_style_radius(segment, 3, LV_PART_MAIN);
      lv_obj_set_style_pad_all(segment, 0, LV_PART_MAIN);
      lv_obj_clear_flag(segment, LV_OBJ_FLAG_SCROLLABLE);
    }
  }

  // Main white battery outline
  lv_obj_t *body = lv_obj_create(contentLayer);
  lv_obj_set_size(body, bodyW, bodyH);
  lv_obj_align(body, LV_ALIGN_CENTER, 0, batteryY);
  lv_obj_set_style_bg_opa(body, LV_OPA_TRANSP, LV_PART_MAIN);
  lv_obj_set_style_border_color(body, lv_color_hex(iconWhite), LV_PART_MAIN);
  lv_obj_set_style_border_width(body, 5, LV_PART_MAIN);
  lv_obj_set_style_radius(body, 8, LV_PART_MAIN);
  lv_obj_set_style_pad_all(body, 0, LV_PART_MAIN);
  lv_obj_clear_flag(body, LV_OBJ_FLAG_SCROLLABLE);

  // Left top post
  createSolidRect(contentLayer, postW, postH, leftPostX, postY, iconWhite, LV_OPA_COVER, 2);

  // Right top post
  createSolidRect(contentLayer, postW, postH, rightPostX, postY, iconWhite, LV_OPA_COVER, 2);

  // Minus sign, left
  createSolidRect(contentLayer, 38, 10, -48, batteryY, iconWhite, LV_OPA_COVER, 2);

  // Plus sign, right
  createSolidRect(contentLayer, 38, 10, 48, batteryY, iconWhite, LV_OPA_COVER, 2);
  createSolidRect(contentLayer, 10, 38, 48, batteryY, iconWhite, LV_OPA_COVER, 2);

}

void showRpmGauge()
{
  clearLayer(contentLayer);

  drawShiftLights(liveRpm, hasLiveRpm, SHIFT_ARC_WIDE);

  // Title uses the ring highlight color, like the other gauge screens.
  // Full-screen (ring off): the shift dots sit at the edge, so the title moves
  // up into the freed space, away from the number.
  uint32_t highlight = getRingHighlightColor(getCurrentRingColor());
  createLabel(contentLayer, "RPM", &Xolonium_pn4D60pt7b, highlight, 0,
              useFullScreenLayout() ? -120 : -120);

  char rpmText[16];

  if (hasLiveRpm)
  {
    snprintf(rpmText, sizeof(rpmText), "%d", liveRpm);
  }
  else
  {
    snprintf(rpmText, sizeof(rpmText), "----");
  }

  uint32_t rpmColor = hasLiveRpm ? 0xFFFFFF : 0x666666;

  // Digits-only font, as big as fits inside the shift dots. "8888" ink reaches
  // its farthest corner (with the label 10 px above center) at:
  //   ring on:  124 px font -> 176.5 px from center; dot glows start at 181
  //   ring off: 134 px font -> 189.8 px from center; edge dot glows at 196.5
  // Raised 10 px from the exact center so it looks centered between the
  // title and the open bottom of the dot arc.
  const lv_font_t *rpmFont = useFullScreenLayout() ? &Xolonium_digits134 : &Xolonium_digits124;
  createLabel(contentLayer, rpmText, rpmFont, rpmColor, 0, -10);
}

void showSpeedGauge()
{
  clearLayer(contentLayer);

  int mode = getCurrentRingColor();
  uint32_t main = getRingMainColor(mode);
  uint32_t highlight = getRingHighlightColor(mode);

  // Same 60pt title size as the RPM screen.
  createLabel(contentLayer, "SPEED", &Xolonium_pn4D60pt7b, highlight, 0, -120);

  int shownSpeed = 0;

  if (hasLiveSpeed)
  {
    if (speedUnitMode == SPEED_UNIT_KPH)
    {
      shownSpeed = liveSpeedKph;
    }
    else
    {
      shownSpeed = (int)(liveSpeedKph * 0.621371 + 0.5);
    }
  }

  char speedText[16];

  if (hasLiveSpeed)
  {
    if (demoMode) shownSpeed = DEMO_SPEED;
    snprintf(speedText, sizeof(speedText), "%d", shownSpeed);
  }
  else
  {
    snprintf(speedText, sizeof(speedText), "---");
  }

  // Digits-only 140 px font (digits and '-' only): digits 99 px wide, 92 px
  // tall, so "188" is ~297 px wide. Ink spans about y -76..16, clear of the
  // title above and MPH/KPH below; same layout with and without the ring.
  createLabel(contentLayer, speedText, &Xolonium_digits140, hasLiveSpeed ? main : 0x555555, 0, -10);

  const char *unit = speedUnitMode == SPEED_UNIT_MPH ? "MPH" : "KPH";

  // 72pt like the title; 120 px below the number.
  createLabel(contentLayer, unit, &Xolonium_pn4D72pt7b, 0x00FF80, 0, 110);
}

void showCoolantGauge()
{
  clearLayer(contentLayer);

  int mode = getCurrentRingColor();
  uint32_t highlight = getRingHighlightColor(mode);

  createLabel(contentLayer, "COOLANT", &Xolonium_pn4D60pt7b, highlight, 0, -120);

  int coolantF = 0;
  int shownTemp = 0;
  uint32_t tempColor = 0x666666;
  const char *degreeSymbol = "\xC2\xB0";
  const char *unitText = coolantUnitMode == TEMP_UNIT_C ? "C" : "F";

  if (hasLiveCoolantTemp)
  {
    coolantF = (int)((liveCoolantTempC * 9.0 / 5.0) + 32.0 + 0.5);

    if (coolantUnitMode == TEMP_UNIT_C)
    {
      shownTemp = liveCoolantTempC;
    }
    else
    {
      shownTemp = coolantF;
    }

    // Demo: show the widest value, and color it by that value (in F).
    if (demoMode)
    {
      shownTemp = DEMO_COOLANT;
      coolantF = coolantUnitMode == TEMP_UNIT_C ? shownTemp * 9 / 5 + 32 : shownTemp;
    }

    // Color thresholds are based on Fahrenheit engine temp ranges.
    if (coolantF < 140)
    {
      tempColor = 0x0095FF;
    }
    else if (coolantF < 220)
    {
      tempColor = 0x00FF00;
    }
    else if (coolantF < 235)
    {
      tempColor = 0xFFFF00;
    }
    else
    {
      tempColor = 0xFF0000;
    }
  }

  char tempText[20];

  if (hasLiveCoolantTemp)
  {
    snprintf(tempText, sizeof(tempText), "%d%s%s", shownTemp, degreeSymbol, unitText);
  }
  else
  {
    snprintf(tempText, sizeof(tempText), "---%s%s", degreeSymbol, unitText);
  }

  createLabel(contentLayer, tempText, &Xolonium_digits112, tempColor, 0, -10);

  drawCoolantIcon(tempColor);
}

// Throttle position is not a warning value, so it has one fixed color
// (white); the bar length shows how far the pedal is pressed. Grey = no data.
// Used by the Throttle and All-In-One screens.
uint32_t getThrottleColor(int percent, bool hasData)
{
  (void)percent;
  return hasData ? 0xFFFFFF : 0x666666;
}

void drawThrottleSegments(int percent, bool hasData, uint32_t activeColor)
{
  const int segmentCount = 10;
  const int segmentW = 28;
  const int segmentH = 14;
  const int gap = 7;
  const int totalW = segmentCount * segmentW + (segmentCount - 1) * gap;
  const int startX = -(totalW / 2) + (segmentW / 2);
  const int barY = 75;

  int filledSegments = 0;

  if (hasData)
  {
    filledSegments = (percent + 9) / 10;

    if (percent > 0 && filledSegments < 1)
    {
      filledSegments = 1;
    }

    if (filledSegments > segmentCount)
    {
      filledSegments = segmentCount;
    }
  }

  for (int i = 0; i < segmentCount; i++)
  {
    uint32_t color = 0x252525;
    lv_opa_t opacity = LV_OPA_COVER;

    if (hasData && i < filledSegments)
    {
      color = activeColor;
      opacity = LV_OPA_COVER;
    }

    int x = startX + i * (segmentW + gap);
    createSolidRect(contentLayer, segmentW, segmentH, x, barY, color, opacity, 5);
  }
}

void showThrottleGauge()
{
  clearLayer(contentLayer);

  int mode = getCurrentRingColor();
  uint32_t highlight = getRingHighlightColor(mode);

  createLabel(contentLayer, "TPS", &Xolonium_pn4D60pt7b, highlight, 0, -120);

  char throttleText[16];

  if (hasLiveThrottle)
  {
    snprintf(throttleText, sizeof(throttleText), "%d%%", liveThrottlePercent);
  }
  else
  {
    snprintf(throttleText, sizeof(throttleText), "---%%");
  }

  uint32_t throttleColor = getThrottleColor(liveThrottlePercent, hasLiveThrottle);

  createLabel(contentLayer, throttleText, &Xolonium_digits112, throttleColor, 0, -10);
  drawThrottleSegments(liveThrottlePercent, hasLiveThrottle, throttleColor);
}

uint32_t getIntakeAirColor(int intakeAirF, bool hasData)
{
  if (!hasData)
  {
    return 0x666666;
  }

  if (intakeAirF < 50)
  {
    return 0x0095FF;
  }

  if (intakeAirF <= 100)
  {
    return 0x00FF80;
  }

  if (intakeAirF <= 130)
  {
    return 0xFFFF00;
  }

  return 0xFF0000;
}

void showIntakeAirGauge()
{
  clearLayer(contentLayer);

  int mode = getCurrentRingColor();
  uint32_t highlight = getRingHighlightColor(mode);

  createLabel(contentLayer, "INTAKE AIR", &Xolonium_pn4D48pt7b, highlight, 0, -120);

  int intakeAirF = 0;
  int shownTemp = 0;
  const char *degreeSymbol = "\xC2\xB0";
  const char *unitText = intakeAirUnitMode == TEMP_UNIT_C ? "C" : "F";

  if (hasLiveIntakeAirTemp)
  {
    intakeAirF = (int)((liveIntakeAirTempC * 9.0 / 5.0) + 32.0 + 0.5);

    if (intakeAirUnitMode == TEMP_UNIT_C)
    {
      shownTemp = liveIntakeAirTempC;
    }
    else
    {
      shownTemp = intakeAirF;
    }

    // Demo: show the widest value, and color it by that value (in F).
    if (demoMode)
    {
      shownTemp = demoTempValue(intakeAirUnitMode);
      intakeAirF = intakeAirUnitMode == TEMP_UNIT_C ? shownTemp * 9 / 5 + 32 : shownTemp;
    }
  }

  uint32_t tempColor = getIntakeAirColor(intakeAirF, hasLiveIntakeAirTemp);

  char tempText[20];

  if (hasLiveIntakeAirTemp)
  {
    snprintf(tempText, sizeof(tempText), "%d%s%s", shownTemp, degreeSymbol, unitText);
  }
  else
  {
    snprintf(tempText, sizeof(tempText), "---%s%s", degreeSymbol, unitText);
  }

  createLabel(contentLayer, tempText, &Xolonium_digits112, tempColor, 0, -10);

  drawIntakeAirIcon(tempColor);
}

uint32_t getAirflowColor(float mafGps, bool hasData)
{
  if (!hasData)
  {
    return 0x666666;
  }

  if (mafGps < 5.0)
  {
    return 0x00FFFF;
  }

  if (mafGps < 40.0)
  {
    return 0x00FF80;
  }

  if (mafGps < 100.0)
  {
    return 0xFFFF00;
  }

  return 0xFF0000;
}

void showAirflowGauge()
{
  clearLayer(contentLayer);

  int mode = getCurrentRingColor();
  uint32_t highlight = getRingHighlightColor(mode);

  createLabel(contentLayer, "AIRFLOW", &Xolonium_pn4D60pt7b, highlight, 0, -120);

  // Keep the OBD-II MAF value internally in grams per second.
  // L/s is an estimated display conversion using standard air density.
  uint32_t airflowColor = getAirflowColor(liveMafGps, hasLiveMaf);

  float airflowDisplay = liveMafGps;
  const char *airflowUnitText = "g/s";

  if (airflowUnitMode == AIRFLOW_UNIT_LPS)
  {
    airflowDisplay = liveMafGps / STANDARD_AIR_DENSITY_G_PER_L;
    airflowUnitText = "L/s";
  }

  char mafValue[24];

  if (hasLiveMaf)
  {
    if (demoMode) airflowDisplay = 88.8;
    snprintf(mafValue, sizeof(mafValue), "%.1f", airflowDisplay);
  }
  else
  {
    snprintf(mafValue, sizeof(mafValue), "--.-");
  }

  createLabel(contentLayer, mafValue, &Xolonium_digits112, airflowColor, 0, -10);
  createLabel(contentLayer, airflowUnitText, &Xolonium_pn4D60pt7b, airflowColor, 0, 110);
}

const float INSTANT_MPG_SMOOTH_MS = 1000.0f;   // instant MPG smoothing time constant

uint32_t getMpgColor(float mpg, bool hasData)
{
  if (!hasData)
  {
    return 0x666666;
  }

  if (mpg < 15.0)
  {
    return 0xFF0000;
  }

  if (mpg < 25.0)
  {
    return 0xFFFF00;
  }

  if (mpg < 35.0)
  {
    return 0x00FF00;
  }

  return 0x0095FF;
}

bool calculateInstantMpg(float &mpgOut)
{
  if (demoMode)
  {
    // Displays as 35.0 in MPG and in L/100km.
    mpgOut = mpgUnitMode == MPG_UNIT_L_PER_100KM ? 235.214583f / 35.0f : 35.0f;
    return true;
  }

  if (!hasLiveSpeed || !hasLiveMaf)
  {
    return false;
  }

  float mph = liveSpeedKph * 0.621371;

  if (mph < 3.0 || liveMafGps <= 0.05)
  {
    return false;
  }

  float mpg = (mph * 11.43) / liveMafGps;

  if (mpg < 0.0 || mpg > 250.0)
  {
    return false;
  }

  if (mpg > 99.9)
  {
    mpg = 99.9;
  }

  mpgOut = mpg;
  return true;
}

void showMpgGauge()
{
  clearLayer(contentLayer);

  int mode = getCurrentRingColor();
  uint32_t highlight = getRingHighlightColor(mode);

  const char *unitTitle = mpgUnitMode == MPG_UNIT_L_PER_100KM ? "L/100km" : "MPG";
  createLabel(contentLayer, unitTitle, &Xolonium_pn4D60pt7b, highlight, 0, -120);

  // Keep all fuel-economy calculations internally in MPG.
  // L/100 km is display-only: L/100 km = 235.214583 / MPG.
  float instantMpg = 0.0;
  bool hasInstantMpg = calculateInstantMpg(instantMpg);

  // Light smoothing (~1 s time constant) so the instant number is readable
  // instead of jumping on every reading. Restarts when the reading drops out.
  static float smoothedInstantMpg = 0.0f;
  static bool hasSmoothedInstant = false;
  static unsigned long lastInstantSmoothMs = 0;
  unsigned long nowMs = millis();

  if (!hasInstantMpg)
  {
    hasSmoothedInstant = false;
  }
  else if (!hasSmoothedInstant)
  {
    smoothedInstantMpg = instantMpg;
    hasSmoothedInstant = true;
  }
  else
  {
    float dt = (float)(nowMs - lastInstantSmoothMs);
    float alpha = dt / (INSTANT_MPG_SMOOTH_MS + dt);
    smoothedInstantMpg += alpha * (instantMpg - smoothedInstantMpg);
    instantMpg = smoothedInstantMpg;
  }
  lastInstantSmoothMs = nowMs;

  // Instant value stays white (grey with no data); only the average is colored.
  uint32_t instantColor = hasInstantMpg ? 0xFFFFFF : 0x666666;

  float instantDisplay = instantMpg;
  if (mpgUnitMode == MPG_UNIT_L_PER_100KM && hasInstantMpg && instantMpg > 0.01f)
  {
    instantDisplay = 235.214583f / instantMpg;
  }

  char instantText[16];

  if (hasInstantMpg)
  {
    snprintf(instantText, sizeof(instantText), "%.1f", instantDisplay);
  }
  else
  {
    snprintf(instantText, sizeof(instantText), "--.-");
  }

  createLabel(contentLayer, instantText, &Xolonium_digits112, instantColor, 0, -10);

  // Lower value: trip average. Internally remains MPG and converts only for display.
  float averageMpg = 0.0;
  bool hasAverageMpg = calculateAverageMpg(averageMpg);
  uint32_t averageColor = getMpgColor(averageMpg, hasAverageMpg);

  float averageDisplay = averageMpg;
  if (mpgUnitMode == MPG_UNIT_L_PER_100KM && hasAverageMpg && averageMpg > 0.01f)
  {
    averageDisplay = 235.214583f / averageMpg;
  }

  char averageText[24];

  if (hasAverageMpg)
  {
    snprintf(averageText, sizeof(averageText), "%.1f avg", averageDisplay);
  }
  else
  {
    snprintf(averageText, sizeof(averageText), "--.- avg");
  }

  createLabel(contentLayer, averageText, &Xolonium_pn4D60pt7b, averageColor, 0, 110);
}


float getLiveSpeedMph()
{
  if (!hasLiveSpeed)
  {
    return 0.0;
  }

  return liveSpeedKph * 0.621371;
}

float getCurrentMpgEstimate(bool &hasMpg)
{
  float mpg = 0.0;
  hasMpg = calculateAverageMpg(mpg);
  return mpg;
}

bool calculateAverageMpg(float &mpgOut)
{
  if (demoMode)
  {
    // Displays as 35.0 in MPG and in L/100km.
    mpgOut = mpgUnitMode == MPG_UNIT_L_PER_100KM ? 235.214583f / 35.0f : 35.0f;
    return true;
  }

  if (mpgTripGallons <= 0.0001)
  {
    return false;
  }

  float mpg = mpgTripMiles / mpgTripGallons;

  if (mpg < 0.0 || mpg > 250.0)
  {
    return false;
  }

  if (mpg > 99.9)
  {
    mpg = 99.9;
  }

  mpgOut = mpg;
  return true;
}

void updateAverageMpg()
{
  if (demoMode)
  {
    return;
  }

  unsigned long now = millis();

  if (lastMpgAverageUpdateTime == 0)
  {
    lastMpgAverageUpdateTime = now;
    return;
  }

  if (now - lastMpgAverageUpdateTime < MPG_AVERAGE_UPDATE_INTERVAL)
  {
    return;
  }

  unsigned long deltaMs = now - lastMpgAverageUpdateTime;
  lastMpgAverageUpdateTime = now;

  // Ignore huge gaps from screen changes, BLE reconnects, or pauses.
  if (deltaMs > 5000)
  {
    return;
  }

  if (!hasLiveSpeed || !hasLiveMaf)
  {
    return;
  }

  float mph = liveSpeedKph * 0.621371;

  // Do not count idle or very low speed against the trip MPG.
  // At idle, the screen keeps showing the last saved/running average.
  if (mph < 3.0 || liveMafGps <= 0.05)
  {
    return;
  }

  float deltaHours = (float)deltaMs / 3600000.0;
  float gallonsPerHour = liveMafGps / 11.43;

  if (gallonsPerHour <= 0.0 || gallonsPerHour > 50.0)
  {
    return;
  }

  mpgTripMiles += mph * deltaHours;
  mpgTripGallons += gallonsPerHour * deltaHours;

  if (now - lastMpgAverageSaveTime >= MPG_AVERAGE_SAVE_INTERVAL)
  {
    lastMpgAverageSaveTime = now;
    saveMpgAverageSettings();
  }
}

void resetAverageMpg()
{
  mpgTripMiles = 0.0;
  mpgTripGallons = 0.0;
  lastMpgAverageUpdateTime = millis();
  lastMpgAverageSaveTime = millis();
  saveMpgAverageSettings();
  redrawUI();
}

void setupHardwareButtons()
{
  pinMode(BOOT_BUTTON_PIN, INPUT_PULLUP);

#if BLUELINE_HAS_XPOWERS
  // PWR button is exposed through the AXP2101 PMU as a long-press interrupt.
  pmuReady = pmu.begin(Wire, AXP2101_SLAVE_ADDRESS, IIC_SDA, IIC_SCL);

  if (pmuReady)
  {
    pmu.disableIRQ(XPOWERS_AXP2101_ALL_IRQ);
    pmu.clearIrqStatus();
    pmu.enableIRQ(XPOWERS_AXP2101_PKEY_LONG_IRQ);
    Serial.println("PWR button enabled through AXP2101 PMU (long press)");
  }
  else
  {
    Serial.println("AXP2101 PMU init failed; PWR + BOOT rotation unavailable");
  }
#else
  Serial.println("XPowersLib not found; PWR + BOOT rotation unavailable");
#endif
}

void handleHardwareButtons()
{
  bool bootPressed = digitalRead(BOOT_BUTTON_PIN) == LOW;

#if BLUELINE_HAS_XPOWERS
  if (pmuReady)
  {
    pmu.getIrqStatus();

    // Global display rotation shortcut:
    // Hold BOOT, then continue holding PWR until the AXP2101 reports
    // a long PWR press. This works from any BlueLine One screen.
    if (pmu.isPekeyLongPressIrq() && bootPressed && !rotationComboLatched)
    {
      rotationComboLatched = true;
      Serial.println("PWR + BOOT long-hold detected: toggling display rotation");
      toggleDisplayRotation();
    }

    pmu.clearIrqStatus();
  }
#endif

  // Re-arm the combo only after BOOT has been released.
  if (!bootPressed)
  {
    rotationComboLatched = false;
  }
}


uint32_t getTpmsColor(float psi, bool hasData)
{
  if (!hasData)
  {
    return 0x666666;
  }

  if (psi < 26.0)
  {
    return 0xFF0000;
  }

  if (psi < 29.0)
  {
    return 0x0095FF;
  }

  if (psi <= 36.0)
  {
    return 0xFFFFFF;
  }

  if (psi <= 40.0)
  {
    return 0xFFFF00;
  }

  return 0xFF0000;
}

uint32_t getTpmsStatusLineColor(float psi, bool hasData)
{
  if (!hasData)
  {
    return 0x666666;
  }

  // Status line colors:
  // Red = unsafe low/high
  // Yellow = caution
  // Green = normal
  if (psi < 26.0)
  {
    return 0xFF0000;
  }

  if (psi < 29.0)
  {
    return 0xFFFF00;
  }

  if (psi <= 36.0)
  {
    return 0x00FF00;
  }

  if (psi <= 40.0)
  {
    return 0xFFFF00;
  }

  return 0xFF0000;
}

void drawTpmsTire(int x, int y, const char *cornerLabel, float psi, bool hasData, uint32_t color)
{
  char valueText[16];

  if (hasData)
  {
    if (tpmsUnitMode == TPMS_UNIT_KPA)
    {
      int kpa = (int)(psi * 6.89476 + 0.5);
      snprintf(valueText, sizeof(valueText), "%d", kpa);
    }
    else if (tpmsUnitMode == TPMS_UNIT_BAR)
    {
      float bar = psi * 0.0689476f;
      snprintf(valueText, sizeof(valueText), "%.2f", bar);
    }
    else
    {
      snprintf(valueText, sizeof(valueText), "%.1f", psi);
    }
  }
  else
  {
    if (tpmsUnitMode == TPMS_UNIT_KPA)
    {
      snprintf(valueText, sizeof(valueText), "---");
    }
    else if (tpmsUnitMode == TPMS_UNIT_BAR)
    {
      snprintf(valueText, sizeof(valueText), "-.--");
    }
    else
    {
      snprintf(valueText, sizeof(valueText), "--.-");
    }
  }

  if (demoMode)
  {
    snprintf(valueText, sizeof(valueText), "%s",
             tpmsUnitMode == TPMS_UNIT_KPA ? "888" :
             tpmsUnitMode == TPMS_UNIT_BAR ? "8.88" : "88.8");
  }

  createLabel(contentLayer, valueText, &Xolonium_pn4D48pt7b, color, x, y - 16);

  // Horizontal accent line directly under the pressure number / --.- value.
  createSolidRect(
    contentLayer,
    52,
    4,
    x,
    y + 22,
    getTpmsStatusLineColor(psi, hasData),
    LV_OPA_90,
    2
  );

  // Tire block placement tuned per corner to better match the reference layout.
  // FL moves right.
  // FR moves left.
  // RL moves down and right.
  // RR moves down and left.
  int tireX = x;
  int tireY = y < 0 ? y + 44 : y - 44;

  if (strcmp(cornerLabel, "FL") == 0)
  {
    tireX = x + 34;
  }
  else if (strcmp(cornerLabel, "FR") == 0)
  {
    tireX = x - 34;
  }
  else if (strcmp(cornerLabel, "RL") == 0)
  {
    tireX = x + 34;
    tireY = y + 44;
  }
  else if (strcmp(cornerLabel, "RR") == 0)
  {
    tireX = x - 34;
    tireY = y + 44;
  }

  lv_obj_t *tire = lv_obj_create(contentLayer);
  lv_obj_set_size(tire, 18, 42);
  lv_obj_align(tire, LV_ALIGN_CENTER, tireX, tireY);
  lv_obj_set_style_bg_color(tire, lv_color_hex(0xFFFFFF), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(tire, hasData ? LV_OPA_COVER : LV_OPA_40, LV_PART_MAIN);
  lv_obj_set_style_border_width(tire, 0, LV_PART_MAIN);
  lv_obj_set_style_radius(tire, 5, LV_PART_MAIN);
  lv_obj_set_style_pad_all(tire, 0, LV_PART_MAIN);
  lv_obj_clear_flag(tire, LV_OBJ_FLAG_SCROLLABLE);
}

void showTpmsGauge()
{
  clearLayer(contentLayer);

  int mode = getCurrentRingColor();
  uint32_t highlight = getRingHighlightColor(mode);

  createLabel(contentLayer, "TPMS", &Xolonium_pn4D32pt7b, highlight, 0, -136);

  const char *unitText =
    tpmsUnitMode == TPMS_UNIT_KPA ? "kPa" :
    tpmsUnitMode == TPMS_UNIT_BAR ? "BAR" :
                                    "PSI";
  createLabel(contentLayer, unitText, &Xolonium_pn4D32pt7b, 0xFFFFFF, 0, 0);

  drawTpmsTire(-105, -80, "FL", liveTpmsPsi[0], hasLiveTpms[0], getTpmsColor(liveTpmsPsi[0], hasLiveTpms[0]));
  drawTpmsTire(105, -80, "FR", liveTpmsPsi[1], hasLiveTpms[1], getTpmsColor(liveTpmsPsi[1], hasLiveTpms[1]));
  drawTpmsTire(-105, 70, "RL", liveTpmsPsi[2], hasLiveTpms[2], getTpmsColor(liveTpmsPsi[2], hasLiveTpms[2]));
  drawTpmsTire(105, 70, "RR", liveTpmsPsi[3], hasLiveTpms[3], getTpmsColor(liveTpmsPsi[3], hasLiveTpms[3]));

}

// Fuel screen: a tall tank-style bar that empties downward. The bar covers
// the fuel above the reserve, so it is empty when the tank reaches
// FUEL_RESERVE_LITERS, like the E mark on a fuel gauge. From then on the
// amount left (liters or gallons, Settings -> UNITS -> FUEL LEVEL) appears
// under the bar in red.
void showFuelGauge()
{
  clearLayer(contentLayer);

  int mode = getCurrentRingColor();
  uint32_t highlight = getRingHighlightColor(mode);

  createLabel(contentLayer, "FUEL", &Xolonium_pn4D48pt7b, highlight, 0, -165);

  const bool hasData = hasLiveFuel;
  const float liters = liveFuelLiters;

  float fraction = 0.0f;
  if (hasData)
  {
    fraction = (liters - FUEL_RESERVE_LITERS) / (FUEL_TANK_LITERS - FUEL_RESERVE_LITERS);
    fraction = constrain(fraction, 0.0f, 1.0f);
  }

  const bool empty = hasData && liters <= FUEL_RESERVE_LITERS;

  uint32_t fillColor = fraction <= 0.25f ? 0xFFAA00 : 0x00FF80;
  uint32_t outlineColor = !hasData ? 0x666666 : (empty ? 0xFF0000 : 0xFFFFFF);

  // Bar: 110 x 220 outline centered at y -25 (spans -135..85).
  const int barW = 110;
  const int barH = 220;
  const int barY = -25;
  const int border = 5;
  const int innerPad = 9;
  const int innerW = barW - innerPad * 2;
  const int innerH = barH - innerPad * 2;
  const int innerBottom = barY + innerH / 2;

  // Fill from the bottom up.
  int fillH = (int)(innerH * fraction + 0.5f);
  if (fillH > 0)
  {
    createSolidRect(contentLayer, innerW, fillH, 0, innerBottom - fillH / 2,
                    fillColor, LV_OPA_COVER, 4);
  }

  // Quarter marks across the bar (drawn over the fill).
  for (int q = 1; q <= 3; q++)
  {
    int markY = innerBottom - innerH * q / 4;
    createSolidRect(contentLayer, innerW, 3, 0, markY, 0x000000, LV_OPA_70, 0);
  }

  lv_obj_t *outline = lv_obj_create(contentLayer);
  lv_obj_set_size(outline, barW, barH);
  lv_obj_align(outline, LV_ALIGN_CENTER, 0, barY);
  lv_obj_set_style_bg_opa(outline, LV_OPA_TRANSP, LV_PART_MAIN);
  lv_obj_set_style_border_color(outline, lv_color_hex(outlineColor), LV_PART_MAIN);
  lv_obj_set_style_border_width(outline, border, LV_PART_MAIN);
  lv_obj_set_style_radius(outline, 10, LV_PART_MAIN);
  lv_obj_set_style_pad_all(outline, 0, LV_PART_MAIN);
  lv_obj_clear_flag(outline, LV_OBJ_FLAG_SCROLLABLE);

  // F / E marks right of the bar.
  createLabel(contentLayer, "F", &Xolonium_pn4D32pt7b, 0xAAAAAA, 80, barY - innerH / 2 + 12);
  createLabel(contentLayer, "E", &Xolonium_pn4D32pt7b, empty ? 0xFF0000 : 0xAAAAAA, 80, innerBottom);

  // Range = all fuel left x the trip average MPG (the same average as the MPG
  // screen; this screen also adds to it). Miles or km follow the speed unit.
  float averageMpg = 0.0f;
  bool hasRange = false;

  if (demoMode)
  {
    averageMpg = 35.0f;
    hasRange = hasData;
  }
  else
  {
    hasRange = hasData && calculateAverageMpg(averageMpg) && averageMpg > 0.1f;
  }

  const bool km = speedUnitMode == SPEED_UNIT_KPH;
  char rangeText[16];

  if (hasRange)
  {
    float miles = (liters / LITERS_PER_US_GALLON) * averageMpg;
    int shownRange = (int)((km ? miles * 1.609344f : miles) + 0.5f);
    snprintf(rangeText, sizeof(rangeText), "%d", shownRange);
  }
  else
  {
    snprintf(rangeText, sizeof(rangeText), "---");
  }

  const uint32_t rangeColor = !hasRange ? 0x666666 : (empty ? 0xFF0000 : 0xFFFFFF);

  // Range: stacked left of the bar (the F / E marks are on the right), the
  // same in every state. About 140 px of room between the bar and the ring:
  // 3 digits at 48pt are ~102 px wide (realistic ranges are 3 digits).
  const int rangeX = -130;
  createLabel(contentLayer, "RANGE", &Xolonium_pn4D32pt7b, 0xAAAAAA, rangeX, barY - 35);
  createLabel(contentLayer, rangeText, &Xolonium_pn4D60pt7b, rangeColor, rangeX, barY + 10);
  createLabel(contentLayer, km ? "KM" : "MI", &Xolonium_pn4D48pt7b, 0xAAAAAA, rangeX, barY + 55);

  // Amount left under the bar: only once the bar is empty (or dashes with
  // no data). 60pt: "4.8 GAL" is ~260 px, inside the ring at this height.
  if (empty || !hasData)
  {
    const bool gallons = fuelLevelUnitMode == FUEL_LEVEL_UNIT_GAL;
    const char *unitText = gallons ? "GAL" : "L";
    char amountText[24];

    if (hasData)
    {
      float shown = gallons ? liters / LITERS_PER_US_GALLON : liters;
      snprintf(amountText, sizeof(amountText), "%.1f %s", shown, unitText);
    }
    else
    {
      snprintf(amountText, sizeof(amountText), "--.- %s", unitText);
    }

    createLabel(contentLayer, amountText, &Xolonium_pn4D60pt7b,
                hasData ? 0xFF0000 : 0x666666, 0, 135);
  }
}

// =====================================================
// Menu Screens
// =====================================================


// Raw values for the demo: drive the colors, bars and shift dots.
// Converted numbers (MPH, temperatures, airflow, MPG, TPMS) are forced to 8s
// where they are formatted.
void applyDemoValues()
{
  liveRpm = 8888;               hasLiveRpm = true;
  liveSpeedKph = 142;           hasLiveSpeed = true;
  liveCoolantTempC = 87;        hasLiveCoolantTemp = true;
  liveIntakeAirTempC = 31;      hasLiveIntakeAirTemp = true;
  liveThrottlePercent = 100;    hasLiveThrottle = true;   // widest throttle value
  liveBatteryVoltage = 13.2;    hasLiveVoltage = true;
  liveMafGps = 88.8;            hasLiveMaf = true;
  lastRpmUpdateMs = millis();

  for (int i = 0; i < 4; i++)
  {
    liveTpmsPsi[i] = 32.0;
    hasLiveTpms[i] = true;
  }

  // Below the reserve, so the fuel screen shows its empty bar and the
  // amount left (the widest layout).
  liveFuelLiters = 45.0;
  hasLiveFuel = true;
}

void setDemoMode(bool on)
{
  if (demoMode == on)
  {
    return;
  }

  demoMode = on;
  resetAutoBrightnessState(brightnessMode == BRIGHTNESS_AUTO && !on);
  clearLiveData();

  if (on)
  {
    applyDemoValues();
  }

  Serial.println(on ? "Demo mode ON" : "Demo mode OFF");
}

int demoTempValue(int unitMode)
{
  (void)unitMode;   // same number in F and C
  return DEMO_INTAKE;
}

void clearLiveData()
{
  liveBatteryVoltage = 0.0;
  hasLiveVoltage = false;

  liveRpm = 0;
  hasLiveRpm = false;

  liveSpeedKph = 0;
  hasLiveSpeed = false;

  liveCoolantTempC = 0;
  hasLiveCoolantTemp = false;

  liveThrottlePercent = 0;
  hasLiveThrottle = false;

  liveIntakeAirTempC = 0;
  hasLiveIntakeAirTemp = false;

  liveMafGps = 0.0;
  hasLiveMaf = false;

  for (int i = 0; i < 4; i++)
  {
    liveTpmsPsi[i] = 0.0;
    hasLiveTpms[i] = false;
    lastTpmsUpdateMs[i] = 0;
  }

  liveFuelLiters = 0.0;
  hasLiveFuel = false;
  lastFuelUpdateMs = 0;

  resetObdValueHold();
}

// =====================================================
// Brightness Helpers
// =====================================================

int getBrightnessValue()
{
  if (brightnessMode == BRIGHTNESS_MEDIUM)
  {
    return BRIGHTNESS_MEDIUM_VALUE;
  }

  if (brightnessMode == BRIGHTNESS_AUTO && !demoMode && bleConnected && obdReady && obdInitDone)
  {
    int state;
    uint32_t sampleMs;
    portENTER_CRITICAL(&autoBrightnessMux);
    state = autoTailState;
    sampleMs = autoTailSampleMs;
    portEXIT_CRITICAL(&autoBrightnessMux);
    if (state == 1 && (uint32_t)(millis() - sampleMs) <= AUTO_TAIL_STALE_MS)
    {
      return BRIGHTNESS_MEDIUM_VALUE;
    }
  }
  return BRIGHTNESS_BRIGHT_VALUE;  // manual BRIGHT or AUTO fail-bright
}

// Only the UI core writes to the display; don't resend an unchanged level.
void applyBrightness()
{
  int value = getBrightnessValue();
  if (value == appliedBrightness) return;
  gfx->setBrightness(value);
  appliedBrightness = value;
  Serial.print("[BRIGHTNESS] applied=");
  Serial.println(value);
}

const char *brightnessModeName()
{
  if (brightnessMode == BRIGHTNESS_MEDIUM) return "MEDIUM";
  if (brightnessMode == BRIGHTNESS_AUTO) return "AUTO";
  return "BRIGHT";
}

// Restore the centered sun motif from the legacy firmware. Use the same
// icon for every mode; only the mode label changes. No Unicode dependency.
void showBrightnessModeLabel()
{
  if (display == nullptr || !isGaugeScreen() || shiftAlertApplies()) return;

  if (brightnessOverlay == nullptr)
  {
    brightnessOverlay = lv_obj_create(lv_layer_top());
    lv_obj_set_size(brightnessOverlay, 230, 178);
    lv_obj_center(brightnessOverlay);
    lv_obj_set_style_bg_color(brightnessOverlay, lv_color_hex(0x080808), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(brightnessOverlay, LV_OPA_90, LV_PART_MAIN);
    lv_obj_set_style_border_width(brightnessOverlay, 2, LV_PART_MAIN);
    lv_obj_set_style_border_color(brightnessOverlay, lv_color_hex(0x00AEEF), LV_PART_MAIN);
    lv_obj_set_style_radius(brightnessOverlay, 24, LV_PART_MAIN);
    lv_obj_set_style_pad_all(brightnessOverlay, 0, LV_PART_MAIN);
    lv_obj_set_style_outline_width(brightnessOverlay, 0, LV_PART_MAIN);
    lv_obj_set_style_shadow_width(brightnessOverlay, 0, LV_PART_MAIN);
    lv_obj_clear_flag(brightnessOverlay, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(brightnessOverlay, LV_OBJ_FLAG_CLICKABLE);

    // Eight rays and a filled sun center, drawn using existing LVGL helpers.
    const uint32_t sunColor = 0x00D8FF;
    const int sunY = -24;
    const int rayX[8] = {42, 30, 0, -30, -42, -30, 0, 30};
    const int rayY[8] = {0, 30, 42, 30, 0, -30, -42, -30};
    lv_obj_t *sun = createDot(brightnessOverlay, 0, sunY, 42, sunColor, LV_OPA_COVER);
    lv_obj_clear_flag(sun, LV_OBJ_FLAG_CLICKABLE);
    for (int i = 0; i < 8; ++i)
    {
      lv_obj_t *ray = createDot(brightnessOverlay, rayX[i], sunY + rayY[i],
                               9, sunColor, LV_OPA_COVER);
      lv_obj_clear_flag(ray, LV_OBJ_FLAG_CLICKABLE);
    }

    brightnessOverlayLabel = createLabel(brightnessOverlay, brightnessModeName(),
        &Xolonium_pn4D24pt7b, 0xFFFFFF, 0, 52);
    lv_obj_clear_flag(brightnessOverlayLabel, LV_OBJ_FLAG_CLICKABLE);
  }

  lv_label_set_text(brightnessOverlayLabel, brightnessModeName());
  lv_obj_align(brightnessOverlayLabel, LV_ALIGN_CENTER, 0, 52);
  lv_obj_move_foreground(brightnessOverlay);
  brightnessOverlayShownMs = millis();
}

void serviceBrightness()
{
  // Even while a monitor read is pending, stale data must fail bright.
  applyBrightness();
  if (brightnessOverlay != nullptr &&
      (!isGaugeScreen() || shiftAlertApplies() ||
       (uint32_t)(millis() - brightnessOverlayShownMs) >= BRIGHTNESS_OVERLAY_MS))
  {
    lv_obj_delete(brightnessOverlay);  // also deletes the icon and label
    brightnessOverlay = nullptr;
    brightnessOverlayLabel = nullptr;
  }
}

void saveBrightnessSettings()
{
  prefs.begin("blueline", false);
  prefs.putInt("brightness", brightnessMode);
  prefs.end();
}

void saveDisplayRotationSettings()
{
  prefs.begin("blueline", false);
  prefs.putInt("displayRot", displayRotationMode);
  prefs.end();
}

void applyDisplayRotation()
{
  // Keep the CO5300 controller in its known-good native orientation.
  // Inverted mode is handled in my_disp_flush() so the image receives a
  // guaranteed true 180-degree rotation rather than a panel-specific mirror.
  gfx->setRotation(0);
}

void toggleDisplayRotation()
{
  displayRotationMode =
    displayRotationMode == DISPLAY_ROTATION_NORMAL
      ? DISPLAY_ROTATION_INVERTED
      : DISPLAY_ROTATION_NORMAL;

  saveDisplayRotationSettings();
  applyDisplayRotation();

  Serial.print("Display rotation changed to ");
  Serial.print(displayRotationMode == DISPLAY_ROTATION_INVERTED ? "180" : "0");
  Serial.println(" degrees");

  gfx->fillScreen(RGB565_BLACK);
  redrawUI();
  forceLvglRefresh();
}

bool isGaugeScreen()
{
  return currentScreen == SCREEN_BATTERY ||
         currentScreen == SCREEN_ALL_IN_ONE ||
         currentScreen == SCREEN_RPM ||
         currentScreen == SCREEN_SPEED ||
         currentScreen == SCREEN_COOLANT ||
         currentScreen == SCREEN_THROTTLE ||
         currentScreen == SCREEN_INTAKE_AIR ||
         currentScreen == SCREEN_AIRFLOW ||
         currentScreen == SCREEN_MPG ||
         currentScreen == SCREEN_TPMS ||
         currentScreen == SCREEN_FUEL;
}

void cycleBrightness()
{
  // MEDIUM -> BRIGHT -> AUTO -> MEDIUM (same double-tap gesture).
  brightnessMode = brightnessMode == BRIGHTNESS_AUTO
      ? BRIGHTNESS_MEDIUM : brightnessMode + 1;
  resetAutoBrightnessState(brightnessMode == BRIGHTNESS_AUTO && !demoMode);
  applyBrightness();
  saveBrightnessSettings();
  showBrightnessModeLabel();

  Serial.print("[BRIGHTNESS] mode=");
  Serial.println(brightnessModeName());
}

bool checkDoubleTap(int x, int y)
{
  unsigned long now = millis();

  int dx = abs(x - lastTapX);
  int dy = abs(y - lastTapY);

  bool isDoubleTap = false;

  if (lastTapTime > 0)
  {
    isDoubleTap = (now - lastTapTime <= DOUBLE_TAP_TIME) &&
                  (dx <= DOUBLE_TAP_DISTANCE) &&
                  (dy <= DOUBLE_TAP_DISTANCE);
  }

  if (isDoubleTap)
  {
    // Reset after successful double tap so the next double tap starts fresh
    lastTapTime = 0;
    lastTapX = 0;
    lastTapY = 0;
    return true;
  }

  lastTapTime = now;
  lastTapX = x;
  lastTapY = y;

  return false;
}

// =====================================================
// BLE Scan / Connect
// =====================================================

void forceLvglRefresh()
{
  for (int i = 0; i < 20; i++)
  {
    lv_tick_inc(5);
    lv_timer_handler();
    delay(5);
  }
}

void initBleIfNeeded()
{
  if (!bleStarted)
  {
    BLEDevice::init("BlueLine One");
    bleStarted = true;
    Serial.println("BLE initialized");
  }
}

String shortenBleName(String name, int maxLen)
{
  if (name.length() == 0)
  {
    return "UNKNOWN";
  }

  if (name.length() <= maxLen)
  {
    return name;
  }

  return name.substring(0, maxLen);
}

int scoreBleDevice(BLEAdvertisedDevice device)
{
  int score = 0;

  String name = "UNKNOWN";

  if (device.haveName())
  {
    name = String(device.getName().c_str());
  }

  String lowerName = name;
  lowerName.toLowerCase();

  int rssi = device.getRSSI();

  // =====================================================
  // Name-based scoring
  // =====================================================

  if (lowerName.indexOf("lelink") >= 0) score += 120;
  if (lowerName.indexOf("veepeak") >= 0) score += 110;
  if (lowerName.indexOf("vlink") >= 0) score += 100;
  if (lowerName.indexOf("obdii") >= 0) score += 100;
  if (lowerName.indexOf("obd") >= 0) score += 90;
  if (lowerName.indexOf("elm") >= 0) score += 70;
  if (lowerName.indexOf("brom") >= 0) score += 70;
  if (lowerName.indexOf("car") >= 0) score += 30;

  // =====================================================
  // Service UUID scoring
  // =====================================================

  if (device.haveServiceUUID())
  {
    if (device.isAdvertisingService(BLE_SERVICE_FFE0) ||
        device.isAdvertisingService(BLE_SERVICE_FFF0) ||
        device.isAdvertisingService(BLE_SERVICE_18F0) ||
        device.isAdvertisingService(BLE_SERVICE_NUS))
    {
      score += 120;
    }
  }

  // =====================================================
  // RSSI signal strength scoring
  // =====================================================

  if (rssi >= -45) score += 50;
  else if (rssi >= -55) score += 40;
  else if (rssi >= -65) score += 30;
  else if (rssi >= -75) score += 20;
  else if (rssi >= -85) score += 10;

  // =====================================================
  // Unknown-name handling
  // =====================================================

  if (!device.haveName())
  {
    // Push random unnamed BLE devices lower
    score -= 25;

    // But if it is very close, keep it competitive
    if (rssi >= -50)
    {
      score += 25;
    }

    // If it advertises one of the supported OBD/UART services, keep it competitive.
    if (device.haveServiceUUID() &&
        (device.isAdvertisingService(BLE_SERVICE_FFE0) ||
         device.isAdvertisingService(BLE_SERVICE_FFF0) ||
         device.isAdvertisingService(BLE_SERVICE_18F0) ||
         device.isAdvertisingService(BLE_SERVICE_NUS)))
    {
      score += 50;
    }
  }
  else
  {
    // Named devices are easier to identify on screen
    score += 10;
  }

  return score;
}

void sortBleResults()
{
  for (int i = 0; i < bleResultCount - 1; i++)
  {
    for (int j = i + 1; j < bleResultCount; j++)
    {
      // Highest score first; on a tie, the stronger signal first.
      if (bleResults[j].score > bleResults[i].score ||
          (bleResults[j].score == bleResults[i].score &&
           bleResults[j].rssi > bleResults[i].rssi))
      {
        BleCandidate temp = bleResults[i];
        bleResults[i] = bleResults[j];
        bleResults[j] = temp;
      }
    }
  }
}

void scanBleDevices()
{
  initBleIfNeeded();

  bleResultCount = 0;
  bleStatusText = "SCANNING...";
  bleMenuState = BLE_MENU_MAIN;
  redrawUI();
  forceLvglRefresh();

  Serial.println("Starting BLE scan...");

  BLEScan *scanner = BLEDevice::getScan();
  scanner->setActiveScan(true);
  scanner->setInterval(100);
  scanner->setWindow(80);

  BLEScanResults *foundDevices = scanner->start(5, false);
  int count = foundDevices->getCount();

  Serial.print("BLE devices found: ");
  Serial.println(count);

  for (int i = 0; i < count; i++)
  {
    BLEAdvertisedDevice device = foundDevices->getDevice(i);
    String name = "UNKNOWN";
    if (device.haveName()) name = String(device.getName().c_str());

    String address = String(device.getAddress().toString().c_str());
    int rssi = device.getRSSI();
    int score = scoreBleDevice(device);

    bool isUnknown = name == "UNKNOWN";

    // Hide weak random unnamed BLE devices from the top device list.
    // Strong unknown devices can still appear, and unknown devices that
    // advertise the OBD service will score high enough to stay visible.
    if (isUnknown && score < 35)
    {
      continue;
    }

    Serial.print("Device: "); Serial.print(name);
    Serial.print(" | "); Serial.print(address);
    Serial.print(" | RSSI "); Serial.print(rssi);
    Serial.print(" | Score "); Serial.println(score);

    if (bleResultCount < BLE_MAX_RESULTS)
    {
      bleResults[bleResultCount].name = name;
      bleResults[bleResultCount].address = address;
      bleResults[bleResultCount].rssi = rssi;
      bleResults[bleResultCount].score = score;
      bleResultCount++;
    }
    else
    {
      int lowestIndex = 0;
      for (int j = 1; j < BLE_MAX_RESULTS; j++)
      {
        if (bleResults[j].score < bleResults[lowestIndex].score) lowestIndex = j;
      }
      if (score > bleResults[lowestIndex].score)
      {
        bleResults[lowestIndex].name = name;
        bleResults[lowestIndex].address = address;
        bleResults[lowestIndex].rssi = rssi;
        bleResults[lowestIndex].score = score;
      }
    }
  }

  sortBleResults();
  scanner->clearResults();

  bleSelectIndex = 0;   // start on the most likely adapter
  bleMenuState = BLE_MENU_SELECT;
  bleStatusText = bleResultCount == 0 ? "NO DEVICES" : "SELECT DEVICE";
  redrawUI();
}


void disconnectBle()
{
  ObdLinkGuard linkGuard;   // wait for any in-flight poll on core 0

  if (bleClient != nullptr)
  {
    if (bleClient->isConnected())
    {
      bleClient->disconnect();
    }
  }

  obdCharacteristic = nullptr;
  obdNotifyReady = false;
  obdInitDone = false;
  bleConnected = false;
  obdReady = false;
  connectedBleName = "";
  connectedBleAddress = "";
  bleStatusText = "DISCONNECTED";
  resetAutoBrightnessState(brightnessMode == BRIGHTNESS_AUTO && !demoMode);

  clearLiveData();
  resetObdLatency();
}

bool waitForObdTestResponse(unsigned long timeoutMs)
{
  unsigned long startTime = millis();

  while (millis() - startTime < timeoutMs)
  {
    lv_tick_inc(5);
    lv_timer_handler();
    delay(5);

    if (obdRxHasPrompt())
    {
      break;
    }
  }

  String response = obdRxSnapshot();
  response.trim();

  if (response.length() == 0)
  {
    return false;
  }

  String upper = response;
  upper.toUpperCase();

  // Accept any meaningful ELM-style response. ATI may return an adapter
  // identity such as ELM327, STN, OBD, BROM, etc.
  if (upper.indexOf("ELM") >= 0 ||
      upper.indexOf("STN") >= 0 ||
      upper.indexOf("OBD") >= 0 ||
      upper.indexOf("BROM") >= 0 ||
      upper.indexOf("OK") >= 0 ||
      upper.indexOf(">") >= 0)
  {
    return true;
  }

  // Some adapters return a plain identity string without those keywords.
  // Anything longer than a simple command echo is useful enough to continue.
  upper.replace("ATI", "");
  upper.replace("\r", "");
  upper.replace("\n", "");
  upper.replace(">", "");
  upper.trim();

  return upper.length() >= 2;
}

bool verifyCurrentObdBleProfile()
{
  if (obdCharacteristic == nullptr || obdWriteCharacteristic == nullptr)
  {
    return false;
  }

  if (!obdCharacteristic->canNotify())
  {
    Serial.println("[BLE PROFILE] RX characteristic cannot notify");
    return false;
  }

  obdCharacteristic->registerForNotify(onObdNotify);
  delay(80);

  // First try the normal Write Without Response behavior.
  obdWriteWithResponse = false;
  clearObdRxBuffer();

  String command = "ATI\r";

  Serial.println("[BLE PROFILE] Testing ATI with Write Without Response");
  obdWriteCharacteristic->writeValue(
    (uint8_t *)command.c_str(),
    command.length(),
    false
  );

  if (waitForObdTestResponse(700))
  {
    Serial.print("[BLE PROFILE] ATI response: ");
    Serial.println(obdRxSnapshot());
    Serial.println("[BLE PROFILE] Communication verified with Write Without Response");
    return true;
  }

  Serial.println("[BLE PROFILE] No ATI response; trying Write With Response");

  // Then try Write With Response. Some generic BLE adapters require it.
  obdWriteWithResponse = true;
  clearObdRxBuffer();

  obdWriteCharacteristic->writeValue(
    (uint8_t *)command.c_str(),
    command.length(),
    true
  );

  if (waitForObdTestResponse(900))
  {
    Serial.print("[BLE PROFILE] ATI response: ");
    Serial.println(obdRxSnapshot());
    Serial.println("[BLE PROFILE] Communication verified with Write With Response");
    return true;
  }

  Serial.println("[BLE PROFILE] ATI failed with both write modes");
  clearObdRxBuffer();
  return false;
}

bool tryObdBleProfile(
  const char *profileName,
  BLEUUID serviceUuid,
  BLEUUID notifyUuid,
  BLEUUID writeUuid,
  bool sharedCharacteristic
)
{
  if (bleClient == nullptr || !bleClient->isConnected())
  {
    return false;
  }

  Serial.println();
  Serial.print("[BLE PROFILE] Trying ");
  Serial.println(profileName);

  BLERemoteService *service = bleClient->getService(serviceUuid);

  if (service == nullptr)
  {
    Serial.print("[BLE PROFILE] ");
    Serial.print(profileName);
    Serial.println(" service not found");
    return false;
  }

  BLERemoteCharacteristic *notifyChar = service->getCharacteristic(notifyUuid);

  if (notifyChar == nullptr)
  {
    Serial.print("[BLE PROFILE] ");
    Serial.print(profileName);
    Serial.println(" notify/RX characteristic not found");
    return false;
  }

  BLERemoteCharacteristic *writeChar = notifyChar;

  if (!sharedCharacteristic)
  {
    writeChar = service->getCharacteristic(writeUuid);

    if (writeChar == nullptr)
    {
      Serial.print("[BLE PROFILE] ");
      Serial.print(profileName);
      Serial.println(" write/TX characteristic not found");
      return false;
    }
  }

  if (!writeChar->canWrite())
  {
    Serial.print("[BLE PROFILE] ");
    Serial.print(profileName);
    Serial.println(" write characteristic cannot write");
    return false;
  }

  obdCharacteristic = notifyChar;
  obdWriteCharacteristic = writeChar;
  connectedBleProfile = String(profileName);

  Serial.print("[BLE PROFILE] GATT layout found: ");
  Serial.println(profileName);

  // A structural GATT match is not enough. Prove the adapter actually
  // answers an ELM command before accepting this profile.
  if (!verifyCurrentObdBleProfile())
  {
    Serial.print("[BLE PROFILE] Rejecting ");
    Serial.print(profileName);
    Serial.println(" because ATI did not produce usable data");

    obdCharacteristic = nullptr;
    obdWriteCharacteristic = nullptr;
    connectedBleProfile = "";
    obdWriteWithResponse = false;
    clearObdRxBuffer();
    return false;
  }

  Serial.print("[BLE PROFILE] VERIFIED MATCH: ");
  Serial.println(profileName);

  return true;
}

bool configureObdBleProfile()
{
  obdCharacteristic = nullptr;
  obdWriteCharacteristic = nullptr;
  connectedBleProfile = "";
  obdWriteWithResponse = false;

  Serial.println();
  Serial.println("[BLE PROFILE] Starting full BLE OBD profile search");

  // Try every supported layout until one produces a real ATI response.
  if (tryObdBleProfile(
        "FFE0/FFE1",
        BLE_SERVICE_FFE0,
        BLE_CHAR_FFE1,
        BLE_CHAR_FFE1,
        true))
  {
    return true;
  }

  if (tryObdBleProfile(
        "FFF0/FFF1/FFF2",
        BLE_SERVICE_FFF0,
        BLE_CHAR_FFF1,
        BLE_CHAR_FFF2,
        false))
  {
    return true;
  }

  if (tryObdBleProfile(
        "18F0/2AF0/2AF1",
        BLE_SERVICE_18F0,
        BLE_CHAR_2AF0,
        BLE_CHAR_2AF1,
        false))
  {
    return true;
  }

  if (tryObdBleProfile(
        "NORDIC UART",
        BLE_SERVICE_NUS,
        BLE_CHAR_NUS_TX,
        BLE_CHAR_NUS_RX,
        false))
  {
    return true;
  }

  Serial.println("[BLE PROFILE] All supported profiles were tried; none returned usable OBD data");
  return false;
}

bool connectToBleResult(int index, int failReturnState)
{
  if (index < 0 || index >= bleResultCount) return false;

  ObdLinkGuard linkGuard;   // core 0 polling stays off the link until this returns

  initBleIfNeeded();

  resetAutoBrightnessState(brightnessMode == BRIGHTNESS_AUTO && !demoMode);
  clearLiveData();

  String name = bleResults[index].name;
  String address = bleResults[index].address;

  bleConnectingName = shortenBleName(name, 16);
  bleConnectMessage = "CONNECTING";
  bleMenuState = BLE_MENU_CONNECTING;
  redrawUI();
  forceLvglRefresh();

  Serial.print("Connecting to "); Serial.print(name);
  Serial.print(" at "); Serial.println(address);

  if (bleClient != nullptr)
  {
    if (bleClient->isConnected())
    {
      bleClient->disconnect();
      delay(200);
    }
    delete bleClient;
    bleClient = nullptr;
  }

  bleClient = BLEDevice::createClient();
  BLEAddress bleAddress(address.c_str());

  if (!bleClient->connect(bleAddress))
  {
    Serial.println("BLE connect failed");
    bleConnected = false;
    obdReady = false;
    obdCharacteristic = nullptr;
    obdWriteCharacteristic = nullptr;
    connectedBleProfile = "";
    bleConnectMessage = "FAILED";
    bleStatusText = "FAILED";
    redrawUI();
    forceLvglRefresh();
    delay(1200);

    bleMenuState = failReturnState;
    bleStatusText = (failReturnState == BLE_MENU_SELECT) ? "SELECT DEVICE" : "FAILED";
    redrawUI();
    return false;
  }

  Serial.println("BLE connected");
  bleConnected = true;
  setDemoMode(false);
  connectedBleName = name;
  connectedBleAddress = address;

  if (!configureObdBleProfile())
  {
    Serial.println("No supported BLE OBD profile found");
    bleConnected = false;
    obdReady = false;
    obdCharacteristic = nullptr;
    obdWriteCharacteristic = nullptr;
    connectedBleProfile = "";
    bleConnectMessage = "FAILED";
    bleStatusText = "UNSUPPORTED BLE";
    redrawUI();
    forceLvglRefresh();
    delay(1200);

    if (bleClient != nullptr && bleClient->isConnected())
    {
      bleClient->disconnect();
    }

    bleMenuState = failReturnState;
    bleStatusText = (failReturnState == BLE_MENU_SELECT) ? "SELECT DEVICE" : "FAILED";
    redrawUI();
    return false;
  }

  obdReady = true;

  if (!initializeObdAdapter())
  {
    Serial.println("OBD adapter init failed after BLE profile verification");
    bleConnectMessage = "FAILED";
    bleStatusText = "OBD INIT FAILED";
    redrawUI();
    forceLvglRefresh();
    delay(1200);

    if (bleClient != nullptr && bleClient->isConnected())
    {
      bleClient->disconnect();
    }

    bleConnected = false;
    obdReady = false;
    obdInitDone = false;
    obdCharacteristic = nullptr;
    obdWriteCharacteristic = nullptr;
    connectedBleProfile = "";
    obdWriteWithResponse = false;

    bleMenuState = failReturnState;
    redrawUI();
    return false;
  }

  bleConnectMessage = "CONNECTED";
  bleStatusText = "CONNECTED";

  prefs.begin("blueline", false);
  prefs.putString("bleName", connectedBleName);
  prefs.putString("bleAddr", connectedBleAddress);
  prefs.end();

  Serial.print("OBD characteristic ready using profile ");
  Serial.println(connectedBleProfile);
  redrawUI();
  forceLvglRefresh();
  delay(700);

  if (lastGaugeScreen != SCREEN_ALL_IN_ONE && lastGaugeScreen != SCREEN_BATTERY && lastGaugeScreen != SCREEN_RPM && lastGaugeScreen != SCREEN_SPEED && lastGaugeScreen != SCREEN_COOLANT && lastGaugeScreen != SCREEN_THROTTLE && lastGaugeScreen != SCREEN_INTAKE_AIR && lastGaugeScreen != SCREEN_AIRFLOW && lastGaugeScreen != SCREEN_MPG && lastGaugeScreen != SCREEN_TPMS && lastGaugeScreen != SCREEN_FUEL)
  {
    lastGaugeScreen = SCREEN_ALL_IN_ONE;
  }

  if (!isScreenShown(lastGaugeScreen))
  {
    lastGaugeScreen = firstShownScreen();
  }

  currentScreen = lastGaugeScreen;
  bleMenuState = BLE_MENU_MAIN;
  redrawUI();
  return true;
}

bool connectToSavedBle()
{
  // RECONNECT is only for the last saved BLE device.
  // It does not use the scan results unless the saved device exists.
  if (connectedBleAddress.length() == 0)
  {
    bleConnectingName = "SCAN FIRST";
    bleConnectMessage = "NO SAVED DEVICE";
    bleMenuState = BLE_MENU_CONNECTING;
    redrawUI();
    forceLvglRefresh();
    delay(1200);

    bleMenuState = BLE_MENU_MAIN;
    bleStatusText = "SCAN FIRST";
    redrawUI();
    return false;
  }

  bleResults[0].name = connectedBleName.length() > 0 ? connectedBleName : "SAVED DEVICE";
  bleResults[0].address = connectedBleAddress;
  bleResults[0].rssi = 0;
  bleResults[0].score = 999;
  if (bleResultCount < 1) bleResultCount = 1;

  return connectToBleResult(0, BLE_MENU_MAIN);
}

bool connectToSavedBleQuiet()
{
  // Quiet auto reconnect path.
  // This avoids the BLE menu CONNECTING / FAILED screens during startup.
  if (connectedBleAddress.length() == 0)
  {
    return false;
  }

  ObdLinkGuard linkGuard;   // core 0 polling stays off the link until this returns

  initBleIfNeeded();
  resetAutoBrightnessState(brightnessMode == BRIGHTNESS_AUTO && !demoMode);
  clearLiveData();

  String savedName = connectedBleName.length() > 0 ? connectedBleName : "SAVED DEVICE";
  String savedAddress = connectedBleAddress;

  Serial.print("Quiet auto reconnect to ");
  Serial.print(savedName);
  Serial.print(" at ");
  Serial.println(savedAddress);

  if (bleClient != nullptr)
  {
    if (bleClient->isConnected())
    {
      bleClient->disconnect();
      delay(150);
    }

    delete bleClient;
    bleClient = nullptr;
  }

  bleClient = BLEDevice::createClient();
  BLEAddress bleAddress(savedAddress.c_str());

  if (!bleClient->connect(bleAddress))
  {
    Serial.println("Quiet auto reconnect failed");
    bleConnected = false;
    obdReady = false;
    obdCharacteristic = nullptr;
    obdWriteCharacteristic = nullptr;
    connectedBleProfile = "";
    obdNotifyReady = false;
    obdInitDone = false;

    // Keep the saved device in RAM so manual RECONNECT still works.
    connectedBleName = savedName;
    connectedBleAddress = savedAddress;
    bleStatusText = "DISCONNECTED";

    return false;
  }

  Serial.println("Quiet auto reconnect BLE connected");

  if (!configureObdBleProfile())
  {
    Serial.println("Quiet auto reconnect: no supported BLE OBD profile found");

    if (bleClient != nullptr && bleClient->isConnected())
    {
      bleClient->disconnect();
    }

    bleConnected = false;
    obdReady = false;
    obdCharacteristic = nullptr;
    obdWriteCharacteristic = nullptr;
    connectedBleProfile = "";
    obdNotifyReady = false;
    obdInitDone = false;
    connectedBleName = savedName;
    connectedBleAddress = savedAddress;
    bleStatusText = "DISCONNECTED";

    return false;
  }

  bleConnected = true;
  setDemoMode(false);
  obdReady = true;
  connectedBleName = savedName;
  connectedBleAddress = savedAddress;

  if (!initializeObdAdapter())
  {
    Serial.println("Quiet auto reconnect: OBD init failed");

    if (bleClient != nullptr && bleClient->isConnected())
    {
      bleClient->disconnect();
    }

    bleConnected = false;
    obdReady = false;
    obdInitDone = false;
    obdCharacteristic = nullptr;
    obdWriteCharacteristic = nullptr;
    connectedBleProfile = "";
    obdWriteWithResponse = false;
    bleStatusText = "DISCONNECTED";
    return false;
  }

  bleStatusText = "CONNECTED";

  Serial.print("Quiet auto reconnect complete using profile ");
  Serial.println(connectedBleProfile);

  if (contentLayer != nullptr &&
      (currentScreen == SCREEN_BATTERY ||
       currentScreen == SCREEN_RPM ||
       currentScreen == SCREEN_SPEED ||
       currentScreen == SCREEN_COOLANT ||
       currentScreen == SCREEN_THROTTLE ||
       currentScreen == SCREEN_INTAKE_AIR ||
       currentScreen == SCREEN_AIRFLOW ||
       currentScreen == SCREEN_MPG ||
       currentScreen == SCREEN_BLE_MENU))
  {
    redrawUI();
  }

  return true;
}

void handleAutoReconnect()
{
  if (!autoReconnectEnabled) return;
  if (autoReconnectInProgress) return;
  if (bleConnected) return;
  if (connectedBleAddress.length() == 0) return;
  if (autoReconnectAttempts >= AUTO_RECONNECT_MAX_ATTEMPTS) return;

  // Do not auto reconnect while the user is inside menus/settings.
  // Manual RECONNECT still works there.
  if (!isGaugeScreen()) return;

  unsigned long now = millis();

  if (bootCompleteTime == 0) return;

  if (now - bootCompleteTime < AUTO_RECONNECT_START_DELAY)
  {
    return;
  }

  if (autoReconnectAttempts > 0 &&
      now - lastAutoReconnectAttemptTime < AUTO_RECONNECT_RETRY_DELAY)
  {
    return;
  }

  autoReconnectInProgress = true;
  autoReconnectAttempts++;
  lastAutoReconnectAttemptTime = now;

  Serial.print("Auto reconnect attempt ");
  Serial.print(autoReconnectAttempts);
  Serial.print(" of ");
  Serial.println(AUTO_RECONNECT_MAX_ATTEMPTS);

  bool success = connectToSavedBleQuiet();

  autoReconnectInProgress = false;

  if (success)
  {
    Serial.println("Auto reconnect succeeded");
    return;
  }

  if (autoReconnectAttempts >= AUTO_RECONNECT_MAX_ATTEMPTS)
  {
    bleStatusText = "DISCONNECTED";
    Serial.println("Auto reconnect stopped after 1 failed attempt");

    if (isGaugeScreen())
    {
      redrawUI();
    }
  }
}


// =====================================================
// OBD Live Data
// =====================================================

void onObdNotify(BLERemoteCharacteristic *characteristic, uint8_t *data, size_t length, bool isNotify)
{
  obdRxLock();

  for (size_t i = 0; i < length; i++)
  {
    char c = (char)data[i];

    if (c != '\0')
    {
      obdRxBuffer += c;
    }
  }

  obdRxUnlock();
}

void clearObdRxBuffer()
{
  obdRxLock();
  obdRxBuffer = "";
  obdRxUnlock();
}

bool sendObdCommandRaw(const String &command)
{
  if (!bleConnected || !obdReady ||
      obdCharacteristic == nullptr ||
      obdWriteCharacteristic == nullptr)
  {
    return false;
  }

  if (bleClient == nullptr || !bleClient->isConnected())
  {
    if (inObdPollTask())
    {
      // Core 0: don't tear down shared state here; loop() does the cleanup.
      obdLinkLost = true;
      return false;
    }

    bleConnected = false;
    obdReady = false;
    obdInitDone = false;
    obdCharacteristic = nullptr;
    obdWriteCharacteristic = nullptr;
    connectedBleProfile = "";
    obdWriteWithResponse = false;
    clearLiveData();
    return false;
  }

  String out = command;

  if (!out.endsWith("\r"))
  {
    out += "\r";
  }

  obdWriteCharacteristic->writeValue(
    (uint8_t *)out.c_str(),
    out.length(),
    obdWriteWithResponse
  );
  return true;
}

// Called on core 0 after each polled command (see sendObdCommand).
void recordObdLatency(bool gotPrompt, unsigned long elapsedMs)
{
  if (!gotPrompt)
  {
    obdLatencyTimedOut = true;
    return;
  }

  obdLatencyTimedOut = false;
  uint32_t sampleX8 = (uint32_t)elapsedMs * 8;

  if (!obdLatencyHasValue)
  {
    obdLatencyAvgX8 = sampleX8;   // first sample seeds the average
    obdLatencyHasValue = true;
  }
  else
  {
    // avg += (sample - avg) / 8, in x8 fixed point
    int32_t avg = (int32_t)obdLatencyAvgX8;
    avg += ((int32_t)sampleX8 - avg) / 8;
    obdLatencyAvgX8 = (uint32_t)avg;
  }
}

void resetObdLatency()
{
  obdLatencyHasValue = false;
  obdLatencyTimedOut = false;
  obdLatencyAvgX8 = 0;
}

String sendObdCommand(const String &command, unsigned long timeoutMs)
{
  obdCommandAbortedForTouch = false;
  clearObdRxBuffer();

  // Round trip starts before the BLE write, so it covers the whole path.
  unsigned long sendStart = millis();

  if (!sendObdCommandRaw(command))
  {
    return "";
  }

  unsigned long start = millis();

  if (inObdPollTask())
  {
    // Core 0: the UI runs on its own core, so just wait for the ELM prompt.
    bool gotPrompt = false;

    while (millis() - start < timeoutMs)
    {
      vTaskDelay(pdMS_TO_TICKS(2));

      if (obdRxHasPrompt())
      {
        gotPrompt = true;
        break;
      }
    }

    // Latency: only commands that reach the car. Adapter-only AT commands
    // (ATSH header switches etc.) answer instantly and would skew the
    // average; ATRV is the battery gauge's own reading, so it counts.
    if (!command.startsWith("AT") || command == "ATRV")
    {
      recordObdLatency(gotPrompt, millis() - sendStart);
    }

    // Timed out: count it as a miss, but let the adapter finish first (see
    // OBD_RESYNC_MS) so the late answer can't interrupt or pollute the next
    // request. Whatever arrives is discarded.
    if (!gotPrompt)
    {
      unsigned long resyncStart = millis();

      while (millis() - resyncStart < OBD_RESYNC_MS)
      {
        vTaskDelay(pdMS_TO_TICKS(2));

        if (obdRxHasPrompt())
        {
          break;
        }
      }

      clearObdRxBuffer();

      Serial.print("OBD ");
      Serial.print(command);
      Serial.println(" => timeout");

      return "";
    }
  }
  else
  {
    // Core 1 (connect / adapter init): keep the UI alive while waiting.
    while (millis() - start < timeoutMs)
    {
      // Touch/swipe must win over OBD. If the user starts swiping, abort the
      // current OBD wait instead of blocking screen navigation.
      handleTouch();
      handleRepeatButtonHold();

      if (touchActive || pendingTouchRelease ||
          (millis() - lastUserTouchActivityTime < OBD_TOUCH_PAUSE_TIME))
      {
        obdCommandAbortedForTouch = true;
        return "";
      }

      lv_tick_inc(5);
      lv_timer_handler();
      delay(5);

      if (obdRxHasPrompt())
      {
        break;
      }
    }
  }

  String response = obdRxSnapshot();
  response.trim();

  Serial.print("OBD ");
  Serial.print(command);
  Serial.print(" => ");
  Serial.println(response);

  return response;
}

bool initializeObdAdapter()
{
  if (!bleConnected ||
      obdCharacteristic == nullptr ||
      obdWriteCharacteristic == nullptr)
  {
    return false;
  }

  obdNotifyReady = false;
  obdInitDone = false;

  if (obdCharacteristic->canNotify())
  {
    // Safe to register again after profile verification.
    obdCharacteristic->registerForNotify(onObdNotify);
    obdNotifyReady = true;
    Serial.println("OBD notify enabled");
  }
  else
  {
    Serial.println("OBD characteristic does not support notify");
    return false;
  }

  Serial.print("OBD BLE profile: ");
  Serial.println(connectedBleProfile);
  Serial.print("OBD write mode: ");
  Serial.println(obdWriteWithResponse ? "WITH RESPONSE" : "WITHOUT RESPONSE");

  delay(100);

  // Verify the chosen profile again before full ELM initialization.
  String atiResponse = sendObdCommand("ATI", 700);

  if (atiResponse.length() == 0)
  {
    Serial.println("OBD ATI verification failed");
    return false;
  }

  Serial.print("OBD adapter identity: ");
  Serial.println(atiResponse);

  sendObdCommand("ATZ", 700);
  delay(120);
  sendObdCommand("ATE0", 300);   // echo off
  sendObdCommand("ATL0", 300);   // linefeeds off
  sendObdCommand("ATS0", 300);   // spaces off
  sendObdCommand("ATH0", 300);   // headers off
  sendObdCommand("ATAT1", 300);  // adaptive timing on
  sendObdCommand("ATST0A", 300); // shorter ELM timeout
  sendObdCommand("ATSP0", 450);  // automatic protocol

  // Final vehicle-data sanity check. A valid 0100 reply normally begins 4100.
  String supportedPidResponse = sendObdCommand("0100", 900);

  if (supportedPidResponse.length() == 0)
  {
    Serial.println("OBD initialization completed, but vehicle PID 0100 returned no data");
    // Keep the connection active because some ECUs/adapters may need a little
    // more time after protocol selection. Live polling can still recover.
  }
  else
  {
    Serial.print("OBD 0100 verification: ");
    Serial.println(supportedPidResponse);
  }

  obdInitDone = true;
  lastObdPollTime = 0;
  obdPollStep = OBD_POLL_VOLTAGE;

  return true;
}

int hexByteToInt(const String &token)
{
  char *endPtr = nullptr;
  return (int)strtol(token.c_str(), &endPtr, 16);
}

void parseBatteryVoltage(const String &response)
{
  String clean = response;

  // Use ASCII codes to avoid broken escaped newline characters in Arduino.
  clean.replace((char)13, ' ');
  clean.replace((char)10, ' ');
  clean.replace('>', ' ');
  clean.trim();

  // Some adapters return "12.4V", others may return just "12.4".
  // Accept the first realistic voltage-looking number in the response.
  bool foundVoltage = false;

  for (int i = 0; i < clean.length(); i++)
  {
    char c = clean.charAt(i);

    if ((c >= '0' && c <= '9') || c == '.')
    {
      int start = i;
      int end = i;

      while (end < clean.length())
      {
        char n = clean.charAt(end);

        if ((n >= '0' && n <= '9') || n == '.')
        {
          end++;
        }
        else
        {
          break;
        }
      }

      String candidate = clean.substring(start, end);
      float voltage = candidate.toFloat();

      if (voltage > 5.0 && voltage < 20.0)
      {
        liveBatteryVoltage = voltage;
        hasLiveVoltage = true;
        foundVoltage = true;
        break;
      }

      i = end;
    }
  }

  if (!foundVoltage)
  {
    hasLiveVoltage = false;
  }
}

void parseControlModuleVoltage(const String &response)
{
  String clean = response;
  clean.toUpperCase();
  clean.replace("\r", " ");
  clean.replace("\n", " ");
  clean.replace(">", " ");
  clean.replace(" ", "");

  int idx = clean.indexOf("4142");

  if (idx < 0 || clean.length() < idx + 8)
  {
    hasLiveVoltage = false;
    return;
  }

  String aText = clean.substring(idx + 4, idx + 6);
  String bText = clean.substring(idx + 6, idx + 8);

  int A = hexByteToInt(aText);
  int B = hexByteToInt(bText);

  float voltage = ((A * 256) + B) / 1000.0;

  if (voltage > 5.0 && voltage < 20.0)
  {
    liveBatteryVoltage = voltage;
    hasLiveVoltage = true;
  }
  else
  {
    hasLiveVoltage = false;
  }
}

void parseRpm(const String &response)
{
  String clean = response;
  clean.toUpperCase();
  clean.replace("\r", " ");
  clean.replace("\n", " ");
  clean.replace(">", " ");
  clean.replace(" ", "");

  int idx = clean.indexOf("410C");

  if (idx < 0 || clean.length() < idx + 8)
  {
    hasLiveRpm = false;
    return;
  }

  String aText = clean.substring(idx + 4, idx + 6);
  String bText = clean.substring(idx + 6, idx + 8);

  int A = hexByteToInt(aText);
  int B = hexByteToInt(bText);

  int rpm = ((A * 256) + B) / 4;

  if (rpm >= 0 && rpm <= 12000)
  {
    liveRpm = rpm;
    hasLiveRpm = true;
    lastRpmUpdateMs = millis();
  }
  else
  {
    hasLiveRpm = false;
  }
}

void parseSpeed(const String &response)
{
  String clean = response;
  clean.toUpperCase();
  clean.replace("\r", " ");
  clean.replace("\n", " ");
  clean.replace(">", " ");
  clean.replace(" ", "");

  int idx = clean.indexOf("410D");

  if (idx < 0 || clean.length() < idx + 6)
  {
    hasLiveSpeed = false;
    return;
  }

  String aText = clean.substring(idx + 4, idx + 6);
  int speed = hexByteToInt(aText);

  if (speed >= 0 && speed <= 255)
  {
    liveSpeedKph = speed;
    hasLiveSpeed = true;
  }
  else
  {
    hasLiveSpeed = false;
  }
}

void parseCoolantTemp(const String &response)
{
  String clean = response;
  clean.toUpperCase();
  clean.replace("\r", " ");
  clean.replace("\n", " ");
  clean.replace(">", " ");
  clean.replace(" ", "");

  int idx = clean.indexOf("4105");

  if (idx < 0 || clean.length() < idx + 6)
  {
    hasLiveCoolantTemp = false;
    return;
  }

  String aText = clean.substring(idx + 4, idx + 6);
  int A = hexByteToInt(aText);
  int coolantC = A - 40;

  if (coolantC >= -40 && coolantC <= 215)
  {
    liveCoolantTempC = coolantC;
    hasLiveCoolantTemp = true;
  }
  else
  {
    hasLiveCoolantTemp = false;
  }
}

void parseThrottlePosition(const String &response)
{
  String clean = response;
  clean.toUpperCase();
  clean.replace("\r", " ");
  clean.replace("\n", " ");
  clean.replace(">", " ");
  clean.replace(" ", "");

  int idx = clean.indexOf("4111");

  if (idx < 0 || clean.length() < idx + 6)
  {
    hasLiveThrottle = false;
    return;
  }

  String aText = clean.substring(idx + 4, idx + 6);
  int A = hexByteToInt(aText);

  int throttle = (A * 100 + 127) / 255;

  if (throttle >= 0 && throttle <= 100)
  {
    liveThrottlePercent = throttle;
    hasLiveThrottle = true;
  }
  else
  {
    hasLiveThrottle = false;
  }
}

void parseIntakeAirTemp(const String &response)
{
  String clean = response;
  clean.toUpperCase();
  clean.replace("\r", " ");
  clean.replace("\n", " ");
  clean.replace(">", " ");
  clean.replace(" ", "");

  int idx = clean.indexOf("410F");

  if (idx < 0 || clean.length() < idx + 6)
  {
    hasLiveIntakeAirTemp = false;
    return;
  }

  String aText = clean.substring(idx + 4, idx + 6);
  int A = hexByteToInt(aText);
  int intakeAirC = A - 40;

  if (intakeAirC >= -40 && intakeAirC <= 215)
  {
    liveIntakeAirTempC = intakeAirC;
    hasLiveIntakeAirTemp = true;
  }
  else
  {
    hasLiveIntakeAirTemp = false;
  }
}

void parseMafAirflow(const String &response)
{
  String clean = response;
  clean.toUpperCase();
  clean.replace("\r", " ");
  clean.replace("\n", " ");
  clean.replace(">", " ");
  clean.replace(" ", "");

  int idx = clean.indexOf("4110");

  if (idx < 0 || clean.length() < idx + 8)
  {
    hasLiveMaf = false;
    return;
  }

  String aText = clean.substring(idx + 4, idx + 6);
  String bText = clean.substring(idx + 6, idx + 8);

  int A = hexByteToInt(aText);
  int B = hexByteToInt(bText);

  float maf = ((A * 256) + B) / 100.0;

  if (maf >= 0.0 && maf <= 655.35)
  {
    liveMafGps = maf;
    hasLiveMaf = true;
  }
  else
  {
    hasLiveMaf = false;
  }
}

// Last successful reading per live value, for OBD_VALUE_HOLD_MS.
// Slots: 0 voltage (ATRV / 0142), 1 RPM, 2 speed, 3 coolant, 4 throttle,
// 5 intake air, 6 MAF. 0 = no good reading yet.
const int OBD_VALUE_SLOTS = 7;
unsigned long obdValueLastGoodMs[OBD_VALUE_SLOTS] = {0};

int obdValueSlot(const String &command)
{
  if (command == "ATRV" || command == "0142") return 0;
  if (command == "010C") return 1;
  if (command == "010D") return 2;
  if (command == "0105") return 3;
  if (command == "0111") return 4;
  if (command == "010F") return 5;
  if (command == "0110") return 6;
  return -1;
}

bool *obdValueValidFlag(int slot)
{
  switch (slot)
  {
    case 0: return &hasLiveVoltage;
    case 1: return &hasLiveRpm;
    case 2: return &hasLiveSpeed;
    case 3: return &hasLiveCoolantTemp;
    case 4: return &hasLiveThrottle;
    case 5: return &hasLiveIntakeAirTemp;
    case 6: return &hasLiveMaf;
  }
  return nullptr;
}

void resetObdValueHold()
{
  for (int i = 0; i < OBD_VALUE_SLOTS; i++)
  {
    obdValueLastGoodMs[i] = 0;
  }
}

// Parses one reply, then applies the miss hold: the parsers clear the value's
// hasLive flag on a miss but leave the value itself alone, so if the last
// good reading is recent enough the flag is simply set back and the gauge
// keeps showing it.
// Returns true when this reply gave a new reading (false on a miss, even if
// the value is being held).
bool parseObdResponse(const String &command, const String &response)
{
  parseObdResponseRaw(command, response);

  int slot = obdValueSlot(command);
  bool *valid = obdValueValidFlag(slot);

  if (valid == nullptr)
  {
    return false;
  }

  unsigned long now = millis();

  if (*valid)
  {
    obdValueLastGoodMs[slot] = now;
    return true;
  }

  if (obdValueLastGoodMs[slot] != 0 &&
      now - obdValueLastGoodMs[slot] < OBD_VALUE_HOLD_MS)
  {
    *valid = true;
  }

  return false;
}

void parseObdResponseRaw(const String &command, const String &response)
{
  if (response.length() == 0)
  {
    if (command == "ATRV" || command == "0142") hasLiveVoltage = false;
    if (command == "010C") hasLiveRpm = false;
    if (command == "010D") hasLiveSpeed = false;
    if (command == "0105") hasLiveCoolantTemp = false;
    if (command == "0111") hasLiveThrottle = false;
    if (command == "010F") hasLiveIntakeAirTemp = false;
    if (command == "0110") hasLiveMaf = false;
    return;
  }

  if (command == "ATRV")
  {
    parseBatteryVoltage(response);
  }
  else if (command == "0142")
  {
    parseControlModuleVoltage(response);
  }
  else if (command == "010C")
  {
    parseRpm(response);
  }
  else if (command == "010D")
  {
    parseSpeed(response);
  }
  else if (command == "0105")
  {
    parseCoolantTemp(response);
  }
  else if (command == "0111")
  {
    parseThrottlePosition(response);
  }
  else if (command == "010F")
  {
    parseIntakeAirTemp(response);
  }
  else if (command == "0110")
  {
    parseMafAirflow(response);
  }
}

// Gauge screens that don't show RPM themselves but would need it for the
// shift alert. The alert is now only on All-In-One and RPM (which poll RPM
// anyway), so no screen interleaves RPM; the other screens poll only their
// own values. Return true for a screen here to bring the interleave back.
bool screenNeedsRpmInterleave()
{
  return false;
}

String getCurrentGaugeObdCommand()
{
  if (screenNeedsRpmInterleave() && obdRpmInterleaveTurn) return "010C";

  if (currentScreen == SCREEN_BATTERY) return "ATRV";
  if (currentScreen == SCREEN_ALL_IN_ONE)
  {
    // Shift alert: only RPM is on screen, so poll nothing else.
    if (shiftAlertActive) return "010C";

    // RPM in slots 0 and 2.
    if (allInOnePollStep % 2 == 0) return "010C";

    // Slots 1 and 3: intake air when due, else speed / throttle.
    if (allInOneIntakePollMs == 0 ||
        millis() - allInOneIntakePollMs >= ALL_IN_ONE_INTAKE_INTERVAL)
    {
      return "010F";
    }

    return allInOnePollStep == 1 ? "010D" : "0111";
  }
  if (currentScreen == SCREEN_RPM) return "010C";
  if (currentScreen == SCREEN_SPEED) return "010D";
  if (currentScreen == SCREEN_COOLANT) return "0105";
  if (currentScreen == SCREEN_THROTTLE) return "0111";
  if (currentScreen == SCREEN_INTAKE_AIR) return "010F";
  if (currentScreen == SCREEN_AIRFLOW) return "0110";
  // MPG and fuel (for the average MPG and range): speed and MAF in turn.
  if (currentScreen == SCREEN_MPG || currentScreen == SCREEN_FUEL)
  {
    return mpgPollStep == 0 ? "010D" : "0110";
  }

  return "";
}

unsigned long getCurrentGaugePollInterval(const String &command)
{
  // RPM Turbo Mode: poll RPM as fast as the BLE adapter/ECU can reasonably answer.
  if (RPM_TURBO_MODE && currentScreen == SCREEN_RPM && command == "010C")
  {
    return RPM_TURBO_INTERVAL;
  }

  // All-In-One: back to back like the RPM page (next request as soon as the
  // answer is in, 50 ms minimum), so RPM every other request stays fast.
  if (RPM_TURBO_MODE && currentScreen == SCREEN_ALL_IN_ONE)
  {
    return RPM_TURBO_INTERVAL;
  }

  // Interleaved screens poll fast too, so RPM (shift alert) stays responsive.
  if (currentScreen == SCREEN_ALL_IN_ONE || screenNeedsRpmInterleave())
  {
    return OBD_POLL_INTERVAL;
  }

  // RPM, speed, throttle, and MAF should feel live.
  if (command == "010C" || command == "010D" || command == "0111" || command == "0110")
  {
    return OBD_POLL_INTERVAL;
  }

  // Coolant, intake air and battery voltage change slowly: once a second
  // (also one screen rebuild per second instead of three).
  return 1000;
}

unsigned long getCurrentGaugeObdTimeout(const String &command)
{
  // ATRV can be slower when the car is off and the adapter is awake by itself.
  // Give it more time so adapter voltage still works without ignition.
  if (command == "ATRV")
  {
    return 600;
  }

  // Polling runs on core 0, so these waits never block the UI. On time
  // answers return early; see OBD_FAST_TIMEOUT.
  if (command == "010C" || command == "010D" || command == "0111" || command == "0110")
  {
    return OBD_FAST_TIMEOUT;
  }

  return OBD_SLOW_TIMEOUT;   // coolant, intake air, 0142
}

void pollObdLiveData()
{
  if (!bleConnected || !obdReady || !obdInitDone || obdCharacteristic == nullptr)
  {
    return;
  }

  // Do not keep polling OBD while inside menus/settings.
  if (!isGaugeScreen())
  {
    return;
  }

  // Runs on core 0 (obdPollTask). The UI has its own core, so polling no
  // longer pauses while the user touches or swipes.
  unsigned long now = millis();

  if (obdLinkLost)
  {
    return;   // waiting for loop() to run the disconnect cleanup
  }

  if (bleClient == nullptr || !bleClient->isConnected())
  {
    Serial.println("BLE disconnected during OBD poll");
    obdLinkLost = true;   // loop() calls disconnectBle() + redrawUI() on core 1
    return;
  }

  String command = getCurrentGaugeObdCommand();

  if (command.length() == 0)
  {
    return;
  }

  unsigned long interval = getCurrentGaugePollInterval(command);

  if (now - lastObdPollTime < interval)
  {
    return;
  }

  lastObdPollTime = now;

  String response = sendObdCommand(command, getCurrentGaugeObdTimeout(command));

  if (obdCommandAbortedForTouch)
  {
    return;
  }

  bool freshReading = parseObdResponse(command, response);

  bool wasRpmInterleave = screenNeedsRpmInterleave() && obdRpmInterleaveTurn;

  if (screenNeedsRpmInterleave())
  {
    obdRpmInterleaveTurn = !obdRpmInterleaveTurn;
  }

  // Average MPG is accumulated in loop() on core 1, because it saves to
  // Preferences, which the UI also uses.

  // Battery fallback: some BLE OBD adapters do not answer ATRV reliably.
  // If ATRV fails, try standard PID 0142 control module voltage.
  // (freshReading, not hasLiveVoltage: the miss hold may keep that true.)
  if (currentScreen == SCREEN_BATTERY && command == "ATRV" && !freshReading)
  {
    String fallbackResponse = sendObdCommand("0142", getCurrentGaugeObdTimeout("0142"));

    if (!obdCommandAbortedForTouch)
    {
      parseObdResponse("0142", fallbackResponse);
    }
  }

  // MPG and fuel alternate speed and MAF; RPM turns don't count.
  if ((currentScreen == SCREEN_MPG || currentScreen == SCREEN_FUEL) && !wasRpmInterleave)
  {
    mpgPollStep = mpgPollStep == 0 ? 1 : 0;
  }

  if (currentScreen == SCREEN_ALL_IN_ONE)
  {
    if (command == "010F")
    {
      allInOneIntakePollMs = millis();
    }

    // RPM in an odd slot means the shift alert forced it: keep the rotation
    // where it is, so speed / throttle resume right after the alert.
    bool alertRpm = command == "010C" && allInOnePollStep % 2 == 1;

    if (!alertRpm)
    {
      allInOnePollStep = (allInOnePollStep + 1) % 4;
    }
  }

  obdLiveDataChanged = true;   // loop() redraws on core 1
}

// =====================================================
// CAN sniff (debug, Serial Monitor)
// =====================================================
//
// Listens to all CAN traffic on the OBD port for a few seconds and prints a
// summary per message ID, to find which message carries a value the car does
// not offer as a standard PID (e.g. headlights / dash dimmer on the ND).
//
// Type in the Serial Monitor (115200, line ending "Newline" or "Both"):
//   sniff <seconds> <label> [id=<filter>]
//   e.g.  sniff 10 lights_off
//         sniff 10 lights_on
//         sniff 15 dimmer id=4XX     (only IDs 400-4FF; X = any hex digit)
//
// While it runs, normal polling is paused (gauges hold, then show "--").
// The adapter can only pass on part of a busy bus over BLE; when its buffer
// fills (BUFFER FULL) monitoring is restarted, so a longer run sees more.
// Use id= to narrow it down once a candidate range is known.

const int CAN_SNIFF_MAX_IDS = 160;
const int CAN_SNIFF_MAX_SECONDS = 60;

struct CanSniffEntry
{
  uint32_t id;
  uint32_t count;
  uint8_t len;
  uint8_t first[8];
  uint8_t last[8];
  uint8_t changedMask;   // bit n = byte n changed during the run
};

CanSniffEntry canSniffEntries[CAN_SNIFF_MAX_IDS];
int canSniffEntryCount = 0;
uint32_t canSniffDroppedIds = 0;   // frames from IDs past CAN_SNIFF_MAX_IDS

// Set by loop() (core 1), run by the poll task (core 0). The label and
// filter are written before canSniffRequestSec, which starts the run.
volatile int canSniffRequestSec = 0;
char canSniffLabel[32] = "";
char canSniffFilter[12] = "";

int hexDigitValue(char c)
{
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  return -1;
}

// One monitor line with headers and spaces on, CAF off:
//   "4B0 00 00 00 00 27 10 00 00"   (11-bit)  or 29-bit "18 DA F1 10 ..."
// Only 11-bit lines are counted (the ND's HS-CAN uses 11-bit IDs).
void canSniffParseLine(const String &line)
{
  if (line.length() < 3) return;

  int pos = 0;
  int n = line.length();

  // ID: exactly 3 hex digits followed by a space or the end.
  uint32_t id = 0;
  for (int i = 0; i < 3; i++)
  {
    int v = hexDigitValue(line[i]);
    if (v < 0) return;
    id = (id << 4) | v;
  }
  pos = 3;
  if (pos < n && line[pos] != ' ') return;

  uint8_t data[8];
  uint8_t len = 0;

  while (pos < n && len < 8)
  {
    while (pos < n && line[pos] == ' ') pos++;
    if (pos + 1 >= n) break;

    int hi = hexDigitValue(line[pos]);
    int lo = hexDigitValue(line[pos + 1]);
    if (hi < 0 || lo < 0) break;   // e.g. "<DATA ERROR"

    data[len++] = (uint8_t)((hi << 4) | lo);
    pos += 2;
  }

  CanSniffEntry *entry = nullptr;
  for (int i = 0; i < canSniffEntryCount; i++)
  {
    if (canSniffEntries[i].id == id)
    {
      entry = &canSniffEntries[i];
      break;
    }
  }

  if (entry == nullptr)
  {
    if (canSniffEntryCount >= CAN_SNIFF_MAX_IDS)
    {
      canSniffDroppedIds++;
      return;
    }

    entry = &canSniffEntries[canSniffEntryCount++];
    entry->id = id;
    entry->count = 0;
    entry->len = len;
    entry->changedMask = 0;
    memcpy(entry->first, data, len);
    memcpy(entry->last, data, len);
  }

  for (int b = 0; b < len && b < entry->len; b++)
  {
    if (data[b] != entry->last[b]) entry->changedMask |= (1 << b);
  }

  memcpy(entry->last, data, len);
  entry->len = len;
  entry->count++;
}

// Moves what has arrived out of obdRxBuffer (under its lock).
String obdRxTake()
{
  obdRxLock();
  String chunk = obdRxBuffer;
  obdRxBuffer = "";
  obdRxUnlock();
  return chunk;
}

void printHexByte(uint8_t b)
{
  if (b < 0x10) Serial.print('0');
  Serial.print(b, HEX);
}

void printCanSniffBytes(const uint8_t *data, uint8_t len)
{
  for (int b = 0; b < 8; b++)
  {
    if (b < len) printHexByte(data[b]);
    else Serial.print("  ");
    if (b < 7) Serial.print(' ');
  }
}

// Runs on core 0 inside the poll task's link guard, so nothing else uses the
// adapter meanwhile.
void runCanSniff(int seconds)
{
  Serial.println();
  Serial.print("=== CAN SNIFF '");
  Serial.print(canSniffLabel);
  Serial.print("' ");
  Serial.print(seconds);
  Serial.print(" s");
  if (canSniffFilter[0] != '\0')
  {
    Serial.print(" filter ");
    Serial.print(canSniffFilter);
  }
  Serial.println(" ===");

  canSniffEntryCount = 0;
  canSniffDroppedIds = 0;

  sendObdCommand("ATH1", 300);    // show the CAN ID
  sendObdCommand("ATS1", 300);    // spaces between bytes
  sendObdCommand("ATCAF0", 300);  // raw 8 data bytes, no ISO-TP formatting
  if (canSniffFilter[0] != '\0')
  {
    sendObdCommand(String("ATCRA") + canSniffFilter, 300);
  }

  unsigned long start = millis();
  unsigned long durationMs = (unsigned long)seconds * 1000UL;
  uint32_t lines = 0;
  int restarts = 0;
  String pending = "";

  clearObdRxBuffer();
  sendObdCommandRaw("ATMA");

  while (millis() - start < durationMs && bleConnected)
  {
    vTaskDelay(pdMS_TO_TICKS(5));

    pending += obdRxTake();

    int cut;
    while ((cut = pending.indexOf('\r')) >= 0)
    {
      String line = pending.substring(0, cut);
      pending.remove(0, cut + 1);
      line.trim();

      if (line.length() == 0) continue;

      if (line.indexOf('>') >= 0 || line.startsWith("BUFFER FULL") ||
          line.startsWith("STOPPED") || line.startsWith("CAN ERROR"))
      {
        continue;
      }

      canSniffParseLine(line);
      lines++;
    }

    // The adapter stopped (buffer full, error): its prompt is back. Restart.
    if (pending.indexOf('>') >= 0)
    {
      pending = "";
      restarts++;
      clearObdRxBuffer();
      sendObdCommandRaw("ATMA");
    }

    // A line that never ends is junk; don't let it grow forever.
    if (pending.length() > 256) pending = "";
  }

  // Any character stops monitoring; wait for the prompt, then restore.
  sendObdCommandRaw("");
  unsigned long stopStart = millis();
  while (millis() - stopStart < 1000 && !obdRxHasPrompt())
  {
    vTaskDelay(pdMS_TO_TICKS(5));
  }
  clearObdRxBuffer();

  if (canSniffFilter[0] != '\0')
  {
    sendObdCommand("ATCRA", 300);   // no argument = filter off
  }
  sendObdCommand("ATCAF1", 300);
  sendObdCommand("ATS0", 300);
  sendObdCommand("ATH0", 300);

  // Sort by ID for easy comparison between runs.
  for (int i = 1; i < canSniffEntryCount; i++)
  {
    CanSniffEntry key = canSniffEntries[i];
    int j = i - 1;
    while (j >= 0 && canSniffEntries[j].id > key.id)
    {
      canSniffEntries[j + 1] = canSniffEntries[j];
      j--;
    }
    canSniffEntries[j + 1] = key;
  }

  Serial.print("--- '");
  Serial.print(canSniffLabel);
  Serial.print("': ");
  Serial.print(lines);
  Serial.print(" frames, ");
  Serial.print(canSniffEntryCount);
  Serial.print(" IDs, ");
  Serial.print(restarts);
  Serial.println(" restarts (buffer full)");
  if (canSniffDroppedIds > 0)
  {
    Serial.print("--- ");
    Serial.print(canSniffDroppedIds);
    Serial.println(" frames from extra IDs not counted (table full)");
  }
  Serial.println("ID   count  last data                changed  first data");

  for (int i = 0; i < canSniffEntryCount; i++)
  {
    const CanSniffEntry &e = canSniffEntries[i];
    char head[20];
    snprintf(head, sizeof(head), "%03lX %6lu  ", (unsigned long)e.id, (unsigned long)e.count);
    Serial.print(head);
    printCanSniffBytes(e.last, e.len);
    Serial.print("  ");
    for (int b = 0; b < 8; b++)
    {
      Serial.print(b < e.len ? ((e.changedMask & (1 << b)) ? '*' : '.') : ' ');
    }
    Serial.print(' ');
    printCanSniffBytes(e.first, e.len);
    Serial.println();
  }

  Serial.println("=== END CAN SNIFF ===");
  Serial.println();
}

// Core 0, inside the link guard: run a requested sniff once the link is up.
void pollCanSniff()
{
  int seconds = canSniffRequestSec;
  if (seconds <= 0) return;

  canSniffRequestSec = 0;

  if (!bleConnected || !obdReady || !obdInitDone)
  {
    Serial.println("sniff: not connected to the OBD adapter");
    return;
  }

  runCanSniff(seconds);
}

// Core 1 (loop): reads Serial Monitor commands.
void handleSerialCommands()
{
  static String serialLine = "";

  while (Serial.available() > 0)
  {
    char c = (char)Serial.read();

    if (c != '\n' && c != '\r')
    {
      if (serialLine.length() < 80) serialLine += c;
      continue;
    }

    String cmd = serialLine;
    serialLine = "";
    cmd.trim();
    if (cmd.length() == 0) continue;

    if (!cmd.startsWith("sniff"))
    {
      Serial.print("Unknown command: ");
      Serial.println(cmd);
      Serial.println("Usage: sniff <seconds> <label> [id=<filter, e.g. 4XX>]");
      continue;
    }

    if (canSniffRequestSec > 0)
    {
      Serial.println("sniff: one is already waiting to start");
      continue;
    }

    // sniff <seconds> <label> [id=<filter>]
    int seconds = 10;
    String label = "";
    String filter = "";
    String rest = cmd.substring(5);
    rest.trim();

    while (rest.length() > 0)
    {
      int space = rest.indexOf(' ');
      String token = space < 0 ? rest : rest.substring(0, space);
      rest = space < 0 ? "" : rest.substring(space + 1);
      rest.trim();

      if (token.startsWith("id="))
      {
        filter = token.substring(3);
        filter.toUpperCase();
      }
      else if (token.toInt() > 0 && label.length() == 0 && filter.length() == 0)
      {
        seconds = token.toInt();
      }
      else
      {
        if (label.length() > 0) label += "_";
        label += token;
      }
    }

    seconds = constrain(seconds, 1, CAN_SNIFF_MAX_SECONDS);
    if (label.length() == 0) label = "run";

    bool filterOk = filter.length() == 3;
    for (unsigned int i = 0; i < filter.length(); i++)
    {
      char f = filter[i];
      if (hexDigitValue(f) < 0 && f != 'X') filterOk = false;
    }
    if (filter.length() > 0 && !filterOk)
    {
      Serial.println("sniff: id= takes 3 characters, hex digits or X (e.g. id=4XX)");
      continue;
    }

    strncpy(canSniffLabel, label.c_str(), sizeof(canSniffLabel) - 1);
    canSniffLabel[sizeof(canSniffLabel) - 1] = '\0';
    strncpy(canSniffFilter, filter.c_str(), sizeof(canSniffFilter) - 1);
    canSniffFilter[sizeof(canSniffFilter) - 1] = '\0';
    canSniffRequestSec = seconds;   // last: this starts it

    Serial.print("sniff: starting '");
    Serial.print(label);
    Serial.print("' for ");
    Serial.print(seconds);
    Serial.println(" s");
  }
}

// =====================================================
// v156: AUTO brightness, passive Mazda 0x09A TNS monitor
// =====================================================
// Signal attribution: berumiya 990S labo, CAN_DBC_6thGenMazda (CC BY 4.0)
// https://github.com/berumiya/CAN_DBC_6thGenMazda
// HS_BCMM ID 154 (0x09A), Headlight 7|4@0+: 0 Off, 2 TNS,
// 3 TNS+Low, 12 High. Inferred lighting state, not bulb feedback.
// No 0x091, PanelLight, or vehicle control commands are used.

// Strictly accept an 11-bit 09A ID and eight complete data bytes, with
// optional ELM DLC digit 8. Support both spaced and compact output.
bool parseAutoTailFrame(const char *line, uint8_t *data)
{
  char compact[21];
  size_t n = 0;
  for (const char *p = line; *p; ++p)
  {
    if (*p == ' ' || *p == '\t') continue;
    if (hexDigitValue(*p) < 0 || n >= sizeof(compact) - 1) return false;
    compact[n++] = *p;
  }
  if ((n != 19 && n != 20) || compact[0] != '0' || compact[1] != '9' ||
      hexDigitValue(compact[2]) != 10) return false;
  size_t pos = 3;
  if (n == 20 && compact[pos++] != '8') return false;
  for (int i = 0; i < 8; ++i)
  {
    int hi = hexDigitValue(compact[pos++]);
    int lo = hexDigitValue(compact[pos++]);
    data[i] = (uint8_t)((hi << 4) | lo);
  }
  return true;
}

int decodeAutoTailState(uint8_t firstByte)
{
  switch ((firstByte >> 4) & 0x0F)
  {
    case 0: return 0;
    case 2: case 3: case 12: return 1;
    default: return -1;  // undocumented state: never guess
  }
}

bool autoTailAtOk(const char *command)
{
  String response = sendObdCommand(command, 300);
  response.toUpperCase();
  return response.indexOf("OK") >= 0 && response.indexOf('>') >= 0;
}

// Stop ATMA with a single space (any character stops monitoring). Do not
// send an empty CR, which could repeat ATMA if the adapter just stopped.
bool stopAutoTailMonitor(bool promptSeen)
{
  if (promptSeen || obdRxHasPrompt()) return true;
  if (!bleClient || !bleClient->isConnected() || !obdWriteCharacteristic)
    return false;
  uint8_t stop = ' ';
  obdWriteCharacteristic->writeValue(&stop, 1, obdWriteWithResponse);
  uint32_t start = millis();
  while ((uint32_t)(millis() - start) < 500)
  {
    if (obdRxHasPrompt()) return true;
    vTaskDelay(pdMS_TO_TICKS(5));
  }
  if (obdRxHasPrompt()) return true;
  // Some BLE ELM clones buffer input until CR. Try the original sniffer's
  // stop method only if the first attempt did not produce a prompt.
  if (!sendObdCommandRaw("")) return false;
  start = millis();
  while ((uint32_t)(millis() - start) < 500)
  {
    if (obdRxHasPrompt()) return true;
    vTaskDelay(pdMS_TO_TICKS(5));
  }
  return obdRxHasPrompt();
}

// Restore the existing OBD parser settings. Do not change the CAN protocol
// or transmit header; the normal poll task already owns those settings.
// If restoration fails, the caller must not send live PID requests into
// an adapter still in monitor/raw/filter mode.
bool restoreAutoTailAdapter()
{
  bool filterOk = autoTailAtOk("ATCRA");
  if (!filterOk) filterOk = autoTailAtOk("ATAR");
  bool formatOk = autoTailAtOk("ATCAF1");
  bool spacesOk = autoTailAtOk("ATS0");
  bool headersOk = autoTailAtOk("ATH0");
  return filterOk && formatOk && spacesOk && headersOk;
}

// Core 0 only, called under the existing recursive OBD link guard.
void pollAutoTailBrightness()
{
  static uint32_t lastGeneration = 0;
  static uint32_t lastPollMs = 0;
  static uint32_t nextIntervalMs = 0;
  uint32_t generation;
  if (!getAutoBrightnessRequest(generation)) return;
  if (!bleConnected || !obdReady || !obdInitDone || !obdCharacteristic ||
      !obdWriteCharacteristic || obdLinkLost || demoMode || !isGaugeScreen() ||
      currentScreen == SCREEN_TPMS || tpmsDebugHeaderSet) return;

  if (lastGeneration != generation)
  {
    lastGeneration = generation;
    nextIntervalMs = 0;  // first read immediately after selecting AUTO
  }
  if ((uint32_t)(millis() - lastPollMs) < nextIntervalMs) return;
  nextIntervalMs = AUTO_TAIL_RETRY_MS;
  lastPollMs = millis();

  // Match the tester's sniffer configuration. Restrict the stream to 09A
  // instead of flooding the BLE link with every CAN frame. The parser
  // tolerates either DLC setting; unsupported optional AT commands are avoided.
  bool configured = autoTailAtOk("ATH1") && autoTailAtOk("ATS1") &&
                    autoTailAtOk("ATCAF0") && autoTailAtOk("ATCRA09A");
  bool monitorStarted = false;
  bool promptSeen = false;
  int state = -1;
  bool frameSeen = false;
  uint8_t data[8] = {};
  uint8_t lastData[8] = {};
  String pending;
  String diagnostic;
  pending.reserve(64);
  diagnostic.reserve(160);
  bool discardLine = false;

  if (configured)
  {
    clearObdRxBuffer();
    monitorStarted = sendObdCommandRaw("ATMA");
    uint32_t start = millis();
    while (monitorStarted && (uint32_t)(millis() - start) < AUTO_TAIL_MONITOR_MS)
    {
      uint32_t currentGeneration;
      if (!getAutoBrightnessRequest(currentGeneration) || currentGeneration != generation ||
          !bleClient || !bleClient->isConnected() || currentScreen == SCREEN_TPMS) break;
      vTaskDelay(pdMS_TO_TICKS(5));
      String chunk = obdRxTake();
      if (diagnostic.length() < 150)
        diagnostic += chunk.substring(0, 150 - diagnostic.length());
      for (unsigned int i = 0; i < chunk.length(); ++i)
      {
        char c = chunk[i];
        if (c == '\r' || c == '\n' || c == '>')
        {
          if (!discardLine && parseAutoTailFrame(pending.c_str(), data))
          {
            frameSeen = true;
            memcpy(lastData, data, sizeof(lastData));
            state = decodeAutoTailState(data[0]);
          }
          pending = "";
          discardLine = false;
          if (c == '>') promptSeen = true;
        }
        else if (!discardLine)
        {
          if (pending.length() < 64) pending += c;
          else { pending = ""; discardLine = true; }
        }
      }
      if (state >= 0 || promptSeen) break;
    }
  }

  bool stopped = !monitorStarted || stopAutoTailMonitor(promptSeen);
  bool restored = false;
  if (stopped)
  {
    clearObdRxBuffer();
    restored = restoreAutoTailAdapter();
  }
  lastPollMs = millis();  // interval measured after adapter is ready again

  if (!restored)
  {
    Serial.println("[AUTO DIM] Adapter restore failed; disconnecting to protect normal OBD polling");
    publishAutoTailState(generation, -1);
    obdLinkLost = true;  // existing core 1 disconnect path
    return;
  }

  if (frameSeen)
  {
    Serial.print("[AUTO DIM] 09A DATA=");
    printCanSniffBytes(lastData, 8);
    Serial.print(" TNS_STATE=0x");
    Serial.print((lastData[0] >> 4) & 0x0F, HEX);
    Serial.print(" TAILS=");
    Serial.print(state == 1 ? "ON" : state == 0 ? "OFF" : "UNKNOWN");
    Serial.print(" AUTO=");
    Serial.println(state == 1 ? "MEDIUM (150)" : "BRIGHT (255)");
    publishAutoTailState(generation, state);
    if (state >= 0) nextIntervalMs = AUTO_TAIL_POLL_MS;
  }
  else
  {
    Serial.print("[AUTO DIM] ");
    Serial.println(configured ? "No valid 09A frame within 750 ms" : "Monitor configuration rejected");
    if (diagnostic.length())
    {
      diagnostic.replace('\r', ' ');
      diagnostic.replace('\n', ' ');
      Serial.print("[AUTO DIM] RAW: ");
      Serial.println(diagnostic);
    }
    // Preserve the last known value for a short missed capture; the UI
    // fails bright once that sample is older than AUTO_TAIL_STALE_MS.
  }
}

// Core 0 task: owns live-data and TPMS polling once a link is up.
void obdPollTask(void *param)
{
  for (;;)
  {
    {
      ObdLinkGuard linkGuard;

      // TPMS debug manages its own CAN header.
      // Run it before normal polling so 7DF is restored immediately when leaving.
      pollCanSniff();      // Serial "sniff" command (debug), runs alone
      if (!obdLinkLost)
      {
        pollTpmsDebug();  // restores 7DF when leaving TPMS before AUTO runs
        pollAutoTailBrightness();
        if (!obdLinkLost)
        {
          pollFuelLevel();  // fuel screen: level every 10 s (header 0x720 and back)
          pollObdLiveData();
        }
      }
    }

    // Gives core 1 a window to take the link for connect/disconnect,
    // and lets core 0's idle task feed the watchdog.
    vTaskDelay(pdMS_TO_TICKS(5));
  }
}

void showBleMenu()
{
  clearLayer(contentLayer);

  int mode = getCurrentRingColor();
  uint32_t main = getRingMainColor(mode);
  uint32_t highlight = getRingHighlightColor(mode);
  uint32_t inner = getRingInnerColor(mode);

  createLabel(contentLayer, "BLE MENU", &Xolonium_pn4D32pt7b, highlight, 0, -150);

  if (bleMenuState == BLE_MENU_CONNECTING)
  {
    uint32_t statusColor = 0xFFAA00;
    if (bleConnectMessage == "CONNECTED") statusColor = 0x00FF80;
    else if (bleConnectMessage == "FAILED") statusColor = 0xFF0000;

    createLabel(contentLayer, bleConnectMessage.c_str(), &Xolonium_pn4D32pt7b, statusColor, 0, -40);
    if (bleConnectingName.length() > 0)
    {
      createLabel(contentLayer, bleConnectingName.c_str(), &Xolonium_pn4D18pt7b, 0xFFFFFF, 0, 10);
    }
    return;
  }

  if (bleMenuState == BLE_MENU_SELECT)
  {
    // One device at a time: PREV / CONNECT / NEXT, BACK below. Devices are
    // in scan order (most likely OBD adapter first, see scoreBleDevice).
    createLabel(contentLayer, "SELECT DEVICE", &Xolonium_pn4D24pt7b, 0xFFFFFF, 0, -110);

    const int circleSize = 68;
    const int labelOffsetY = 50;

    if (bleResultCount == 0)
    {
      createLabel(contentLayer, "NO DEVICES", &Xolonium_pn4D24pt7b, 0xFFAA00, 0, -20);
    }
    else
    {
      if (bleSelectIndex < 0 || bleSelectIndex >= bleResultCount)
      {
        bleSelectIndex = 0;
      }

      const BleCandidate &device = bleResults[bleSelectIndex];

      // Unnamed devices show their address instead.
      if (device.name == "UNKNOWN")
      {
        createLabel(contentLayer, device.address.c_str(), &Xolonium_pn4D18pt7b, 0xFFFFFF, 0, -72);
      }
      else
      {
        String name = shortenBleName(device.name, 16);
        createLabel(contentLayer, name.c_str(), &Xolonium_pn4D24pt7b, 0xFFFFFF, 0, -72);
      }

      // Position in the list and signal strength.
      char detailText[32];
      snprintf(detailText, sizeof(detailText), "%d / %d    %d dBm",
               bleSelectIndex + 1, bleResultCount, device.rssi);
      createLabel(contentLayer, detailText, &Xolonium_pn4D18pt7b, 0xAAAAAA, 0, -42);

      // PREV / NEXT are grey when there is only one device.
      const bool canStep = bleResultCount > 1;
      const uint32_t stepColor = canStep ? main : 0x444444;
      const uint32_t stepLabelColor = canStep ? main : 0x666666;

      createCircleButtonCustom(contentLayer, "P", "PREV", BLE_SELECT_PREV_X, BLE_SELECT_ROW_Y,
                               circleSize, labelOffsetY,
                               &Xolonium_pn4D24pt7b, &Xolonium_pn4D18pt7b,
                               stepColor, stepLabelColor, canStep ? 0xFFFFFF : 0x888888);
      createCircleButtonCustom(contentLayer, "C", "CONNECT", BLE_SELECT_CONNECT_X, BLE_SELECT_ROW_Y,
                               circleSize, labelOffsetY,
                               &Xolonium_pn4D24pt7b, &Xolonium_pn4D18pt7b,
                               highlight, highlight, 0xFFFFFF);
      createCircleButtonCustom(contentLayer, "N", "NEXT", BLE_SELECT_NEXT_X, BLE_SELECT_ROW_Y,
                               circleSize, labelOffsetY,
                               &Xolonium_pn4D24pt7b, &Xolonium_pn4D18pt7b,
                               stepColor, stepLabelColor, canStep ? 0xFFFFFF : 0x888888);
    }

    createCircleButtonCustom(contentLayer, "B", "BACK", BLE_SELECT_BACK_X, BLE_SELECT_BACK_Y,
                             circleSize, labelOffsetY,
                             &Xolonium_pn4D24pt7b, &Xolonium_pn4D18pt7b, inner, inner, 0xFFFFFF);
    return;
  }

  if (bleConnected && obdReady)
  {
    createLabel(contentLayer, "CONNECTED", &Xolonium_pn4D24pt7b, 0x00FF80, 0, -95);
  }
  else if (bleConnected)
  {
    createLabel(contentLayer, "CONNECTED", &Xolonium_pn4D24pt7b, 0x00FF80, 0, -95);
  }
  else
  {
    createLabel(contentLayer, bleStatusText.c_str(), &Xolonium_pn4D18pt7b, 0xFFAA00, 0, -95);
  }

  // Adapter name intentionally hidden on the main BLE menu.

  // 2x2 circular BLE menu
  createCircleMenuButton(contentLayer, "S", "SCAN",      150, 195, main,      main,      0xFFFFFF);
  createCircleMenuButton(contentLayer, "R", "RECONNECT", 316, 195, highlight, highlight, 0xFFFFFF);
  createCircleMenuButton(contentLayer, "F", "FORGET",    150, 315, 0xFF0000,  0xFF0000,  0xFFFFFF);
  createCircleMenuButton(contentLayer, "B", "BACK",      316, 315, inner,     inner,     0xFFFFFF);
}


void showShiftSettings()
{
  clearLayer(contentLayer);

  int mode = getCurrentRingColor();
  uint32_t main = getRingMainColor(mode);
  uint32_t highlight = getRingHighlightColor(mode);
  uint32_t inner = getRingInnerColor(mode);

  createLabel(contentLayer, "SHIFT SETUP", &Xolonium_pn4D24pt7b, highlight, 0, -135);

  bool editingShift = shiftEditField == SHIFT_EDIT_SHIFT;

  char shiftText[24];
  snprintf(shiftText, sizeof(shiftText), "SHIFT %d", shiftRpm);
  createLabel(contentLayer, shiftText, &Xolonium_pn4D24pt7b, editingShift ? 0xFFFFFF : 0x666666, 0, -95);

  char startText[24];
  snprintf(startText, sizeof(startText), "LIGHTS %d", shiftLightStartRpm);
  createLabel(contentLayer, startText, &Xolonium_pn4D24pt7b, editingShift ? 0x666666 : 0xFFFFFF, 0, -55);

  // Preview on the same 32-dot arc as the RPM screen:
  // all dots at the shift point, only the first pair at the lights-start point.
  drawShiftLights(editingShift ? shiftRpm : shiftLightStartRpm, true, SHIFT_ARC_WIDE);

  // Top row: LESS / NEXT (switch value) / MORE
  // Bottom row: SAVE / BACK, pulled in toward the center so they stay clear
  // of the lowest dots of the 270-degree arc.
  const int shiftCircleSize = 68;
  const int shiftLabelOffsetY = 50;

  createCircleButtonCustom(contentLayer, "-", "LESS", 120, 250, shiftCircleSize, shiftLabelOffsetY,
                           &Xolonium_pn4D24pt7b, &Xolonium_pn4D18pt7b, 0x777777, 0xAAAAAA, 0xFFFFFF);
  createCircleButtonCustom(contentLayer, "N", "NEXT", 233, 250, shiftCircleSize, shiftLabelOffsetY,
                           &Xolonium_pn4D24pt7b, &Xolonium_pn4D18pt7b, highlight, highlight, 0xFFFFFF);
  createCircleButtonCustom(contentLayer, "+", "MORE", 346, 250, shiftCircleSize, shiftLabelOffsetY,
                           &Xolonium_pn4D24pt7b, &Xolonium_pn4D18pt7b, main, main, 0xFFFFFF);
  createCircleButtonCustom(contentLayer, "S", "SAVE", 176, 355, shiftCircleSize, shiftLabelOffsetY,
                           &Xolonium_pn4D24pt7b, &Xolonium_pn4D18pt7b, 0x00FF80, 0x00FF80, 0xFFFFFF);
  createCircleButtonCustom(contentLayer, "B", "BACK", 290, 355, shiftCircleSize, shiftLabelOffsetY,
                           &Xolonium_pn4D24pt7b, &Xolonium_pn4D18pt7b, inner, inner, 0xFFFFFF);
}

// =====================================================
// Settings Screen
// =====================================================

void openSettings()
{
  bleMenuState = BLE_MENU_MAIN;
  currentScreen = SCREEN_SETTINGS;
  redrawUI();
}

// Settings page button centers (screen pixels). Rows 1-2 use the LEFT /
// CENTER / RIGHT columns; row 3 has two buttons centered under ROTATE.
const int SETTINGS_COL_LEFT_X       = 123;
const int SETTINGS_COL_CENTER_X     = 233;
const int SETTINGS_COL_RIGHT_X      = 343;
const int SETTINGS_ROW1_Y           = 125;
const int SETTINGS_ROW2_Y           = 235;
const int SETTINGS_ROW3_Y           = 345;
const int SETTINGS_ROW3_LEFT_X      = 178;   // center - 55
const int SETTINGS_ROW3_RIGHT_X     = 288;   // center + 55

void showSettings()
{
  clearLayer(contentLayer);

  // Neutral page: white title and white buttons, independent of the ring
  // color. Only BLE (blue = connected), DEMO and LATENCY (green = on) light up, so
  // their state reads at a glance. Grey is kept for a button that really is
  // unavailable (DEMO while a car is connected).
  const uint32_t BTN_WHITE    = 0xFFFFFF;
  const uint32_t BTN_DISABLED = 0x555555;

  // No ring on this page (see drawRings) and no connection status line (the
  // BLE button's color shows it), so the title sits higher and there is room
  // for a third row of buttons.
  createLabel(contentLayer, "SETTINGS", &Xolonium_pn4D32pt7b, 0xFFFFFF, 0, -175);

  // 3 rows, 110 px apart. Rows 1-2 are 3 wide with ROTATE at the screen
  // center; row 3 is a centered pair.
  //   Row 1: BLE     / SHIFT  / SCREENS
  //   Row 2: BATTERY / ROTATE / UNITS
  //   Row 3:   LATENCY / DEMO
  // Touch areas in handleTap use these centers (x - 44, y - 37, 88 x 92).
  const int circleSize = 68;
  const int labelOffsetY = 50;

  // BLE: blue when connected to the adapter, white when not.
  if (bleConnected)
  {
    createCircleButtonCustom(contentLayer, "B", "BLE", SETTINGS_COL_LEFT_X, SETTINGS_ROW1_Y,
                             circleSize, labelOffsetY,
                             &Xolonium_pn4D24pt7b, &Xolonium_pn4D18pt7b, 0x0080FF, 0x0080FF, 0xFFFFFF);
  }
  else 
  {
    createCircleButtonCustom(contentLayer, "B", "BLE", SETTINGS_COL_LEFT_X, SETTINGS_ROW1_Y,
                             circleSize, labelOffsetY,
                             &Xolonium_pn4D24pt7b, &Xolonium_pn4D18pt7b, BTN_WHITE, BTN_WHITE, 0xFFFFFF);
  }
  createCircleButtonCustom(contentLayer, "S", "SHIFT",   SETTINGS_COL_CENTER_X, SETTINGS_ROW1_Y,
                           circleSize, labelOffsetY,
                           &Xolonium_pn4D24pt7b, &Xolonium_pn4D18pt7b, BTN_WHITE, BTN_WHITE, 0xFFFFFF);
  createCircleButtonCustom(contentLayer, "G", "SCREENS", SETTINGS_COL_RIGHT_X,  SETTINGS_ROW1_Y,
                           circleSize, labelOffsetY,
                           &Xolonium_pn4D24pt7b, &Xolonium_pn4D18pt7b, BTN_WHITE, BTN_WHITE, 0xFFFFFF);
  createCircleButtonCustom(contentLayer, "R", "ROTATE",  SETTINGS_COL_CENTER_X, SETTINGS_ROW2_Y,
                           circleSize, labelOffsetY,
                           &Xolonium_pn4D24pt7b, &Xolonium_pn4D18pt7b, BTN_WHITE, BTN_WHITE, 0xFFFFFF);
  createCircleButtonCustom(contentLayer, "U", "UNITS",   SETTINGS_COL_RIGHT_X,  SETTINGS_ROW2_Y,
                           circleSize, labelOffsetY,
                           &Xolonium_pn4D24pt7b, &Xolonium_pn4D18pt7b, BTN_WHITE, BTN_WHITE, 0xFFFFFF);
  createCircleButtonCustom(contentLayer, "V", "BATTERY", SETTINGS_COL_LEFT_X, SETTINGS_ROW2_Y,
                           circleSize, labelOffsetY,
                           &Xolonium_pn4D24pt7b, &Xolonium_pn4D18pt7b, BTN_WHITE, BTN_WHITE, 0xFFFFFF);
  createCircleButtonCustom(contentLayer, "L", "LATENCY", SETTINGS_ROW3_LEFT_X, SETTINGS_ROW3_Y,
                           circleSize, labelOffsetY,
                           &Xolonium_pn4D24pt7b, &Xolonium_pn4D18pt7b,
                           showObdLatency ? 0x00FF80 : BTN_WHITE,
                           showObdLatency ? 0x00FF80 : BTN_WHITE, 0xFFFFFF);
                           
  // DEMO: green when demo mode is on, white when off. With a car connected
  // demo mode is not available, so the whole button is grey (disabled).
  if (demoMode)
  {
    createCircleButtonCustom(contentLayer, "8", "DEMO", SETTINGS_ROW3_RIGHT_X, SETTINGS_ROW3_Y,
                             circleSize, labelOffsetY,
                             &Xolonium_pn4D24pt7b, &Xolonium_pn4D18pt7b, 0x00FF80, 0x00FF80, 0xFFFFFF);
  }
  else
  {
    createCircleButtonCustom(contentLayer, "8", "DEMO", SETTINGS_ROW3_RIGHT_X, SETTINGS_ROW3_Y,
                             circleSize, labelOffsetY,
                             &Xolonium_pn4D24pt7b, &Xolonium_pn4D18pt7b,
                             bleConnected ? BTN_DISABLED : BTN_WHITE,
                             bleConnected ? BTN_DISABLED : BTN_WHITE,
                             bleConnected ? BTN_DISABLED : 0xFFFFFF);
  }
}

// =====================================================
// Battery Setup (Settings -> BATTERY: battery type)
// =====================================================

// Button centers (screen pixels): the three types in a row, BACK below.
// Touch areas in handleTap: x - 44, y - 37, 88 x 92.
const int BATTERY_SETUP_TYPE_X[BATTERY_TYPE_COUNT] = {120, 233, 346};
const int BATTERY_SETUP_ROW_Y  = 225;
const int BATTERY_SETUP_BACK_X = 233;
const int BATTERY_SETUP_BACK_Y = 330;

void showBatterySetup()
{
  clearLayer(contentLayer);

  int mode = getCurrentRingColor();
  uint32_t main = getRingMainColor(mode);
  uint32_t highlight = getRingHighlightColor(mode);

  const int type = validBatteryType();

  createLabel(contentLayer, "BATTERY TYPE", &Xolonium_pn4D24pt7b, highlight, 0, -135);
  createLabel(contentLayer, BATTERY_TYPE_NAMES[type], &Xolonium_pn4D32pt7b, 0xFFFFFF, 0, -95);

  // Resting voltage for a full gauge (4 bars), as a reminder.
  char fullText[24];
  snprintf(fullText, sizeof(fullText), "FULL AT %.1f V", BATTERY_BAR_VOLTS[type][3]);
  createLabel(contentLayer, fullText, &Xolonium_pn4D18pt7b, 0xAAAAAA, 0, -58);

  // The selected type is green; tapping another selects it (saved right away).
  const char *letters[BATTERY_TYPE_COUNT] = {"L", "A", "Li"};
  const int circleSize = 68;
  const int labelOffsetY = 50;

  for (int i = 0; i < BATTERY_TYPE_COUNT; i++)
  {
    bool selected = i == type;
    createCircleButtonCustom(contentLayer, letters[i], BATTERY_TYPE_NAMES[i],
                             BATTERY_SETUP_TYPE_X[i], BATTERY_SETUP_ROW_Y,
                             circleSize, labelOffsetY,
                             &Xolonium_pn4D24pt7b, &Xolonium_pn4D18pt7b,
                             selected ? 0x00FF80 : 0x777777,
                             selected ? 0x00FF80 : 0xAAAAAA,
                             0xFFFFFF);
  }

  createCircleButtonCustom(contentLayer, "B", "BACK", BATTERY_SETUP_BACK_X, BATTERY_SETUP_BACK_Y,
                           circleSize, labelOffsetY,
                           &Xolonium_pn4D24pt7b, &Xolonium_pn4D18pt7b, main, main, 0xFFFFFF);
}

// =====================================================
// Screens Setup (choose which gauges are in the rotation)
// =====================================================

const char *getUnitsItemName(int item)
{
  switch (item)
  {
    case UNITS_ITEM_SPEED:   return "SPEED";
    case UNITS_ITEM_TEMP:    return "TEMPERATURE";
    case UNITS_ITEM_FUEL:    return "FUEL ECONOMY";
    case UNITS_ITEM_TIRE:    return "TIRE PRESSURE";
    case UNITS_ITEM_AIRFLOW: return "AIRFLOW";
    case UNITS_ITEM_FUEL_LEVEL: return "FUEL LEVEL";
  }
  return "";
}

const char *getUnitsItemValue(int item)
{
  switch (item)
  {
    case UNITS_ITEM_SPEED:
      return speedUnitMode == SPEED_UNIT_KPH ? "KPH" : "MPH";
    case UNITS_ITEM_TEMP:
      return intakeAirUnitMode == TEMP_UNIT_C ? "\xC2\xB0" "C" : "\xC2\xB0" "F";
    case UNITS_ITEM_FUEL:
      return mpgUnitMode == MPG_UNIT_L_PER_100KM ? "L/100km" : "MPG";
    case UNITS_ITEM_TIRE:
      return tpmsUnitMode == TPMS_UNIT_KPA ? "kPa" :
             tpmsUnitMode == TPMS_UNIT_BAR ? "BAR" : "PSI";
    case UNITS_ITEM_AIRFLOW:
      return airflowUnitMode == AIRFLOW_UNIT_LPS ? "L/s" : "g/s";
    case UNITS_ITEM_FUEL_LEVEL:
      return fuelLevelUnitMode == FUEL_LEVEL_UNIT_L ? "LITERS" : "GALLONS";
  }
  return "";
}

// Switch the unit of one quantity and save it right away.
void cycleUnitsItem(int item)
{
  switch (item)
  {
    case UNITS_ITEM_SPEED:
      speedUnitMode = speedUnitMode == SPEED_UNIT_MPH ? SPEED_UNIT_KPH : SPEED_UNIT_MPH;
      saveSpeedSettings();
      break;

    case UNITS_ITEM_TEMP:
      // One setting for coolant and intake air.
      intakeAirUnitMode = intakeAirUnitMode == TEMP_UNIT_F ? TEMP_UNIT_C : TEMP_UNIT_F;
      coolantUnitMode = intakeAirUnitMode;
      saveIntakeAirUnitSettings();
      saveCoolantUnitSettings();
      break;

    case UNITS_ITEM_FUEL:
      mpgUnitMode = mpgUnitMode == MPG_UNIT_MPG ? MPG_UNIT_L_PER_100KM : MPG_UNIT_MPG;
      saveMpgUnitSettings();
      break;

    case UNITS_ITEM_TIRE:
      if (tpmsUnitMode == TPMS_UNIT_PSI)
      {
        tpmsUnitMode = TPMS_UNIT_KPA;
      }
      else if (tpmsUnitMode == TPMS_UNIT_KPA)
      {
        tpmsUnitMode = TPMS_UNIT_BAR;
      }
      else
      {
        tpmsUnitMode = TPMS_UNIT_PSI;
      }
      saveTpmsUnitSettings();
      break;

    case UNITS_ITEM_AIRFLOW:
      airflowUnitMode = airflowUnitMode == AIRFLOW_UNIT_GPS ? AIRFLOW_UNIT_LPS : AIRFLOW_UNIT_GPS;
      saveAirflowUnitSettings();
      break;

    case UNITS_ITEM_FUEL_LEVEL:
      fuelLevelUnitMode = fuelLevelUnitMode == FUEL_LEVEL_UNIT_GAL ? FUEL_LEVEL_UNIT_L : FUEL_LEVEL_UNIT_GAL;
      saveFuelLevelUnitSettings();
      break;
  }

  Serial.print("Units: ");
  Serial.print(getUnitsItemName(item));
  Serial.print(" = ");
  Serial.println(getUnitsItemValue(item));
}

// UNITS page button centers (screen pixels): CHANGE and BACK side by side
// in one low row, 114 px apart like the SCREENS columns, so the upper half
// is free for the large quantity name and unit.
const int UNITS_BTN_BACK_X   = 176;
const int UNITS_BTN_CHANGE_X = 290;
const int UNITS_BTN_Y        = 320;

void showUnitsSetup()
{
  clearLayer(contentLayer);

  int mode = getCurrentRingColor();
  uint32_t main = getRingMainColor(mode);
  uint32_t highlight = getRingHighlightColor(mode);

  // Quantity name one step up (24 -> 32), unit one step up (32 -> 48).
  // Longest name, TIRE PRESSURE, is about 310 px wide at 32, inside the
  // round screen at that height.
  createLabel(contentLayer, "UNITS", &Xolonium_pn4D48pt7b, highlight, 0, -145);
  createLabel(contentLayer, getUnitsItemName(unitsEditIndex), &Xolonium_pn4D32pt7b,
              0xFFFFFF, 0, -85);
  createLabel(contentLayer, getUnitsItemValue(unitsEditIndex), &Xolonium_pn4D48pt7b,
              highlight, 0, -20);

  // Swipe sideways to pick the unit (see handleSwipe).
  //   CHANGE / BACK
  // Touch areas in handleTap use these centers (x - 44, y - 37, 88 x 92).
  const int circleSize = 68;
  const int labelOffsetY = 50;

  createCircleButtonCustom(contentLayer, "B", "BACK", UNITS_BTN_BACK_X, UNITS_BTN_Y,
                           circleSize, labelOffsetY,
                           &Xolonium_pn4D24pt7b, &Xolonium_pn4D18pt7b, main, main, 0xFFFFFF);
  createCircleButtonCustom(contentLayer, "C", "CHANGE", UNITS_BTN_CHANGE_X, UNITS_BTN_Y,
                           circleSize, labelOffsetY,
                           &Xolonium_pn4D24pt7b, &Xolonium_pn4D18pt7b, 0x00FF80, 0x00FF80, 0xFFFFFF);
}

// SCREENS page button centers (screen pixels): three buttons on top, 110 px
// apart like the Settings columns, and BACK centered below.
const int SCREENS_BTN_LEFT_X   = 123;
const int SCREENS_BTN_RIGHT_X  = 343;
const int SCREENS_BTN_CENTER_X = 233;
const int SCREENS_BTN_TOP_Y    = 225;
const int SCREENS_BTN_BOTTOM_Y = 330;

void showScreensSetup()
{
  clearLayer(contentLayer);

  int mode = getCurrentRingColor();
  uint32_t main = getRingMainColor(mode);
  uint32_t highlight = getRingHighlightColor(mode);

  createLabel(contentLayer, "SCREENS", &Xolonium_pn4D24pt7b, highlight, 0, -135);

  bool shown = (hiddenScreensMask & (1UL << screensEditIndex)) == 0;

  createLabel(contentLayer, GAUGE_NAMES[screensEditIndex], &Xolonium_pn4D32pt7b,
              shown ? 0xFFFFFF : 0x777777, 0, -95);
  createLabel(contentLayer, shown ? "SHOWN" : "HIDDEN", &Xolonium_pn4D24pt7b,
              shown ? 0x00FF80 : 0x777777, 0, -58);

  // Swipe sideways to pick the gauge (see handleSwipe).
  //   SHOW-HIDE / RING / COLOR
  //          BACK
  // RING turns the gauge's ring on (green) or off (white), saved immediately.
  // COLOR opens the ring color page; grey and inactive while the ring is off.
  // The ring and button colors here follow that gauge (see ringColorScreenFor).
  // Touch areas in handleTap use these centers (x - 44, y - 37, 88 x 92).
  const int circleSize = 68;
  const int labelOffsetY = 50;

  if (shown)
  {
    createCircleButtonCustom(contentLayer, "H", "HIDE", SCREENS_BTN_LEFT_X, SCREENS_BTN_TOP_Y,
                             circleSize, labelOffsetY,
                             &Xolonium_pn4D24pt7b, &Xolonium_pn4D18pt7b, 0x777777, 0xAAAAAA, 0xFFFFFF);
  }
  else
  {
    createCircleButtonCustom(contentLayer, "S", "SHOW", SCREENS_BTN_LEFT_X, SCREENS_BTN_TOP_Y,
                             circleSize, labelOffsetY,
                             &Xolonium_pn4D24pt7b, &Xolonium_pn4D18pt7b, 0x00FF80, 0x00FF80, 0xFFFFFF);
  }

  bool ringOn = (ringOffMask & (1UL << screensEditIndex)) == 0;

  createCircleButtonCustom(contentLayer, "R", "RING", SCREENS_BTN_CENTER_X, SCREENS_BTN_TOP_Y,
                           circleSize, labelOffsetY,
                           &Xolonium_pn4D24pt7b, &Xolonium_pn4D18pt7b,
                           ringOn ? 0x00FF80 : 0xFFFFFF,
                           ringOn ? 0x00FF80 : 0xFFFFFF, 0xFFFFFF);

  createCircleButtonCustom(contentLayer, "C", "COLOR", SCREENS_BTN_RIGHT_X, SCREENS_BTN_TOP_Y,
                           circleSize, labelOffsetY,
                           &Xolonium_pn4D24pt7b, &Xolonium_pn4D18pt7b,
                           ringOn ? highlight : 0x555555,
                           ringOn ? highlight : 0x555555,
                           ringOn ? 0xFFFFFF : 0x555555);

  createCircleButtonCustom(contentLayer, "B", "BACK", SCREENS_BTN_CENTER_X, SCREENS_BTN_BOTTOM_Y,
                           circleSize, labelOffsetY,
                           &Xolonium_pn4D24pt7b, &Xolonium_pn4D18pt7b, main, main, 0xFFFFFF);
}

// =====================================================
// RING page (Settings -> SCREENS -> COLOR)
// =====================================================
//
// Ring color for the gauge picked on SCREENS (on/off is the SCREENS page's
// RING button; this page only opens while the ring is on):
//   PREV / NEXT      step through the 8 preset colors
//   slider           any hue (custom; the white marker shows where)
//   OK               saves, CANCEL restores the color it had when opened
// Changes preview live on the ring and are only saved on OK.
// Swipes are ignored here so dragging the slider can't change pages.
//
// Layout in screen pixels (center 233, 233):
//   PREV (150,195)   NEXT (316,195)
//   slider: 300 x 24 centered at y 275
//   CANCEL (176,345)   OK (290,345)

// Colors PREV / NEXT cycle through: every preset except OFF (the last one).
const int RING_PRESET_COLOR_COUNT = RING_COLOR_COUNT - 1;

const int RING_PAGE_ARROW_Y    = 195;
const int RING_PAGE_PREV_X     = 150;
const int RING_PAGE_NEXT_X     = 316;
const int RING_PAGE_CANCEL_X   = 176;
const int RING_PAGE_OK_X       = 290;
const int RING_PAGE_BOTTOM_Y   = 345;

const int RING_SLIDER_Y        = 275;   // center, screen pixels
const int RING_SLIDER_W        = 300;
const int RING_SLIDER_H        = 24;
const int RING_SLIDER_LEFT     = 233 - RING_SLIDER_W / 2;   // 83
const int RING_SLIDER_SEGMENTS = 30;    // 10 px each

// A drag must start in this band (a bit bigger than the slider itself).
const int RING_SLIDER_TOUCH_TOP    = 252;
const int RING_SLIDER_TOUCH_BOTTOM = 300;

int ringEditOriginalColor = RING_CYAN;
bool ringSliderDragging = false;
int ringSliderLastHue = -1;
unsigned long ringSliderLastDrawMs = 0;

// Live object on the RING page, moved while dragging instead of rebuilding
// the whole page. Reset to nullptr each time the page is drawn.
lv_obj_t *ringPageMarker = nullptr;

int ringPageEditedScreen()
{
  return GAUGE_ORDER[screensEditIndex];
}

int ringSliderHueFromX(int x)
{
  int hue = (x - RING_SLIDER_LEFT) * 360 / RING_SLIDER_W;
  if (hue < 0) hue = 0;
  if (hue > 359) hue = 359;
  return hue;
}

int ringSliderXFromHue(int hue)
{
  return RING_SLIDER_LEFT + hue * RING_SLIDER_W / 360;
}

bool isInRingSliderZone(int x, int y)
{
  return x >= RING_SLIDER_LEFT - 13 && x <= RING_SLIDER_LEFT + RING_SLIDER_W + 13 &&
         y >= RING_SLIDER_TOUCH_TOP && y <= RING_SLIDER_TOUCH_BOTTOM;
}

void createRingSliderMarker(int hue)
{
  // White bar standing out above and below the hue strip.
  ringPageMarker = createSolidRect(contentLayer, 6, RING_SLIDER_H + 16,
                                   ringSliderXFromHue(hue) - 233, RING_SLIDER_Y - 233,
                                   0xFFFFFF, LV_OPA_COVER, 3);
}

void openRingSetup()
{
  ringEditOriginalColor = getRingColorForScreen(ringPageEditedScreen());
  ringSliderDragging = false;
  ringSliderLastHue = -1;
  currentScreen = SCREEN_RING_SETUP;
  redrawUI();
}

void closeRingSetup(bool keep)
{
  if (keep)
  {
    saveRingSettings();
  }
  else
  {
    applyRingColorForScreen(ringPageEditedScreen(), ringEditOriginalColor);
  }

  ringSliderDragging = false;
  currentScreen = SCREEN_SCREENS_SETUP;
  redrawUI();
}

// PREV (-1) / NEXT (+1) through the 8 preset colors (OFF is the SCREENS
// page's RING button). From a custom color, NEXT goes to the first preset
// and PREV to the last.
void stepRingPreset(int direction)
{
  int screen = ringPageEditedScreen();
  int mode = getRingColorForScreen(screen);

  if (mode < 0 || mode >= RING_PRESET_COLOR_COUNT)   // custom, or none known
  {
    mode = direction > 0 ? 0 : RING_PRESET_COLOR_COUNT - 1;
  }
  else
  {
    mode = (mode + direction + RING_PRESET_COLOR_COUNT) % RING_PRESET_COLOR_COUNT;
  }

  applyRingColorForScreen(screen, mode);
  redrawUI();
}

// Slider drag: recolor only the ring and the marker, at most every 30 ms.
// force = always apply (touch down and release). The rest of the page is
// rebuilt on release.
void dragRingSlider(int x, bool force)
{
  int hue = ringSliderHueFromX(x);
  unsigned long now = millis();

  if (!force)
  {
    if (hue == ringSliderLastHue) return;
    if (now - ringSliderLastDrawMs < 30) return;
  }

  ringSliderLastHue = hue;
  ringSliderLastDrawMs = now;

  int mode = RING_CUSTOM_BASE + hue;
  applyRingColorForScreen(ringPageEditedScreen(), mode);

  drawRings();

  if (ringPageMarker == nullptr)
  {
    createRingSliderMarker(hue);
  }
  else
  {
    lv_obj_align(ringPageMarker, LV_ALIGN_CENTER, ringSliderXFromHue(hue) - 233, RING_SLIDER_Y - 233);
  }
}

void showRingSetup()
{
  clearLayer(contentLayer);
  ringPageMarker = nullptr;

  int mode = getCurrentRingColor();
  uint32_t main = getRingMainColor(mode);
  uint32_t highlight = getRingHighlightColor(mode);
  uint32_t inner = getRingInnerColor(mode);

  createLabel(contentLayer, "RING", &Xolonium_pn4D24pt7b, highlight, 0, -135);
  createLabel(contentLayer, GAUGE_NAMES[screensEditIndex], &Xolonium_pn4D32pt7b,
              0xFFFFFF, 0, -95);

  // PREV  NEXT
  const int arrowSize = 60;
  const int arrowLabelOffsetY = 44;

  createCircleButtonCustom(contentLayer, "P", "PREV", RING_PAGE_PREV_X, RING_PAGE_ARROW_Y,
                           arrowSize, arrowLabelOffsetY,
                           &Xolonium_pn4D24pt7b, &Xolonium_pn4D18pt7b, inner, inner, 0xFFFFFF);
  createCircleButtonCustom(contentLayer, "N", "NEXT", RING_PAGE_NEXT_X, RING_PAGE_ARROW_Y,
                           arrowSize, arrowLabelOffsetY,
                           &Xolonium_pn4D24pt7b, &Xolonium_pn4D18pt7b, highlight, highlight, 0xFFFFFF);

  // Hue strip: 30 segments of 10 px, red -> yellow -> green -> cyan -> blue
  // -> magenta, each colored by the hue at its center.
  const int segmentW = RING_SLIDER_W / RING_SLIDER_SEGMENTS;

  for (int i = 0; i < RING_SLIDER_SEGMENTS; i++)
  {
    int centerX = RING_SLIDER_LEFT + i * segmentW + segmentW / 2;
    uint32_t color = hueToRgb(ringSliderHueFromX(centerX));

    createSolidRect(contentLayer, segmentW, RING_SLIDER_H, centerX - 233, RING_SLIDER_Y - 233,
                    color, LV_OPA_COVER, 0);
  }

  // The marker shows where a custom color sits; presets have none.
  if (isCustomRing(mode))
  {
    createRingSliderMarker(customRingHue(mode));
  }

  // CANCEL / OK
  const int circleSize = 68;
  const int labelOffsetY = 50;

  createCircleButtonCustom(contentLayer, "X", "CANCEL", RING_PAGE_CANCEL_X, RING_PAGE_BOTTOM_Y,
                           circleSize, labelOffsetY,
                           &Xolonium_pn4D24pt7b, &Xolonium_pn4D18pt7b, 0x777777, 0xAAAAAA, 0xFFFFFF);
  createCircleButtonCustom(contentLayer, "O", "OK", RING_PAGE_OK_X, RING_PAGE_BOTTOM_Y,
                           circleSize, labelOffsetY,
                           &Xolonium_pn4D24pt7b, &Xolonium_pn4D18pt7b, main, main, 0xFFFFFF);
}

void saveScreenSettings()
{
  prefs.begin("blueline", false);
  prefs.putULong("hiddenScreens", hiddenScreensMask);
  prefs.putULong("ringOff", ringOffMask);
  prefs.end();
}

// =====================================================
// Draw Dispatcher
// =====================================================

void drawCurrentScreen()
{
  switch (currentScreen)
  {
    case SCREEN_ALL_IN_ONE:
      showAllInOneGauge();
      break;

    case SCREEN_RPM:
      showRpmGauge();
      break;

    case SCREEN_SPEED:
      showSpeedGauge();
      break;

    case SCREEN_COOLANT:
      showCoolantGauge();
      break;

    case SCREEN_THROTTLE:
      showThrottleGauge();
      break;

    case SCREEN_INTAKE_AIR:
      showIntakeAirGauge();
      break;

    case SCREEN_AIRFLOW:
      showAirflowGauge();
      break;

    case SCREEN_MPG:
      showMpgGauge();
      break;

    case SCREEN_TPMS:
      showTpmsGauge();
      break;

    case SCREEN_FUEL:
      showFuelGauge();
      break;

    case SCREEN_BLE_MENU:
      showBleMenu();
      break;

    case SCREEN_SHIFT_SETTINGS:
      showShiftSettings();
      break;

    case SCREEN_SETTINGS:
      showSettings();
      break;

    case SCREEN_SCREENS_SETUP:
      showScreensSetup();
      break;

    case SCREEN_RING_SETUP:
      showRingSetup();
      break;

    case SCREEN_UNITS_SETUP:
      showUnitsSetup();
      break;

    case SCREEN_BATTERY_SETUP:
      showBatterySetup();
      break;

    case SCREEN_BATTERY:
    default:
      showBatteryGauge();
      break;
  }

  drawObdLatencyLabel();
}

// Small OBD round-trip label (Settings -> LATENCY), bottom center of every
// gauge page. The 270-degree shift arc leaves the bottom open, and the
// lowest gauge content (battery icon, fuel amount, gauge icons) ends about
// 165 px below center, so +188 sits clear of it and inside the ring.
// It is redrawn with the page on every poll, so it follows the average.
void drawObdLatencyLabel()
{
  if (!showObdLatency || !isGaugeScreen() || demoMode ||
      !bleConnected || !obdReady || !obdInitDone)
  {
    return;
  }

  char text[16];
  uint32_t color;

  if (obdLatencyHasValue && !obdLatencyTimedOut)
  {
    snprintf(text, sizeof(text), "%lu ms", (unsigned long)((obdLatencyAvgX8 + 4) / 8));
    color = 0xAAAAAA;
  }
  else
  {
    snprintf(text, sizeof(text), "-- ms");
    color = 0x555555;
  }

  createLabel(contentLayer, text, &Xolonium_pn4D24pt7b, color, 0, 188);
}

void saveObdLatencySettings()
{
  prefs.begin("blueline", false);
  prefs.putBool("showLatency", showObdLatency);
  prefs.end();
}

void redrawUI()
{
  updateShiftAlert();

  if (shiftAlertApplies())
  {
    showShiftAlert();
    return;
  }

  shiftAlertDrawn = false;
  drawRings();
  drawCurrentScreen();
  lastLiveRedrawMs = millis();
}

// Redraw for new OBD data (loop(), core 1). Cheaper than redrawUI so a fast
// adapter can't keep the UI core busy redrawing and make touch sluggish:
//  - the rings don't change with the data, so only the content layer is
//    rebuilt (rebuilding the full-screen rings forces a full-screen render)
//  - at most one redraw per LIVE_REDRAW_MIN_MS; faster data just waits and
//    the next redraw shows the newest values
//  - no redraws while a finger is on the screen, so swipes stay responsive
//    and the new page draws as soon as the finger lifts
// The shift alert turning on or off is never delayed.
void redrawLiveData()
{
  updateShiftAlert();
  bool alertNow = shiftAlertApplies();
  bool alertChanged = alertNow != shiftAlertDrawn;

  if (!alertChanged)
  {
    if (touchActive || pendingTouchRelease)
    {
      return;   // obdLiveDataChanged stays set; redraw after release
    }

    if (millis() - lastLiveRedrawMs < LIVE_REDRAW_MIN_MS)
    {
      return;
    }
  }

  obdLiveDataChanged = false;

  // Data that arrived just as the user left the gauges: nothing to update.
  if (!isGaugeScreen())
  {
    return;
  }

  if (alertChanged)
  {
    redrawUI();   // alert on: white page; alert off: rings + page again
    return;
  }

  if (alertNow)
  {
    showShiftAlert();   // only redraws when the RPM value changed
  }
  else
  {
    drawCurrentScreen();
  }

  lastLiveRedrawMs = millis();
}

// =====================================================
// Navigation
// =====================================================

// =====================================================
// Swipe rotation
// =====================================================
//
// Shown gauges in GAUGE_ORDER, then Settings, then back to the start.
// Hidden gauges (Settings -> SCREENS) are skipped. Settings can't be hidden.

int gaugeOrderIndex(int screen)
{
  for (int i = 0; i < GAUGE_COUNT; i++)
  {
    if (GAUGE_ORDER[i] == screen) return i;
  }

  return -1;
}

bool isScreenShown(int screen)
{
  int i = gaugeOrderIndex(screen);
  return i < 0 || (hiddenScreensMask & (1UL << i)) == 0;
}

int firstShownScreen()
{
  for (int i = 0; i < GAUGE_COUNT; i++)
  {
    if ((hiddenScreensMask & (1UL << i)) == 0) return GAUGE_ORDER[i];
  }

  return SCREEN_SETTINGS;
}

// Next (+1) or previous (-1) screen in the rotation, skipping hidden gauges.
int stepRotation(int fromScreen, int direction)
{
  const int slots = GAUGE_COUNT + 1;   // last slot is Settings
  int pos = gaugeOrderIndex(fromScreen);

  if (pos < 0) pos = GAUGE_COUNT;      // Settings, or any non-gauge screen

  for (int k = 0; k < slots; k++)
  {
    pos = (pos + direction + slots) % slots;

    if (pos == GAUGE_COUNT) return SCREEN_SETTINGS;
    if ((hiddenScreensMask & (1UL << pos)) == 0) return GAUGE_ORDER[pos];
  }

  return SCREEN_SETTINGS;
}

void enterRotationScreen(int screen)
{
  currentScreen = screen;

  if (screen == SCREEN_ALL_IN_ONE)
  {
    allInOnePollStep = 0;
    allInOneIntakePollMs = 0;   // fetch intake air early on entry
  }
  if (screen == SCREEN_MPG) mpgPollStep = 0;

  lastGaugeScreen = currentScreen;
  lastObdPollTime = 0;
  redrawUI();
}

void nextGauge()
{
  enterRotationScreen(stepRotation(currentScreen, 1));
}

void previousGauge()
{
  enterRotationScreen(stepRotation(currentScreen, -1));
}

// =====================================================
// Shift RPM Adjust
// =====================================================

void adjustSelectedShiftRpm(int amount)
{
  if (shiftEditField == SHIFT_EDIT_SHIFT)
  {
    shiftRpm = constrain(shiftRpm + amount, SHIFT_RPM_MIN, SHIFT_RPM_MAX);

    // Keep the lights-start point below the shift point.
    if (shiftLightStartRpm > shiftRpm - SHIFT_START_GAP_MIN)
    {
      shiftLightStartRpm = max(SHIFT_START_RPM_MIN, shiftRpm - SHIFT_START_GAP_MIN);
    }
  }
  else
  {
    shiftLightStartRpm = constrain(shiftLightStartRpm + amount, SHIFT_START_RPM_MIN, shiftRpm - SHIFT_START_GAP_MIN);
  }

  redrawUI();
}

// =====================================================
// Preferences
// =====================================================

void loadSettings()
{
  prefs.begin("blueline", true);

  batteryRingColor = prefs.getInt("batteryRing", RING_CYAN);
  allInOneRingColor = prefs.getInt("allRing", RING_CYAN);
  rpmRingColor = prefs.getInt("rpmRing", RING_CYAN);
  speedRingColor = prefs.getInt("speedRing", RING_CYAN);
  coolantRingColor = prefs.getInt("coolantRing", RING_CYAN);
  throttleRingColor = prefs.getInt("throttleRing", RING_CYAN);
  intakeAirRingColor = prefs.getInt("intakeRing", RING_CYAN);
  airflowRingColor = prefs.getInt("airflowRing", RING_CYAN);
  mpgRingColor = prefs.getInt("mpgRing", RING_CYAN);
  tpmsRingColor = prefs.getInt("tpmsRing", RING_CYAN);
  fuelRingColor = prefs.getInt("fuelRing", RING_CYAN);
  speedUnitMode = prefs.getInt("speedUnit", SPEED_UNIT_MPH);
  mpgUnitMode = prefs.getInt("mpgUnit", MPG_UNIT_MPG);
  airflowUnitMode = prefs.getInt("airflowUnit", AIRFLOW_UNIT_GPS);
  coolantUnitMode = prefs.getInt("coolantUnit", TEMP_UNIT_F);
  intakeAirUnitMode = prefs.getInt("intakeUnit", TEMP_UNIT_F);
  tpmsUnitMode = prefs.getInt("tpmsUnit", TPMS_UNIT_PSI);
  fuelLevelUnitMode = prefs.getInt("fuelLvlUnit", FUEL_LEVEL_UNIT_GAL);
  batteryType = prefs.getInt("batteryType", BATTERY_TYPE_LEAD_ACID);
  brightnessMode = prefs.getInt("brightness", BRIGHTNESS_BRIGHT);
  displayRotationMode = prefs.getInt("displayRot", DISPLAY_ROTATION_NORMAL);
  connectedBleName = prefs.getString("bleName", "");
  connectedBleAddress = prefs.getString("bleAddr", "");
  mpgTripMiles = prefs.getFloat("mpgMiles", 0.0);
  mpgTripGallons = prefs.getFloat("mpgGallons", 0.0);
  hiddenScreensMask = prefs.getULong("hiddenScreens", 0);
  ringOffMask = prefs.getULong("ringOff", 0);
  showObdLatency = prefs.getBool("showLatency", false);

  prefs.end();

  if (mpgTripMiles < 0.0 || mpgTripMiles > 100000.0)
  {
    mpgTripMiles = 0.0;
  }

  if (mpgTripGallons < 0.0 || mpgTripGallons > 10000.0)
  {
    mpgTripGallons = 0.0;
  }

  lastMpgAverageUpdateTime = millis();
  lastMpgAverageSaveTime = millis();

  batteryRingColor = wrapRingColor(batteryRingColor);
  allInOneRingColor = wrapRingColor(allInOneRingColor);
  rpmRingColor = wrapRingColor(rpmRingColor);
  speedRingColor = wrapRingColor(speedRingColor);
  coolantRingColor = wrapRingColor(coolantRingColor);
  throttleRingColor = wrapRingColor(throttleRingColor);
  intakeAirRingColor = wrapRingColor(intakeAirRingColor);
  airflowRingColor = wrapRingColor(airflowRingColor);
  mpgRingColor = wrapRingColor(mpgRingColor);
  tpmsRingColor = wrapRingColor(tpmsRingColor);
  fuelRingColor = wrapRingColor(fuelRingColor);

  // Older settings stored "ring off" as the color itself. Move it to
  // ringOffMask and give the ring a color to come back with.
  bool ringOffMigrated = false;
  for (int i = 0; i < GAUGE_COUNT; i++)
  {
    if ((ringOffMask & (1UL << i)) == 0 && getRingColorForScreen(GAUGE_ORDER[i]) == RING_OFF)
    {
      ringOffMask |= (1UL << i);
      applyRingColorForScreen(GAUGE_ORDER[i], RING_CYAN);
      ringOffMigrated = true;
    }
  }

  if (ringOffMigrated)
  {
    saveRingSettings();
    saveScreenSettings();
  }

  if (fuelLevelUnitMode != FUEL_LEVEL_UNIT_GAL && fuelLevelUnitMode != FUEL_LEVEL_UNIT_L)
  {
    fuelLevelUnitMode = FUEL_LEVEL_UNIT_GAL;
  }

  if (batteryType < 0 || batteryType >= BATTERY_TYPE_COUNT)
  {
    batteryType = BATTERY_TYPE_LEAD_ACID;
  }

  if (tpmsUnitMode != TPMS_UNIT_PSI &&
      tpmsUnitMode != TPMS_UNIT_KPA &&
      tpmsUnitMode != TPMS_UNIT_BAR)
  {
    tpmsUnitMode = TPMS_UNIT_PSI;
  }

  if (speedUnitMode != SPEED_UNIT_MPH && speedUnitMode != SPEED_UNIT_KPH)
  {
    speedUnitMode = SPEED_UNIT_MPH;
  }

  if (mpgUnitMode != MPG_UNIT_MPG && mpgUnitMode != MPG_UNIT_L_PER_100KM)
  {
    mpgUnitMode = MPG_UNIT_MPG;
  }

  if (airflowUnitMode != AIRFLOW_UNIT_GPS && airflowUnitMode != AIRFLOW_UNIT_LPS)
  {
    airflowUnitMode = AIRFLOW_UNIT_GPS;
  }

  if (coolantUnitMode != TEMP_UNIT_F && coolantUnitMode != TEMP_UNIT_C)
  {
    coolantUnitMode = TEMP_UNIT_F;
  }

  if (intakeAirUnitMode != TEMP_UNIT_F && intakeAirUnitMode != TEMP_UNIT_C)
  {
    intakeAirUnitMode = TEMP_UNIT_F;
  }

  // Temperature is one setting on the UNITS page; older builds saved two.
  coolantUnitMode = intakeAirUnitMode;

  if (brightnessMode < BRIGHTNESS_MEDIUM || brightnessMode > BRIGHTNESS_AUTO)
  {
    brightnessMode = BRIGHTNESS_BRIGHT;  // includes saved v155 DIM
  }
  resetAutoBrightnessState(brightnessMode == BRIGHTNESS_AUTO);

  if (displayRotationMode != DISPLAY_ROTATION_NORMAL &&
      displayRotationMode != DISPLAY_ROTATION_INVERTED)
  {
    displayRotationMode = DISPLAY_ROTATION_NORMAL;
  }

  if (connectedBleAddress.length() > 0)
  {
    bleStatusText = "SAVED DEVICE";
  }

  loadShiftLightSettings();
}

void saveRingSettings()
{
  prefs.begin("blueline", false);

  prefs.putInt("batteryRing", batteryRingColor);
  prefs.putInt("allRing", allInOneRingColor);
  prefs.putInt("rpmRing", rpmRingColor);
  prefs.putInt("speedRing", speedRingColor);
  prefs.putInt("coolantRing", coolantRingColor);
  prefs.putInt("throttleRing", throttleRingColor);
  prefs.putInt("intakeRing", intakeAirRingColor);
  prefs.putInt("airflowRing", airflowRingColor);
  prefs.putInt("mpgRing", mpgRingColor);
  prefs.putInt("tpmsRing", tpmsRingColor);
  prefs.putInt("fuelRing", fuelRingColor);

  prefs.end();
}

void saveSpeedSettings()
{
  prefs.begin("blueline", false);
  prefs.putInt("speedUnit", speedUnitMode);
  prefs.end();
}

void saveMpgUnitSettings()
{
  prefs.begin("blueline", false);
  prefs.putInt("mpgUnit", mpgUnitMode);
  prefs.end();
}

void saveAirflowUnitSettings()
{
  prefs.begin("blueline", false);
  prefs.putInt("airflowUnit", airflowUnitMode);
  prefs.end();
}

void saveCoolantUnitSettings()
{
  prefs.begin("blueline", false);
  prefs.putInt("coolantUnit", coolantUnitMode);
  prefs.end();
}

void saveIntakeAirUnitSettings()
{
  prefs.begin("blueline", false);
  prefs.putInt("intakeUnit", intakeAirUnitMode);
  prefs.end();
}

void saveTpmsUnitSettings()
{
  prefs.begin("blueline", false);
  prefs.putInt("tpmsUnit", tpmsUnitMode);
  prefs.end();
}

void saveFuelLevelUnitSettings()
{
  prefs.begin("blueline", false);
  prefs.putInt("fuelLvlUnit", fuelLevelUnitMode);
  prefs.end();
}

void saveBatteryTypeSettings()
{
  prefs.begin("blueline", false);
  prefs.putInt("batteryType", batteryType);
  prefs.end();
}

void saveMpgAverageSettings()
{
  prefs.begin("blueline", false);
  prefs.putFloat("mpgMiles", mpgTripMiles);
  prefs.putFloat("mpgGallons", mpgTripGallons);
  prefs.end();
}

void loadShiftLightSettings()
{
  prefs.begin("blueline", true);

  // Older firmware stored ten per-step values ("shift0".."shift9");
  // its last step was the shift point, so use it as the default.
  int legacyShift = prefs.getInt("shift9", 7500);
  shiftRpm = prefs.getInt("shiftRpm", legacyShift);
  shiftLightStartRpm = prefs.getInt("shiftStart", 4500);

  prefs.end();

  shiftRpm = constrain(shiftRpm, SHIFT_RPM_MIN, SHIFT_RPM_MAX);
  shiftLightStartRpm = constrain(shiftLightStartRpm, SHIFT_START_RPM_MIN, shiftRpm - SHIFT_START_GAP_MIN);
}

void saveShiftLightSettings()
{
  prefs.begin("blueline", false);
  prefs.putInt("shiftRpm", shiftRpm);
  prefs.putInt("shiftStart", shiftLightStartRpm);
  prefs.end();
}

// =====================================================
// Touch
// =====================================================

void setupTouch()
{
  pinMode(TP_INT, INPUT);

  touch.setPins(TP_RESET, TP_INT);

  if (!touch.begin(Wire, CST92XX_SLAVE_ADDRESS, IIC_SDA, IIC_SCL))
  {
    Serial.println("Touch begin failed");
    touchReady = false;
  }
  else
  {
    touchReady = true;

    Serial.print("Touch ready: ");
    Serial.println(touch.getModelName());

    touch.setResolution(LCD_WIDTH, LCD_HEIGHT);
    touch.setTargetResolution(LCD_WIDTH, LCD_HEIGHT);
  }
}

bool readTouchPoint(int &x, int &y)
{
  if (!touchReady)
  {
    return false;
  }

  const TouchPoints &points = touch.getTouchPoints();

  if (!points.hasPoints())
  {
    return false;
  }

  const TouchPoint &p = points.getPoint(0);

  int rawX = p.x;
  int rawY = p.y;

  if (TOUCH_SWAP_XY)
  {
    int temp = rawX;
    rawX = rawY;
    rawY = temp;
  }

  if (TOUCH_FLIP_X)
  {
    rawX = LCD_WIDTH - rawX;
  }

  if (TOUCH_FLIP_Y)
  {
    rawY = LCD_HEIGHT - rawY;
  }

  // Keep touch aligned with the display when mounted upside-down.
  if (displayRotationMode == DISPLAY_ROTATION_INVERTED)
  {
    rawX = (LCD_WIDTH - 1) - rawX;
    rawY = (LCD_HEIGHT - 1) - rawY;
  }

  x = rawX;
  y = rawY;

  return true;
}

// =====================================================
// Long Press Target System
// =====================================================

int getLongPressTargetFromStart(int x, int y)
{
  // Units moved to Settings -> UNITS. The only long-press left is the MPG reset.
  if (currentScreen == SCREEN_MPG)
  {
    // Long-press the main/average value area to reset the saved MPG trip average.
    if (isInRect(x, y, 80, 145, 306, 145))
    {
      Serial.println("Long press target = MPG RESET");
      return LONG_TARGET_MPG_RESET;
    }
  }

  Serial.println("Long press target = NONE");
  return LONG_TARGET_NONE;
}

void triggerLongPressTarget()
{
  if (longPressTarget == LONG_TARGET_MPG_RESET)
  {
    Serial.println("MPG average reset long press triggered");
    resetAverageMpg();
    return;
  }

  Serial.println("No long press target to trigger");
}

// =====================================================
// Repeat Hold for Shift + / -
// =====================================================

void handleRepeatButtonHold()
{
  if (!touchActive)
  {
    repeatButtonActive = false;
    repeatButtonType = REPEAT_NONE;
    return;
  }

  if (currentScreen != SCREEN_SHIFT_SETTINGS)
  {
    repeatButtonActive = false;
    repeatButtonType = REPEAT_NONE;
    return;
  }

  if (repeatButtonType == REPEAT_NONE)
  {
    return;
  }

  unsigned long now = millis();

  if (!repeatButtonActive)
  {
    if (now - touchStartTime >= REPEAT_BUTTON_DELAY)
    {
      repeatButtonActive = true;
      repeatButtonLastTime = now;

      if (repeatButtonType == REPEAT_MINUS)
      {
        Serial.println("Hold minus: -250");
        adjustSelectedShiftRpm(-SHIFT_RPM_HOLD_STEP);
      }
      else if (repeatButtonType == REPEAT_PLUS)
      {
        Serial.println("Hold plus: +250");
        adjustSelectedShiftRpm(SHIFT_RPM_HOLD_STEP);
      }
    }

    return;
  }

  if (now - repeatButtonLastTime >= REPEAT_BUTTON_INTERVAL)
  {
    repeatButtonLastTime = now;

    if (repeatButtonType == REPEAT_MINUS)
    {
      Serial.println("Repeat minus: -250");
      adjustSelectedShiftRpm(-SHIFT_RPM_HOLD_STEP);
    }
    else if (repeatButtonType == REPEAT_PLUS)
    {
      Serial.println("Repeat plus: +250");
      adjustSelectedShiftRpm(SHIFT_RPM_HOLD_STEP);
    }
  }
}

// =====================================================
// Tap / Swipe / Touch
// =====================================================

void handleTap(int x, int y)
{
  Serial.print("Tap x=");
  Serial.print(x);
  Serial.print(" y=");
  Serial.println(y);

  if (isGaugeScreen())
  {
    if (checkDoubleTap(x, y))
    {
      cycleBrightness();
      return;
    }
  }

  if (currentScreen == SCREEN_BLE_MENU)
  {
    if (bleMenuState == BLE_MENU_CONNECTING) return;

    if (bleMenuState == BLE_MENU_SELECT)
    {
      const int rowRectY = BLE_SELECT_ROW_Y - 37;

      if (bleResultCount > 0)
      {
        // PREV (wraps to the last device)
        if (isInRect(x, y, BLE_SELECT_PREV_X - 44, rowRectY, 88, 92))
        {
          if (bleResultCount > 1)
          {
            bleSelectIndex = (bleSelectIndex + bleResultCount - 1) % bleResultCount;
            redrawUI();
          }
          return;
        }

        // CONNECT to the device shown
        if (isInRect(x, y, BLE_SELECT_CONNECT_X - 44, rowRectY, 88, 92))
        {
          if (bleSelectIndex >= 0 && bleSelectIndex < bleResultCount)
          {
            connectToBleResult(bleSelectIndex);
          }
          return;
        }

        // NEXT (wraps to the first device)
        if (isInRect(x, y, BLE_SELECT_NEXT_X - 44, rowRectY, 88, 92))
        {
          if (bleResultCount > 1)
          {
            bleSelectIndex = (bleSelectIndex + 1) % bleResultCount;
            redrawUI();
          }
          return;
        }
      }

      // BACK
      if (isInRect(x, y, BLE_SELECT_BACK_X - 44, BLE_SELECT_BACK_Y - 37, 88, 92))
      {
        bleMenuState = BLE_MENU_MAIN;
        bleStatusText = bleConnected ? "CONNECTED" : "READY";
        redrawUI();
        return;
      }

      return;
    }

    // 2x2 circular BLE menu tap zones.
    // The hitboxes include each circle and its label below it.
    if (isInRect(x, y, 104, 157, 92, 108))
    {
      scanBleDevices();
      return;
    }

    if (isInRect(x, y, 270, 157, 92, 108))
    {
      connectToSavedBle();
      return;
    }

    if (isInRect(x, y, 104, 277, 92, 108))
    {
      // FORGET only makes sense if there is a saved BLE device.
      // If nothing is saved, show the same style message as RECONNECT.
      if (connectedBleAddress.length() == 0)
      {
        bleConnectingName = "SCAN FIRST";
        bleConnectMessage = "NO SAVED DEVICE";
        bleMenuState = BLE_MENU_CONNECTING;
        redrawUI();
        forceLvglRefresh();
        delay(1200);

        bleMenuState = BLE_MENU_MAIN;
        bleStatusText = "SCAN FIRST";
        redrawUI();
        return;
      }

      prefs.begin("blueline", false);
      prefs.remove("bleName");
      prefs.remove("bleAddr");
      prefs.end();

      disconnectBle();
      bleResultCount = 0;
      bleMenuState = BLE_MENU_MAIN;

      // After forgetting the saved device, return the main BLE status
      // to the normal connected/disconnected state instead of leaving
      // a temporary DEVICE REMOVED message on the menu.
      bleStatusText = bleConnected ? "CONNECTED" : "DISCONNECTED";

      redrawUI();
      return;
    }

    if (isInRect(x, y, 270, 277, 92, 108))
    {
      openSettings();
      return;
    }
  }

  if (currentScreen == SCREEN_SETTINGS)
  {
    // 3 rows (see showSettings). Touch areas are 88 x 92 around each center.
    //   Row 1: BLE   / SHIFT  / SCREENS
    //   Row 2: BATTERY / ROTATE / UNITS
    //   Row 3:   LATENCY / DEMO
    const int row1RectY = SETTINGS_ROW1_Y - 37;
    const int row2RectY = SETTINGS_ROW2_Y - 37;
    const int row3RectY = SETTINGS_ROW3_Y - 37;

    // BLE
    if (isInRect(x, y, SETTINGS_COL_LEFT_X - 44, row1RectY, 88, 92))
    {
      openBleMenu();
      return;
    }

    // SHIFT
    if (isInRect(x, y, SETTINGS_COL_CENTER_X - 44, row1RectY, 88, 92))
    {
      loadShiftLightSettings();
      shiftEditField = SHIFT_EDIT_SHIFT;
      currentScreen = SCREEN_SHIFT_SETTINGS;
      redrawUI();
      return;
    }

    // SCREENS
    if (isInRect(x, y, SETTINGS_COL_RIGHT_X - 44, row1RectY, 88, 92))
    {
      screensEditIndex = 0;
      currentScreen = SCREEN_SCREENS_SETUP;
      redrawUI();
      return;
    }

    // ROTATE (same as holding BOOT + PWR)
    if (isInRect(x, y, SETTINGS_COL_CENTER_X - 44, row2RectY, 88, 92))
    {
      toggleDisplayRotation();
      return;
    }

    // UNITS
    if (isInRect(x, y, SETTINGS_COL_RIGHT_X - 44, row2RectY, 88, 92))
    {
      unitsEditIndex = 0;
      currentScreen = SCREEN_UNITS_SETUP;
      redrawUI();
      return;
    }

    // BATTERY (battery type)
    if (isInRect(x, y, SETTINGS_COL_LEFT_X - 44, row2RectY, 88, 92))
    {
      currentScreen = SCREEN_BATTERY_SETUP;
      redrawUI();
      return;
    }

    // DEMO (only without a car connection)
    if (isInRect(x, y, SETTINGS_ROW3_RIGHT_X - 44, row3RectY, 88, 92))
    {
      if (!bleConnected)
      {
        setDemoMode(!demoMode);
      }
      redrawUI();
      return;
    }

    // LATENCY (global on/off, saved immediately)
    if (isInRect(x, y, SETTINGS_ROW3_LEFT_X - 44, row3RectY, 88, 92))
    {
      showObdLatency = !showObdLatency;
      saveObdLatencySettings();
      Serial.println(showObdLatency ? "Latency label ON" : "Latency label OFF");
      redrawUI();
      return;
    }

    return;
  }

  if (currentScreen == SCREEN_BATTERY_SETUP)
  {
    const int rowRectY = BATTERY_SETUP_ROW_Y - 37;

    // Battery type buttons (saved immediately)
    for (int i = 0; i < BATTERY_TYPE_COUNT; i++)
    {
      if (isInRect(x, y, BATTERY_SETUP_TYPE_X[i] - 44, rowRectY, 88, 92))
      {
        if (batteryType != i)
        {
          batteryType = i;
          saveBatteryTypeSettings();
          Serial.print("Battery type: ");
          Serial.println(BATTERY_TYPE_NAMES[i]);
        }
        redrawUI();
        return;
      }
    }

    // BACK
    if (isInRect(x, y, BATTERY_SETUP_BACK_X - 44, BATTERY_SETUP_BACK_Y - 37, 88, 92))
    {
      openSettings();
      return;
    }

    return;
  }

  if (currentScreen == SCREEN_UNITS_SETUP)
  {
    // Item selection is a sideways swipe (handleSwipe).

    // CHANGE (saved immediately)
    if (isInRect(x, y, UNITS_BTN_CHANGE_X - 44, UNITS_BTN_Y - 37, 88, 92))
    {
      cycleUnitsItem(unitsEditIndex);
      redrawUI();
      return;
    }

    // BACK
    if (isInRect(x, y, UNITS_BTN_BACK_X - 44, UNITS_BTN_Y - 37, 88, 92))
    {
      openSettings();
      return;
    }

    return;
  }

  if (currentScreen == SCREEN_SCREENS_SETUP)
  {
    // Gauge selection is a sideways swipe (handleSwipe). Touch areas are
    // 88 x 92 around each button center, like the other Settings pages.
    const int topRectY    = SCREENS_BTN_TOP_Y - 37;
    const int bottomRectY = SCREENS_BTN_BOTTOM_Y - 37;

    // SHOW / HIDE (saved immediately)
    if (isInRect(x, y, SCREENS_BTN_LEFT_X - 44, topRectY, 88, 92))
    {
      hiddenScreensMask ^= (1UL << screensEditIndex);
      saveScreenSettings();
      redrawUI();
      return;
    }

    // RING on / off (saved immediately)
    if (isInRect(x, y, SCREENS_BTN_CENTER_X - 44, topRectY, 88, 92))
    {
      ringOffMask ^= (1UL << screensEditIndex);
      saveScreenSettings();
      redrawUI();
      return;
    }

    // COLOR: ring color page for the gauge being edited (only while the ring is on)
    if (isInRect(x, y, SCREENS_BTN_RIGHT_X - 44, topRectY, 88, 92))
    {
      if ((ringOffMask & (1UL << screensEditIndex)) == 0)
      {
        openRingSetup();
      }
      return;
    }

    // BACK (centered in the bottom row)
    if (isInRect(x, y, SCREENS_BTN_CENTER_X - 44, bottomRectY, 88, 92))
    {
      openSettings();
      return;
    }

    return;
  }

  if (currentScreen == SCREEN_RING_SETUP)
  {
    // The slider is handled while the finger is down (handleTouch); these
    // are the buttons. PREV / NEXT areas end at y 250, above the slider band.
    const int arrowRectY  = RING_PAGE_ARROW_Y - 37;
    const int bottomRectY = RING_PAGE_BOTTOM_Y - 37;

    if (isInRect(x, y, RING_PAGE_PREV_X - 44, arrowRectY, 88, 92))
    {
      stepRingPreset(-1);
      return;
    }

    if (isInRect(x, y, RING_PAGE_NEXT_X - 44, arrowRectY, 88, 92))
    {
      stepRingPreset(1);
      return;
    }

    if (isInRect(x, y, RING_PAGE_CANCEL_X - 44, bottomRectY, 88, 92))
    {
      closeRingSetup(false);
      return;
    }

    if (isInRect(x, y, RING_PAGE_OK_X - 44, bottomRectY, 88, 92))
    {
      closeRingSetup(true);
      return;
    }

    return;
  }

  if (currentScreen == SCREEN_SHIFT_SETTINGS)
  {
    // Top-left: LESS
    if (isInRect(x, y, 76, 188, 88, 92))
    {
      adjustSelectedShiftRpm(-SHIFT_RPM_STEP);
      return;
    }

    // Top-center: NEXT switches between the shift point and the lights-start point
    if (isInRect(x, y, 189, 188, 88, 92))
    {
      shiftEditField = shiftEditField == SHIFT_EDIT_SHIFT ? SHIFT_EDIT_START : SHIFT_EDIT_SHIFT;
      redrawUI();
      return;
    }

    // Top-right: MORE
    if (isInRect(x, y, 302, 188, 88, 92))
    {
      adjustSelectedShiftRpm(SHIFT_RPM_STEP);
      return;
    }

    // Bottom row, left of center: SAVE
    if (isInRect(x, y, 132, 293, 88, 92))
    {
      saveShiftLightSettings();
      openSettings();
      return;
    }

    // Bottom row, right of center: BACK (discard changes)
    if (isInRect(x, y, 246, 293, 88, 92))
    {
      loadShiftLightSettings();
      openSettings();
      return;
    }
  }
}

void handleSwipe(int dx, int dy, unsigned long duration)
{
  if (duration > SWIPE_MAX_TIME)
  {
    return;
  }

  if (abs(dx) < SWIPE_MIN_DISTANCE && abs(dy) < SWIPE_MIN_DISTANCE)
  {
    return;
  }

  // RING page: swipes do nothing, so dragging the slider can't change pages.
  if (currentScreen == SCREEN_RING_SETUP)
  {
    return;
  }

  if (abs(dx) > abs(dy))
  {
    // SCREENS page: a sideways swipe picks the gauge being edited, in the
    // same direction as the gauge pages (right to left = next, left to
    // right = previous), so both walk GAUGE_ORDER the same way.
    // BACK leaves the page.
    if (currentScreen == SCREEN_SCREENS_SETUP)
    {
      if (dx < 0)
      {
        screensEditIndex = (screensEditIndex + 1) % GAUGE_COUNT;
      }
      else
      {
        screensEditIndex = (screensEditIndex + GAUGE_COUNT - 1) % GAUGE_COUNT;
      }

      redrawUI();
      return;
    }

    // UNITS page: a sideways swipe picks the quantity being edited, same
    // direction as SCREENS (right to left = next). BACK leaves the page.
    if (currentScreen == SCREEN_UNITS_SETUP)
    {
      if (dx < 0)
      {
        unitsEditIndex = (unitsEditIndex + 1) % UNITS_ITEM_COUNT;
      }
      else
      {
        unitsEditIndex = (unitsEditIndex + UNITS_ITEM_COUNT - 1) % UNITS_ITEM_COUNT;
      }

      redrawUI();
      return;
    }

    // Other Settings sub-pages: a sideways swipe goes back to Settings.
    // Shift setup discards unsaved changes, like its BACK button.
    if (currentScreen == SCREEN_BATTERY_SETUP ||
        currentScreen == SCREEN_SHIFT_SETTINGS ||
        (currentScreen == SCREEN_BLE_MENU && bleMenuState == BLE_MENU_MAIN))
    {
      if (currentScreen == SCREEN_SHIFT_SETTINGS)
      {
        loadShiftLightSettings();
      }

      openSettings();
      return;
    }

    if (currentScreen == SCREEN_BATTERY ||
        currentScreen == SCREEN_ALL_IN_ONE ||
        currentScreen == SCREEN_RPM ||
        currentScreen == SCREEN_SPEED ||
        currentScreen == SCREEN_COOLANT ||
        currentScreen == SCREEN_THROTTLE ||
        currentScreen == SCREEN_INTAKE_AIR ||
        currentScreen == SCREEN_AIRFLOW ||
        currentScreen == SCREEN_MPG ||
        currentScreen == SCREEN_TPMS ||
        currentScreen == SCREEN_FUEL ||
        currentScreen == SCREEN_SETTINGS)
    {
      if (dx < 0)
      {
        nextGauge();
      }
      else
      {
        previousGauge();
      }
    }

    return;
  }

  // Up/down swipes do nothing, so a stray swipe while driving can't change
  // anything. Ring colors are set in Settings -> SCREENS -> RING.
}

void handleTouch()
{
  int x;
  int y;

  bool hasPoint = readTouchPoint(x, y);
  unsigned long now = millis();

  if (hasPoint)
  {
    lastUserTouchActivityTime = now;
    lastTouchSeenTime = now;
    pendingTouchRelease = false;

    if (!touchActive)
    {
      touchActive = true;
      longPressTriggered = false;

      touchStartX = x;
      touchStartY = y;
      touchLastX = x;
      touchLastY = y;
      touchStartTime = now;

      longPressTarget = getLongPressTargetFromStart(touchStartX, touchStartY);

      repeatButtonActive = false;
      repeatButtonType = REPEAT_NONE;
      repeatButtonLastTime = now;

      if (currentScreen == SCREEN_SHIFT_SETTINGS)
      {
        if (isInRect(touchStartX, touchStartY, 76, 188, 88, 92))
        {
          repeatButtonType = REPEAT_MINUS;
          Serial.println("Repeat target = MINUS");
        }
        else if (isInRect(touchStartX, touchStartY, 302, 188, 88, 92))
        {
          repeatButtonType = REPEAT_PLUS;
          Serial.println("Repeat target = PLUS");
        }
      }

      // RING page: a touch that starts on the slider drags it.
      if (currentScreen == SCREEN_RING_SETUP && isInRingSliderZone(touchStartX, touchStartY))
      {
        ringSliderDragging = true;
        dragRingSlider(touchStartX, true);
      }

      Serial.print("Touch start x=");
      Serial.print(touchStartX);
      Serial.print(" y=");
      Serial.println(touchStartY);
    }
    else
    {
      touchLastX = x;
      touchLastY = y;

      if (ringSliderDragging)
      {
        dragRingSlider(touchLastX, false);
      }
    }

    unsigned long heldTime = now - touchStartTime;

    int moveX = abs(touchLastX - touchStartX);
    int moveY = abs(touchLastY - touchStartY);

    bool fingerStayedClose = moveX <= LONG_PRESS_MOVE_LIMIT &&
                             moveY <= LONG_PRESS_MOVE_LIMIT;

    if (!longPressTriggered &&
        longPressTarget != LONG_TARGET_NONE &&
        fingerStayedClose &&
        heldTime >= LONG_PRESS_TIME)
    {
      longPressTriggered = true;
      triggerLongPressTarget();
    }

    return;
  }

  if (touchActive)
  {
    if (!pendingTouchRelease)
    {
      pendingTouchRelease = true;
      lastTouchSeenTime = now;
      return;
    }

    if (now - lastTouchSeenTime < TOUCH_RELEASE_GRACE)
    {
      return;
    }

    touchActive = false;
    pendingTouchRelease = false;
    lastUserTouchActivityTime = now;

    // RING page slider released: apply the final position and rebuild the
    // page so the buttons and labels pick up the new color. Not a tap/swipe.
    if (ringSliderDragging)
    {
      ringSliderDragging = false;
      dragRingSlider(touchLastX, true);
      redrawUI();

      longPressTriggered = false;
      longPressTarget = LONG_TARGET_NONE;
      repeatButtonType = REPEAT_NONE;
      return;
    }

    int dx = touchLastX - touchStartX;
    int dy = touchLastY - touchStartY;
    unsigned long duration = now - touchStartTime;

    Serial.print("Touch end x=");
    Serial.print(touchLastX);
    Serial.print(" y=");
    Serial.print(touchLastY);
    Serial.print(" duration=");
    Serial.println(duration);

    if (repeatButtonActive)
    {
      Serial.println("Release after repeat hold");

      repeatButtonActive = false;
      repeatButtonType = REPEAT_NONE;
      longPressTriggered = false;
      longPressTarget = LONG_TARGET_NONE;
      return;
    }

    if (longPressTriggered)
    {
      Serial.println("Release after long press");

      longPressTriggered = false;
      longPressTarget = LONG_TARGET_NONE;
      repeatButtonType = REPEAT_NONE;
      return;
    }

    int moveX = abs(touchLastX - touchStartX);
    int moveY = abs(touchLastY - touchStartY);

    bool fingerStayedClose = moveX <= LONG_PRESS_MOVE_LIMIT &&
                             moveY <= LONG_PRESS_MOVE_LIMIT;

    if (longPressTarget != LONG_TARGET_NONE &&
        fingerStayedClose &&
        duration >= LONG_PRESS_TIME)
    {
      Serial.println("Long press triggered on release");

      triggerLongPressTarget();

      longPressTriggered = false;
      longPressTarget = LONG_TARGET_NONE;
      repeatButtonType = REPEAT_NONE;
      return;
    }

    longPressTriggered = false;
    longPressTarget = LONG_TARGET_NONE;
    repeatButtonType = REPEAT_NONE;

    if (abs(dx) >= SWIPE_MIN_DISTANCE || abs(dy) >= SWIPE_MIN_DISTANCE)
    {
      handleSwipe(dx, dy, duration);
    }
    else
    {
      Serial.println("Tap detected");
      handleTap(touchLastX, touchLastY);
    }

    lastObdPollTime = millis();
  }
}

// =====================================================
// LVGL Root
// =====================================================

void createBlueLineUI()
{
  screenRoot = lv_screen_active();

  // Fully clear the boot/reconnect screen before building the gauge UI.
  // Without this, the boot labels/underline can remain behind transparent gauge layers.
  lv_obj_clean(screenRoot);
  gfx->fillScreen(RGB565_BLACK);
  bootStatusLabel = nullptr;
  bootScreenDrawn = false;

  ringLayer = nullptr;
  contentLayer = nullptr;

  lv_obj_set_style_bg_color(screenRoot, lv_color_hex(0x000000), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(screenRoot, LV_OPA_COVER, LV_PART_MAIN);

  ringLayer = lv_obj_create(screenRoot);
  lv_obj_set_size(ringLayer, LCD_WIDTH, LCD_HEIGHT);
  lv_obj_center(ringLayer);
  lv_obj_set_style_bg_opa(ringLayer, LV_OPA_TRANSP, LV_PART_MAIN);
  lv_obj_set_style_border_width(ringLayer, 0, LV_PART_MAIN);
  lv_obj_set_style_pad_all(ringLayer, 0, LV_PART_MAIN);
  lv_obj_clear_flag(ringLayer, LV_OBJ_FLAG_SCROLLABLE);

  contentLayer = lv_obj_create(screenRoot);
  lv_obj_set_size(contentLayer, LCD_WIDTH, LCD_HEIGHT);
  lv_obj_center(contentLayer);
  lv_obj_set_style_bg_opa(contentLayer, LV_OPA_TRANSP, LV_PART_MAIN);
  lv_obj_set_style_border_width(contentLayer, 0, LV_PART_MAIN);
  lv_obj_set_style_pad_all(contentLayer, 0, LV_PART_MAIN);
  lv_obj_clear_flag(contentLayer, LV_OBJ_FLAG_SCROLLABLE);

  currentScreen = firstShownScreen();
  lastGaugeScreen = currentScreen;

  redrawUI();
}


// =====================================================
// Boot Animation
// =====================================================

// Boot screen: splash.png full screen, with the original "BlueLine One" title
// (white text over a blue glow) and the glowing blue line drawn on top of it.
// The reconnect status appears under the title on the same screen, so startup
// stays on one image. createBlueLineUI() clears all of it before the gauges.

void drawBootScreenBase()
{
  lv_obj_t *bootScreen = lv_screen_active();
  lv_obj_clean(bootScreen);
  bootStatusLabel = nullptr;
  bootScreenDrawn = true;

  lv_obj_set_style_bg_color(bootScreen, lv_color_hex(0x000000), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(bootScreen, LV_OPA_COVER, LV_PART_MAIN);

  // Full-screen splash image (assets/splash.png, converted to
  // src/Images/splash_image.c by tools/img2lvgl.py). Created first, so
  // everything below is drawn over it.
  lv_obj_t *splash = lv_image_create(bootScreen);
  lv_image_set_src(splash, &splash_image);
  lv_obj_center(splash);

  const int lineW = 310;
  const int lineH = 4;
  const int lineX = (LCD_WIDTH - lineW) / 2;
  const int lineY = 350;

  lv_obj_t *glowLabel = lv_label_create(bootScreen);
  lv_label_set_text(glowLabel, "BlueLine One");
  lv_obj_set_width(glowLabel, LCD_WIDTH);
  lv_obj_set_style_text_font(glowLabel, &Xolonium_pn4D48pt7b, LV_PART_MAIN);
  lv_obj_set_style_text_color(glowLabel, lv_color_hex(0x0095FF), LV_PART_MAIN);
  lv_obj_set_style_text_opa(glowLabel, LV_OPA_50, LV_PART_MAIN);
  lv_obj_set_style_text_align(glowLabel, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
  lv_obj_align(glowLabel, LV_ALIGN_CENTER, 3, -130);

  lv_obj_t *titleLabel = lv_label_create(bootScreen);
  lv_label_set_text(titleLabel, "BlueLine One");
  lv_obj_set_width(titleLabel, LCD_WIDTH);
  lv_obj_set_style_text_font(titleLabel, &Xolonium_pn4D48pt7b, LV_PART_MAIN);
  lv_obj_set_style_text_color(titleLabel, lv_color_hex(0xFFFFFF), LV_PART_MAIN);
  lv_obj_set_style_text_align(titleLabel, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
  lv_obj_align(titleLabel, LV_ALIGN_CENTER, 0, -133);

  lv_obj_t *lineGlowOuter = lv_obj_create(bootScreen);
  lv_obj_set_size(lineGlowOuter, lineW + 24, 10);
  lv_obj_set_pos(lineGlowOuter, lineX - 12, lineY - 3);
  lv_obj_set_style_bg_color(lineGlowOuter, lv_color_hex(0x003A44), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(lineGlowOuter, LV_OPA_60, LV_PART_MAIN);
  lv_obj_set_style_border_width(lineGlowOuter, 0, LV_PART_MAIN);
  lv_obj_set_style_radius(lineGlowOuter, 0, LV_PART_MAIN);
  lv_obj_set_style_pad_all(lineGlowOuter, 0, LV_PART_MAIN);
  lv_obj_clear_flag(lineGlowOuter, LV_OBJ_FLAG_SCROLLABLE);

  lv_obj_t *blueLine = lv_obj_create(bootScreen);
  lv_obj_set_size(blueLine, lineW, lineH);
  lv_obj_set_pos(blueLine, lineX, lineY);
  lv_obj_set_style_bg_color(blueLine, lv_color_hex(0x00BFFF), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(blueLine, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_style_border_width(blueLine, 0, LV_PART_MAIN);
  lv_obj_set_style_radius(blueLine, 0, LV_PART_MAIN);
  lv_obj_set_style_pad_all(blueLine, 0, LV_PART_MAIN);
  lv_obj_clear_flag(blueLine, LV_OBJ_FLAG_SCROLLABLE);
}

void showSplashScreen()
{
  drawBootScreenBase();

  unsigned long start = millis();

  while (millis() - start < SPLASH_HOLD_MS)
  {
    lv_tick_inc(5);
    lv_timer_handler();
    delay(5);
  }

  // The boot screen stays up: the reconnect status (if any) is added to it,
  // and createBlueLineUI() clears it when the gauges start.
}


void showBootReconnectStatus(const char *statusText, uint32_t statusColor)
{
  // Normally the splash is already up; draw it if not.
  if (!bootScreenDrawn)
  {
    drawBootScreenBase();
  }

  if (bootStatusLabel == nullptr)
  {
    bootStatusLabel = lv_label_create(lv_screen_active());
    lv_obj_set_width(bootStatusLabel, LCD_WIDTH);
    lv_obj_set_style_text_font(bootStatusLabel, &Xolonium_pn4D24pt7b, LV_PART_MAIN);
    lv_obj_set_style_text_align(bootStatusLabel, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_align(bootStatusLabel, LV_ALIGN_CENTER, 0, 150);
  }

  // Only the status text changes; the image and title stay as they are.
  lv_label_set_text(bootStatusLabel, statusText);
  lv_obj_set_style_text_color(bootStatusLabel, lv_color_hex(statusColor), LV_PART_MAIN);

  for (int i = 0; i < 8; i++)
  {
    lv_tick_inc(5);
    lv_timer_handler();
    delay(5);
  }
}

void runBootAutoReconnect()
{
  // Only show/use boot auto reconnect when a saved BLE adapter exists.
  // If there is no saved adapter, skip this screen entirely and go straight to the gauge.
  if (connectedBleAddress.length() == 0)
  {
    return;
  }

  // Auto reconnect happens during the loading screen so the user can see what is happening.
  // Background auto reconnect remains disabled after boot so it does not block swipes later.
  showBootReconnectStatus("AUTO RECONNECT", 0xFFAA00);
  delay(250);

  showBootReconnectStatus("CONNECTING", 0xFFAA00);
  bool success = connectToSavedBleQuiet();

  if (success)
  {
    showBootReconnectStatus("CONNECTED", 0x00FF80);
  }
  else
  {
    showBootReconnectStatus("NOT CONNECTED", 0xFF0000);
  }

  delay(650);
}


// =====================================================
// Setup
// =====================================================

void setup()
{
  Serial.begin(115200);
  delay(2000);

  Serial.println();
  Serial.println("BlueLine One v156.1 - TNS AUTO brightness + sun overlay");

  // Created before any BLE activity: the notify callback and the connect
  // code use these from the start.
  obdLinkMutex = xSemaphoreCreateRecursiveMutex();
  obdRxMutex = xSemaphoreCreateMutex();

  Wire.begin(IIC_SDA, IIC_SCL);
  Wire.setClock(400000);

  // Speaker removed: hold the NS4150B amplifier off.
  pinMode(PA, OUTPUT);
  digitalWrite(PA, LOW);

  loadSettings();

  if (!gfx->begin())
  {
    Serial.println("gfx->begin failed");

    while (1)
    {
      delay(100);
    }
  }

  applyDisplayRotation();
  applyBrightness();

  gfx->fillScreen(RGB565_BLACK);

  lv_init();

  display = lv_display_create(LCD_WIDTH, LCD_HEIGHT);
  lv_display_set_color_format(display, LV_COLOR_FORMAT_RGB565);
  lv_display_set_flush_cb(display, my_disp_flush);
  lv_display_add_event_cb(display, roundInvalidArea, LV_EVENT_INVALIDATE_AREA, NULL);

  lv_display_set_buffers(
    display,
    draw_buf,
    NULL,
    sizeof(draw_buf),
    LV_DISPLAY_RENDER_MODE_PARTIAL
  );

  showSplashScreen();

  setupTouch();
  setupHardwareButtons();

  runBootAutoReconnect();

  createBlueLineUI();

  bootCompleteTime = millis();
  autoReconnectAttempts = 0;
  lastAutoReconnectAttemptTime = 0;

  for (int i = 0; i < 20; i++)
  {
    lv_tick_inc(5);
    lv_timer_handler();
    delay(5);
  }

  // OBD polling runs on core 0; loop() (UI) stays on core 1.
  xTaskCreatePinnedToCore(
    obdPollTask,
    "obdPoll",
    8192,
    nullptr,
    1,
    &obdPollTaskHandle,
    0
  );

  Serial.println("Ready");
  Serial.println("Swipe left/right = gauges");
  Serial.println("Double tap = MEDIUM / BRIGHT / AUTO (Mazda 09A TNS)");
  Serial.println("Ring colors: Settings -> SCREENS -> RING (presets, slider, or OFF per screen)");
  Serial.println("Settings screen (end of rotation): BLE, shift lights, screens, rotate");
  Serial.println("Units: Settings -> UNITS (speed, temperature, fuel economy, tire pressure, airflow)");
  Serial.println("MPG screen: hold the value to reset the trip average");
  Serial.println("Shift setup: tap +/- = 50 RPM, hold = 250 RPM repeat");
  Serial.println("BLE menu: SCAN selects device, RECONNECT uses saved device");
  Serial.println("Live OBD: ATRV battery, 010C RPM, 010D speed");
  Serial.println("BLE profiles: FFE0, FFF0, 18F0, Nordic UART - try all + ATI verification");
  Serial.println("Boot reconnect: only if saved BLE device exists");
  Serial.println("Display rotation: hold PWR + BOOT together to toggle stable 0/180-degree inversion (USB left/right mounting)");
  Serial.println("ND2 TPMS: 720 header, DIDs 2A05/2A07/2A06/2A08, live PSI/kPa/BAR decode");
}

// =====================================================
// Loop
// =====================================================

void loop()
{
  handleTouch();
  handleRepeatButtonHold();
  handleHardwareButtons();
  handleAutoReconnect();
  handleSerialCommands();

  // OBD polling runs in obdPollTask on core 0. Act on what it reported.
  if (obdLinkLost)
  {
    disconnectBle();
    obdLinkLost = false;
    redrawUI();
  }

  serviceBrightness();  // apply AUTO samples and expire the sun overlay on core 1

  if (obdLiveDataChanged)
  {
    redrawLiveData();
  }

  // The fuel screen also polls speed and MAF, for the range.
  if (currentScreen == SCREEN_MPG || currentScreen == SCREEN_FUEL)
  {
    updateAverageMpg();
  }

  if (demoMode)
  {
    applyDemoValues();
  }

  lv_tick_inc(5);
  lv_timer_handler();

  delay(5);
}