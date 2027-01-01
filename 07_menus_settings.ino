// Part of Blueline_One (see the tab order note at the top of Blueline_One.ino).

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
  uint32_t highlight = getRingHighlightColor(mode);

  createLabel(contentLayer, "NIGHT", &Xolonium_pn4D24pt7b, highlight, 0, -135);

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

