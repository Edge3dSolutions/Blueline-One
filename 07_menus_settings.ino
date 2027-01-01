// Part of Blueline_One (see the tab order note at the top of Blueline_One.ino).

void showBleMenu()
{
  clearLayer(contentLayer);

  int mode = getCurrentRingColor();
  uint32_t main = getRingMainColor(mode);
  uint32_t highlight = getRingHighlightColor(mode);
  uint32_t inner = getRingInnerColor(mode);

  createHeadline("BLE MENU", MENU_HEADLINE_Y);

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
    createLabel(contentLayer, "SELECT DEVICE", &Xolonium_pn4D24pt7b, 0xFFFFFF, 0, -94);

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
    createLabel(contentLayer, "CONNECTED", &Xolonium_pn4D24pt7b, 0x00FF80, 0, -91);
  }
  else if (bleConnected)
  {
    createLabel(contentLayer, "CONNECTED", &Xolonium_pn4D24pt7b, 0x00FF80, 0, -91);
  }
  else
  {
    createLabel(contentLayer, bleStatusText.c_str(), &Xolonium_pn4D18pt7b, 0xFFAA00, 0, -91);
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

  // Short like its Settings button: "SHIFT SETUP" is too wide at this size.
  createHeadline("SHIFT", MENU_HEADLINE_Y);

  bool editingShift = shiftEditField == SHIFT_EDIT_SHIFT;

  char shiftText[24];
  snprintf(shiftText, sizeof(shiftText), "SHIFT %d", shiftRpm);
  createLabel(contentLayer, shiftText, &Xolonium_pn4D24pt7b, editingShift ? 0xFFFFFF : 0x666666, 0, -90);

  char startText[24];
  snprintf(startText, sizeof(startText), "LIGHTS %d", shiftLightStartRpm);
  createLabel(contentLayer, startText, &Xolonium_pn4D24pt7b, editingShift ? 0x666666 : 0xFFFFFF, 0, -56);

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

// Settings page button centers (screen pixels): 3 rows on the LEFT /
// CENTER / RIGHT columns.
const int SETTINGS_COL_LEFT_X       = 123;
const int SETTINGS_COL_CENTER_X     = 233;
const int SETTINGS_COL_RIGHT_X      = 343;
const int SETTINGS_ROW1_Y           = 125;
const int SETTINGS_ROW2_Y           = 235;
const int SETTINGS_ROW3_Y           = 345;

void showSettings()
{
  clearLayer(contentLayer);

  // Neutral page: white buttons, independent of the ring color; the headline
  // has the same color as on the other settings pages.
  // Only BLE (blue = connected), DEMO and LATENCY (green = on) light up, so
  // their state reads at a glance. Grey is kept for a button that really is
  // unavailable (DEMO while a car is connected).
  const uint32_t BTN_WHITE    = 0xFFFFFF;
  const uint32_t BTN_DISABLED = 0x555555;

  // No ring on this page (see drawRings) and no connection status line (the
  // BLE button's color shows it), so the title sits higher and there is room
  // for a third row of buttons.
  createHeadline("SETTINGS", -162);

  // 3 rows, 110 px apart. Rows 1-2 are 3 wide with ROTATE at the screen
  // center; row 3 is a centered pair.
  //   Row 1: BLE     / SHIFT  / SCREENS
  //   Row 2: BATTERY / ROTATE / UNITS
  //   Row 3: LATENCY / DEMO   / NIGHT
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
  createCircleButtonCustom(contentLayer, "L", "LATENCY", SETTINGS_COL_LEFT_X, SETTINGS_ROW3_Y,
                           circleSize, labelOffsetY,
                           &Xolonium_pn4D24pt7b, &Xolonium_pn4D18pt7b,
                           showObdLatency ? 0x00FF80 : BTN_WHITE,
                           showObdLatency ? 0x00FF80 : BTN_WHITE, 0xFFFFFF);
                           
  // DEMO: green when demo mode is on, white when off. With a car connected
  // demo mode is not available, so the whole button is grey (disabled).
  if (demoMode)
  {
    createCircleButtonCustom(contentLayer, "8", "DEMO", SETTINGS_COL_CENTER_X, SETTINGS_ROW3_Y,
                             circleSize, labelOffsetY,
                             &Xolonium_pn4D24pt7b, &Xolonium_pn4D18pt7b, 0x00FF80, 0x00FF80, 0xFFFFFF);
  }
  else
  {
    createCircleButtonCustom(contentLayer, "8", "DEMO", SETTINGS_COL_CENTER_X, SETTINGS_ROW3_Y,
                             circleSize, labelOffsetY,
                             &Xolonium_pn4D24pt7b, &Xolonium_pn4D18pt7b,
                             bleConnected ? BTN_DISABLED : BTN_WHITE,
                             bleConnected ? BTN_DISABLED : BTN_WHITE,
                             bleConnected ? BTN_DISABLED : 0xFFFFFF);
  }

  // NIGHT: the brightness a double tap switches to.
  createCircleButtonCustom(contentLayer, "N", "NIGHT", SETTINGS_COL_RIGHT_X, SETTINGS_ROW3_Y,
                           circleSize, labelOffsetY,
                           &Xolonium_pn4D24pt7b, &Xolonium_pn4D18pt7b, BTN_WHITE, BTN_WHITE, 0xFFFFFF);
}

// =====================================================
// Night Setup (Settings -> NIGHT: the brightness a double tap switches to)
// =====================================================

// Button centers (screen pixels): - / + on top, BACK below.
// Touch areas in handleTap: x - 44, y - 37, 88 x 92.
const int NIGHT_BTN_MINUS_X = 176;
const int NIGHT_BTN_PLUS_X  = 290;
const int NIGHT_BTN_ROW_Y   = 225;
const int NIGHT_BTN_BACK_X  = 233;
const int NIGHT_BTN_BACK_Y  = 330;

// The display shows this level while the page is open (targetBrightness),
// so each step can be judged right away.
void showNightSetup()
{
  clearLayer(contentLayer);

  int mode = getCurrentRingColor();
  uint32_t main = getRingMainColor(mode);

  createHeadline("NIGHT", MENU_HEADLINE_Y);

  char valueText[12];
  snprintf(valueText, sizeof(valueText), "%d %%", nightBrightnessPercent);
  createLabel(contentLayer, valueText, &Xolonium_pn4D48pt7b, 0xFFFFFF, 0, -80);

  // How to use it: a double tap on a gauge switches day / night.
  createLabel(contentLayer, "DOUBLE TAP A GAUGE", &Xolonium_pn4D18pt7b, 0xAAAAAA, 0, -30);

  const int circleSize = 68;
  const int labelOffsetY = 50;

  createCircleButtonCustom(contentLayer, "-", "DIMMER", NIGHT_BTN_MINUS_X, NIGHT_BTN_ROW_Y,
                           circleSize, labelOffsetY,
                           &Xolonium_pn4D24pt7b, &Xolonium_pn4D18pt7b, main, main, 0xFFFFFF);
  createCircleButtonCustom(contentLayer, "+", "BRIGHTER", NIGHT_BTN_PLUS_X, NIGHT_BTN_ROW_Y,
                           circleSize, labelOffsetY,
                           &Xolonium_pn4D24pt7b, &Xolonium_pn4D18pt7b, main, main, 0xFFFFFF);
  createCircleButtonCustom(contentLayer, "B", "BACK", NIGHT_BTN_BACK_X, NIGHT_BTN_BACK_Y,
                           circleSize, labelOffsetY,
                           &Xolonium_pn4D24pt7b, &Xolonium_pn4D18pt7b, main, main, 0xFFFFFF);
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

  const int type = validBatteryType();

  // Short like its Settings button: "BATTERY TYPE" is too wide at this size.
  createHeadline("BATTERY", MENU_HEADLINE_Y);
  createLabel(contentLayer, BATTERY_TYPE_NAMES[type], &Xolonium_pn4D32pt7b, 0xFFFFFF, 0, -88);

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
    case UNITS_ITEM_FUEL_SCREEN: return "FUEL SCREEN";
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
    case UNITS_ITEM_FUEL_SCREEN:
      return fuelUnitsMode == FUEL_UNITS_KM_L ? "KM / L" :
             fuelUnitsMode == FUEL_UNITS_MI_L ? "MI / L" : "MI / GAL";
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

    case UNITS_ITEM_FUEL_SCREEN:
      fuelUnitsMode = (fuelUnitsMode + 1) % FUEL_UNITS_COUNT;
      saveFuelUnitsSettings();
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
  createHeadline("UNITS", MENU_HEADLINE_Y);
  createLabel(contentLayer, getUnitsItemName(unitsEditIndex), &Xolonium_pn4D32pt7b,
              0xFFFFFF, 0, -82);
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
// apart like the Settings columns, NUMBERS and BACK below.
const int SCREENS_BTN_LEFT_X   = 123;
const int SCREENS_BTN_RIGHT_X  = 343;
const int SCREENS_BTN_CENTER_X = 233;
const int SCREENS_BTN_NUMBERS_X = 176;
const int SCREENS_BTN_BACK_X   = 290;
const int SCREENS_BTN_TOP_Y    = 225;
const int SCREENS_BTN_BOTTOM_Y = 330;

void showScreensSetup()
{
  clearLayer(contentLayer);

  int mode = getCurrentRingColor();
  uint32_t main = getRingMainColor(mode);

  createHeadline("SCREENS", MENU_HEADLINE_Y);

  bool shown = (hiddenScreensMask & (1UL << screensEditIndex)) == 0;

  createLabel(contentLayer, GAUGE_NAMES[screensEditIndex], &Xolonium_pn4D32pt7b,
              shown ? 0xFFFFFF : 0x777777, 0, -88);
  createLabel(contentLayer, shown ? "SHOWN" : "HIDDEN", &Xolonium_pn4D24pt7b,
              shown ? 0x00FF80 : 0x777777, 0, -58);

  // Swipe sideways to pick the gauge (see handleSwipe).
  //   SHOW-HIDE / RING / TITLE
  //      NUMBERS / BACK
  // RING opens the color page for the gauge's ring, with its on / off button.
  // TITLE and NUMBERS open the same page for the title and number color. They
  // are grey and inactive for a gauge without a title (All-In-One) or whose
  // numbers are colored by the reading (see gaugeHasNumberColor).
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

  createCircleButtonCustom(contentLayer, "R", "RING", SCREENS_BTN_CENTER_X, SCREENS_BTN_TOP_Y,
                           circleSize, labelOffsetY,
                           &Xolonium_pn4D24pt7b, &Xolonium_pn4D18pt7b,
                           main, main, 0xFFFFFF);

  const bool hasTitle = GAUGE_ORDER[screensEditIndex] != SCREEN_ALL_IN_ONE;
  const uint32_t titleColor = hasTitle ? textColorFromMode(titleColors[screensEditIndex]) : 0x555555;

  createCircleButtonCustom(contentLayer, "T", "TITLE", SCREENS_BTN_RIGHT_X, SCREENS_BTN_TOP_Y,
                           circleSize, labelOffsetY,
                           &Xolonium_pn4D24pt7b, &Xolonium_pn4D18pt7b,
                           titleColor, titleColor, hasTitle ? 0xFFFFFF : 0x555555);

  const bool hasNumbers = gaugeHasNumberColor(GAUGE_ORDER[screensEditIndex]);
  const uint32_t numberColor = hasNumbers ? textColorFromMode(numberColors[screensEditIndex]) : 0x555555;

  createCircleButtonCustom(contentLayer, "N", "NUMBERS", SCREENS_BTN_NUMBERS_X, SCREENS_BTN_BOTTOM_Y,
                           circleSize, labelOffsetY,
                           &Xolonium_pn4D24pt7b, &Xolonium_pn4D18pt7b,
                           numberColor, numberColor, hasNumbers ? 0xFFFFFF : 0x555555);

  createCircleButtonCustom(contentLayer, "B", "BACK", SCREENS_BTN_BACK_X, SCREENS_BTN_BOTTOM_Y,
                           circleSize, labelOffsetY,
                           &Xolonium_pn4D24pt7b, &Xolonium_pn4D18pt7b, main, main, 0xFFFFFF);
}

// =====================================================
// RING page (Settings -> SCREENS -> RING, TITLE or NUMBERS)
// =====================================================
//
// Ring for the gauge picked on SCREENS:
//   RING ON / OFF    between PREV and NEXT; picking a color turns the ring on
//   slider           any hue, then white, then Synthwave
//   PREV / NEXT      move the slider's marker one small step; hold to keep going
//   OK               saves, CANCEL restores the color it had when opened
// Changes preview live on the ring and are only saved on OK.
// Opened with TITLE or NUMBERS it edits that color of the gauge instead
// (colorPageTarget), previewed on this page's title, without Synthwave and
// on / off.
// Swipes are ignored here so dragging the slider can't change pages.
//
// Layout in screen pixels (center 233, 233):
//   PREV (150,195)   NEXT (316,195)
//   slider: 300 x 24 centered at y 275
//   CANCEL (176,345)   OK (290,345)

// Where the preset colors sit on the slider. All are multiples of
// RING_SLIDER_STEP_HUE, so PREV / NEXT land on them exactly.
const int RING_PRESET_HUES[][2] = {
  {RING_RED, 0}, {RING_YELLOW, 60}, {RING_GREEN, 120}, {RING_CYAN, 180},
  {RING_BLUE, 204}, {RING_PURPLE, 270}, {RING_MAGENTA, 300}
};
const int RING_PRESET_HUE_COUNT = sizeof(RING_PRESET_HUES) / sizeof(RING_PRESET_HUES[0]);

const int RING_PAGE_ARROW_Y    = 195;
const int RING_PAGE_PREV_X     = 150;
const int RING_PAGE_NEXT_X     = 316;
const int RING_PAGE_ONOFF_X    = 233;
const int RING_PAGE_CANCEL_X   = 176;
const int RING_PAGE_OK_X       = 290;
const int RING_PAGE_BOTTOM_Y   = 345;

const int RING_SLIDER_Y        = 275;   // center, screen pixels
const int RING_SLIDER_W        = 300;
const int RING_SLIDER_H        = 24;
const int RING_SLIDER_LEFT     = 233 - RING_SLIDER_W / 2;   // 83
const int RING_SLIDER_SEGMENTS = 28;    // hue part, about 10 px each
const int RING_SLIDER_END_W    = 15;    // white, and Synthwave (ring only), at the right end
const int RING_SLIDER_STEP_HUE = 6;     // one PREV / NEXT step
const unsigned long RING_SLIDER_REPEAT_MS = 60;   // between steps while PREV / NEXT is held

// A drag must start in this band (a bit bigger than the slider itself).
const int RING_SLIDER_TOUCH_TOP    = 252;
const int RING_SLIDER_TOUCH_BOTTOM = 300;

#define COLOR_PAGE_RING    0
#define COLOR_PAGE_TITLE   1
#define COLOR_PAGE_NUMBERS 2
int colorPageTarget = COLOR_PAGE_RING;
lv_obj_t *ringPageHeadline = nullptr;   // shows the color being picked (not for the ring)

int ringEditOriginalColor = RING_CYAN;
uint32_t ringEditOriginalOffMask = 0;
bool ringSliderDragging = false;
int ringSliderLastMode = -1;
unsigned long ringSliderLastDrawMs = 0;

// Live object on the RING page, moved while dragging instead of rebuilding
// the whole page. Reset to nullptr each time the page is drawn.
lv_obj_t *ringPageMarker = nullptr;

int ringPageEditedScreen()
{
  return GAUGE_ORDER[screensEditIndex];
}

// Title color of the page being shown: the gauge's own, or cyan on Settings
// pages.
uint32_t getTitleColor()
{
  int gaugeIndex = gaugeOrderIndex(currentScreen);
  return textColorFromMode(gaugeIndex >= 0 ? titleColors[gaugeIndex] : RING_CYAN);
}

// The color being edited (the ring's also while the ring is off).
int getRingPageColor()
{
  if (colorPageTarget == COLOR_PAGE_TITLE) return titleColors[screensEditIndex];
  if (colorPageTarget == COLOR_PAGE_NUMBERS) return numberColors[screensEditIndex];
  return getStoredRingColor(ringPageEditedScreen());
}

void applyRingPageColor(int mode)
{
  if (colorPageTarget == COLOR_PAGE_TITLE)
  {
    titleColors[screensEditIndex] = wrapRingColor(mode);
  }
  else if (colorPageTarget == COLOR_PAGE_NUMBERS)
  {
    numberColors[screensEditIndex] = wrapRingColor(mode);
  }
  else
  {
    applyRingColorForScreen(ringPageEditedScreen(), mode);
  }
}

// Width of the hue part of the slider.
int ringSliderHueWidth()
{
  return RING_SLIDER_W - RING_SLIDER_END_W * (colorPageTarget == COLOR_PAGE_RING ? 2 : 1);
}

int ringSliderHueFromX(int x)
{
  int hue = (x - RING_SLIDER_LEFT) * 360 / ringSliderHueWidth();
  if (hue < 0) hue = 0;
  if (hue > 359) hue = 359;
  return hue;
}

// Color under the finger: white or Synthwave at the right end, else a custom hue.
int ringSliderModeFromX(int x)
{
  const int endX = RING_SLIDER_LEFT + ringSliderHueWidth();

  if (x < endX) return RING_CUSTOM_BASE + ringSliderHueFromX(x);
  if (colorPageTarget == COLOR_PAGE_RING && x >= endX + RING_SLIDER_END_W) return RING_SYNTHWAVE;
  return RING_WHITE;
}

// Hue of a custom or preset color; -1 for white and Synthwave.
int ringHueFromMode(int mode)
{
  if (isCustomRing(mode)) return customRingHue(mode);

  for (int i = 0; i < RING_PRESET_HUE_COUNT; i++)
  {
    if (RING_PRESET_HUES[i][0] == mode) return RING_PRESET_HUES[i][1];
  }

  return -1;
}

// The preset at exactly this hue, else the custom color.
int ringModeFromHue(int hue)
{
  for (int i = 0; i < RING_PRESET_HUE_COUNT; i++)
  {
    if (RING_PRESET_HUES[i][1] == hue) return RING_PRESET_HUES[i][0];
  }

  return RING_CUSTOM_BASE + hue;
}

// Where a color sits on the slider.
int ringSliderXFromMode(int mode)
{
  const int endX = RING_SLIDER_LEFT + ringSliderHueWidth();
  const int hue = ringHueFromMode(mode);

  if (hue >= 0) return RING_SLIDER_LEFT + hue * ringSliderHueWidth() / 360;
  if (mode == RING_SYNTHWAVE) return endX + RING_SLIDER_END_W * 3 / 2;
  return endX + RING_SLIDER_END_W / 2;   // white
}

bool isInRingSliderZone(int x, int y)
{
  return x >= RING_SLIDER_LEFT - 13 && x <= RING_SLIDER_LEFT + RING_SLIDER_W + 13 &&
         y >= RING_SLIDER_TOUCH_TOP && y <= RING_SLIDER_TOUCH_BOTTOM;
}

void createRingSliderMarker(int mode)
{
  // White bar standing out above and below the hue strip.
  ringPageMarker = createSolidRect(contentLayer, 6, RING_SLIDER_H + 16,
                                   ringSliderXFromMode(mode) - 233, RING_SLIDER_Y - 233,
                                   0xFFFFFF, LV_OPA_COVER, 3);
}

void openRingSetup(int target)
{
  colorPageTarget = target;
  ringEditOriginalOffMask = ringOffMask;
  ringEditOriginalColor = getRingPageColor();
  ringSliderDragging = false;
  ringSliderLastMode = -1;
  currentScreen = SCREEN_RING_SETUP;
  redrawUI();
}

void closeRingSetup(bool keep)
{
  if (keep)
  {
    if (colorPageTarget == COLOR_PAGE_TITLE)
    {
      saveTitleColorSettings();
    }
    else if (colorPageTarget == COLOR_PAGE_NUMBERS)
    {
      saveNumberColorSettings();
    }
    else
    {
      saveRingSettings();
      saveScreenSettings();   // ring on / off
    }
  }
  else
  {
    applyRingPageColor(ringEditOriginalColor);
    ringOffMask = ringEditOriginalOffMask;
  }

  ringSliderDragging = false;
  currentScreen = SCREEN_SCREENS_SETUP;
  redrawUI();
}

// Ring on / off for the gauge being edited; its color is kept.
void toggleRingPageOnOff()
{
  ringOffMask ^= (1UL << screensEditIndex);
  redrawUI();
}

// A color picked while the ring is off turns it on, so the pick is visible.
void turnRingOnForPick()
{
  if (colorPageTarget == COLOR_PAGE_RING)
  {
    ringOffMask &= ~(1UL << screensEditIndex);
  }
}

// Shows a color picked on the slider: only the ring (or the page title) and
// the marker change. The rest of the page follows with the next redrawUI().
void showRingSliderPick(int mode)
{
  ringSliderLastMode = mode;
  applyRingPageColor(mode);
  turnRingOnForPick();

  if (colorPageTarget == COLOR_PAGE_RING)
  {
    drawRings();
  }
  else if (ringPageHeadline != nullptr)
  {
    lv_obj_set_style_text_color(ringPageHeadline, lv_color_hex(textColorFromMode(mode)), LV_PART_MAIN);
  }

  if (ringPageMarker == nullptr)
  {
    createRingSliderMarker(mode);
  }
  else
  {
    lv_obj_align(ringPageMarker, LV_ALIGN_CENTER, ringSliderXFromMode(mode) - 233, RING_SLIDER_Y - 233);
  }
}

// PREV (-1) / NEXT (+1): one small step along the slider, through the hues,
// white and Synthwave (ring only), then around to the other end.
void stepRingSlider(int direction)
{
  const int lastHue = 360 - RING_SLIDER_STEP_HUE;
  const int lastMode = colorPageTarget == COLOR_PAGE_RING ? RING_SYNTHWAVE : RING_WHITE;
  const int mode = getRingPageColor();
  const int hue = ringHueFromMode(mode);
  int next;

  if (hue < 0)   // white or Synthwave
  {
    if (direction > 0) next = mode == lastMode || lastMode == RING_WHITE ? RING_RED : lastMode;
    else               next = mode == RING_SYNTHWAVE ? RING_WHITE : ringModeFromHue(lastHue);
  }
  else if (direction > 0)
  {
    const int nextHue = (hue / RING_SLIDER_STEP_HUE + 1) * RING_SLIDER_STEP_HUE;
    next = nextHue >= 360 ? RING_WHITE : ringModeFromHue(nextHue);
  }
  else
  {
    next = hue == 0 ? lastMode
                    : ringModeFromHue((hue - 1) / RING_SLIDER_STEP_HUE * RING_SLIDER_STEP_HUE);
  }

  showRingSliderPick(next);
}

// Slider drag: recolor only the ring (or the title) and the marker, at most every 30 ms.
// force = always apply (touch down and release). The rest of the page is
// rebuilt on release.
void dragRingSlider(int x, bool force)
{
  const int mode = ringSliderModeFromX(x);
  unsigned long now = millis();

  if (!force)
  {
    if (mode == ringSliderLastMode) return;
    if (now - ringSliderLastDrawMs < 30) return;
  }

  ringSliderLastDrawMs = now;
  showRingSliderPick(mode);
}

// One colored block of the slider, by its left edge.
void drawRingSliderPart(int left, int width, uint32_t color)
{
  createSolidRect(contentLayer, width, RING_SLIDER_H, left - (LCD_WIDTH - width) / 2,
                  RING_SLIDER_Y - 233, color, LV_OPA_COVER, 0);
}

void showRingSetup()
{
  clearLayer(contentLayer);
  ringPageMarker = nullptr;

  int mode = getCurrentRingColor();
  uint32_t main = getRingMainColor(mode);
  uint32_t highlight = getRingHighlightColor(mode);
  uint32_t inner = getRingInnerColor(mode);

  const int editedColor = getRingPageColor();

  ringPageHeadline = createHeadline(colorPageTarget == COLOR_PAGE_TITLE ? "TITLE" :
                                    colorPageTarget == COLOR_PAGE_NUMBERS ? "NUMBERS" : "RING",
                                    MENU_HEADLINE_Y);
  if (colorPageTarget != COLOR_PAGE_RING)
  {
    lv_obj_set_style_text_color(ringPageHeadline, lv_color_hex(textColorFromMode(editedColor)), LV_PART_MAIN);
  }
  createLabel(contentLayer, GAUGE_NAMES[screensEditIndex], &Xolonium_pn4D32pt7b,
              0xFFFFFF, 0, -88);

  // PREV  NEXT
  const int arrowSize = 60;
  const int arrowLabelOffsetY = 44;

  createCircleButtonCustom(contentLayer, "P", "PREV", RING_PAGE_PREV_X, RING_PAGE_ARROW_Y,
                           arrowSize, arrowLabelOffsetY,
                           &Xolonium_pn4D24pt7b, &Xolonium_pn4D18pt7b, inner, inner, 0xFFFFFF);
  createCircleButtonCustom(contentLayer, "N", "NEXT", RING_PAGE_NEXT_X, RING_PAGE_ARROW_Y,
                           arrowSize, arrowLabelOffsetY,
                           &Xolonium_pn4D24pt7b, &Xolonium_pn4D18pt7b, highlight, highlight, 0xFFFFFF);

  // RING ON (green) / RING OFF (white)
  if (colorPageTarget == COLOR_PAGE_RING)
  {
    const bool ringOn = (ringOffMask & (1UL << screensEditIndex)) == 0;
    const uint32_t onOffColor = ringOn ? 0x00FF80 : 0xFFFFFF;

    createCircleButtonCustom(contentLayer, "R", ringOn ? "RING ON" : "RING OFF",
                             RING_PAGE_ONOFF_X, RING_PAGE_ARROW_Y, arrowSize, arrowLabelOffsetY,
                             &Xolonium_pn4D24pt7b, &Xolonium_pn4D18pt7b, onOffColor, onOffColor, 0xFFFFFF);
  }

  // Slider: red -> yellow -> green -> cyan -> blue -> magenta -> red, each
  // segment colored by the hue at its center, then white. On the ring page
  // the last part shows the colors of Synthwave.
  const int hueWidth = ringSliderHueWidth();

  for (int i = 0; i < RING_SLIDER_SEGMENTS; i++)
  {
    const int left = RING_SLIDER_LEFT + i * hueWidth / RING_SLIDER_SEGMENTS;
    const int right = RING_SLIDER_LEFT + (i + 1) * hueWidth / RING_SLIDER_SEGMENTS;
    drawRingSliderPart(left, right - left, hueToRgb(ringSliderHueFromX((left + right) / 2)));
  }

  const int endX = RING_SLIDER_LEFT + hueWidth;
  drawRingSliderPart(endX, RING_SLIDER_END_W, 0xFFFFFF);

  if (colorPageTarget == COLOR_PAGE_RING)
  {
    const uint32_t synthwaveColors[] = {0xFF00FF, 0x8000FF, 0x00FFFF};
    const int partW = RING_SLIDER_END_W / 3;

    for (int i = 0; i < 3; i++)
    {
      drawRingSliderPart(endX + RING_SLIDER_END_W + i * partW, partW, synthwaveColors[i]);
    }
  }

  createRingSliderMarker(editedColor);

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

