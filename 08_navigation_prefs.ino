// Part of Blueline_One (see the tab order note at the top of Blueline_One.ino).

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

    case SCREEN_PEDALS:
      showPedalsGauge();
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

    case SCREEN_NIGHT_SETUP:
      showNightSetup();
      break;

    case SCREEN_BATTERY:
    default:
      showBatteryGauge();
      break;
  }

  lv_obj_t *latencyLabel = drawObdLatencyLabel();

  // Updated in place with the page.
  if (currentScreen == SCREEN_RPM && rpmPageBuilt)
  {
    rpmPageLatencyLabel = latencyLabel;
  }
  else if (currentScreen == SCREEN_ALL_IN_ONE && allInOnePageBuilt)
  {
    allInOneLatencyLabel = latencyLabel;
  }
  else if (currentScreen == SCREEN_PEDALS && pedalsPageBuilt)
  {
    pedalsLatencyLabel = latencyLabel;
  }
}

// Text and color of the latency label; false = no label on this page.
// While a page listens to the car's broadcast (CAN listen) there is no
// request round trip: the label shows the average time between frames
// instead (~10 ms on an ND2), in the same "xx ms" form.
bool obdLatencyLabelText(char *text, size_t size, uint32_t *color)
{
  if (!showObdLatency || !isGaugeScreen() || demoMode ||
      !bleConnected || !obdReady || !obdInitDone)
  {
    return false;
  }

  // Pedals page: the way of listening (L, M, P or T) with readings per second
  // for clutch / brake / gas, then why better ways were given up, e.g.
  // "T 1/2/3" and "LR MR PR". Letters: see "Pedal listen" in
  // 06_can_sniff_poll_task.ino.
  if (currentScreen == SCREEN_PEDALS)
  {
    if (pedalListenActive)
    {
      const int way = pedalListenWay;
      int used = snprintf(text, size, "%c %d/%d/%d", PEDAL_WAY_LETTERS[way],
                          pedalFramesPerSec[PEDAL_CLUTCH], pedalFramesPerSec[PEDAL_BRAKE],
                          pedalFramesPerSec[PEDAL_GAS]);

      for (int i = 0; i < way && used < (int)size; i++)
      {
        const char why = pedalWayFail[i];
        if (why != 0)
        {
          used += snprintf(text + used, size - used, "%c%c%c",
                           strchr(text, '\n') == nullptr ? '\n' : ' ', PEDAL_WAY_LETTERS[i], why);
        }
      }
      *color = 0xAAAAAA;
    }
    else
    {
      snprintf(text, size, "NO DATA");
      *color = 0x555555;
    }
    return true;
  }

  if (canListenActive)   // only on the RPM, Speed and All-In-One pages
  {
    if (canFrameIntervalHasValue)
    {
      snprintf(text, size, "%lu ms", (unsigned long)((canFrameIntervalAvgX8 + 4) / 8));
      *color = 0xAAAAAA;
    }
    else
    {
      snprintf(text, size, "-- ms");
      *color = 0x555555;
    }
    return true;
  }

  if (obdLatencyHasValue && !obdLatencyTimedOut)
  {
    snprintf(text, size, "%lu ms", (unsigned long)((obdLatencyAvgX8 + 4) / 8));
    *color = 0xAAAAAA;
  }
  else
  {
    snprintf(text, size, "-- ms");
    *color = 0x555555;
  }

  return true;
}

// Small OBD round-trip label (Settings -> LATENCY), bottom center of every
// gauge page. The 270-degree shift arc leaves the bottom open, and the
// lowest gauge content (battery icon, fuel amount, gauge icons) ends about
// 165 px below center, so +188 sits clear of it and inside the ring.
// It is redrawn with the page on every poll, so it follows the average.
lv_obj_t *drawObdLatencyLabel()
{
  char text[32];
  uint32_t color;

  if (!obdLatencyLabelText(text, sizeof(text), &color))
  {
    return nullptr;
  }

  if (currentScreen == SCREEN_PEDALS)   // up to two lines, so smaller
  {
    return createLabel(contentLayer, text, &Xolonium_pn4D18pt7b, color, 0, PEDALS_LATENCY_LABEL_Y);
  }

  return createLabel(contentLayer, text, &Xolonium_pn4D24pt7b, color, 0, OBD_LATENCY_LABEL_Y);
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

    // The RPM and All-In-One pages update in place (only what changed), so
    // they show every reading; the limit is for full page rebuilds.
    bool inPlace = !alertNow &&
                   ((currentScreen == SCREEN_RPM && rpmPageBuilt) ||
                    (currentScreen == SCREEN_ALL_IN_ONE && allInOnePageBuilt) ||
                    (currentScreen == SCREEN_PEDALS && pedalsPageBuilt));

    if (!inPlace && millis() - lastLiveRedrawMs < LIVE_REDRAW_MIN_MS)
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
  else if (!updateRpmGaugeInPlace() && !updateAllInOneInPlace() && !updatePedalsInPlace())   // changed parts only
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
  pedalsRingColor = prefs.getInt("pedalsRing", RING_CYAN);
  for (int i = 0; i < GAUGE_COUNT; i++)
  {
    char key[16];
    textColorKey("titleCol", i, key, sizeof(key));
    titleColors[i] = wrapRingColor(prefs.getInt(key, RING_CYAN));
    textColorKey("numCol", i, key, sizeof(key));
    numberColors[i] = wrapRingColor(prefs.getInt(key, RING_WHITE));
  }
  speedUnitMode = prefs.getInt("speedUnit", SPEED_UNIT_MPH);
  mpgUnitMode = prefs.getInt("mpgUnit", MPG_UNIT_MPG);
  airflowUnitMode = prefs.getInt("airflowUnit", AIRFLOW_UNIT_GPS);
  coolantUnitMode = prefs.getInt("coolantUnit", TEMP_UNIT_F);
  intakeAirUnitMode = prefs.getInt("intakeUnit", TEMP_UNIT_F);
  tpmsUnitMode = prefs.getInt("tpmsUnit", TPMS_UNIT_PSI);
  fuelUnitsMode = prefs.getInt("fuelRegion", -1);
  // Before FUEL SCREEN: 0 = gallons, 1 = liters, with range in the speed unit.
  const int oldFuelLevelUnit = prefs.getInt("fuelLvlUnit", 0);
  batteryType = prefs.getInt("batteryType", BATTERY_TYPE_LEAD_ACID);
  nightBrightnessPercent = prefs.getInt("nightBright", 40);
  displayRotationMode = prefs.getInt("displayRot", DISPLAY_ROTATION_NORMAL);
  connectedBleName = prefs.getString("bleName", "");
  connectedBleAddress = prefs.getString("bleAddr", "");
  mpgTripMiles = prefs.getFloat("mpgMiles", 0.0);
  mpgTripGallons = prefs.getFloat("mpgGallons", 0.0);
  hiddenScreensMask = prefs.getULong("hiddenScreens", 0);
  ringOffMask = prefs.getULong("ringOff", 0);
  showObdLatency = prefs.getBool("showLatency", false);
  const bool newGaugeRingsMatched = prefs.getBool("ringsMatched", false);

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
  pedalsRingColor = wrapRingColor(pedalsRingColor);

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

  // Once: Fuel and Pedals were added after the other gauges and started out
  // cyan. If they still have that default, give them Intake Air's ring. Later
  // choices on the RING page are kept.
  if (!newGaugeRingsMatched)
  {
    const int newGauges[] = {SCREEN_FUEL, SCREEN_PEDALS};
    const bool intakeRingOff = getRingColorForScreen(SCREEN_INTAKE_AIR) == RING_OFF;

    for (int screen : newGauges)
    {
      if (getRingColorForScreen(screen) != RING_CYAN) continue;

      applyRingColorForScreen(screen, intakeAirRingColor);
      if (intakeRingOff) ringOffMask |= (1UL << gaugeOrderIndex(screen));
    }

    saveRingSettings();
    saveScreenSettings();
    prefs.begin("blueline", false);
    prefs.putBool("ringsMatched", true);
    prefs.end();
  }

  // First start with this setting: carry the old units over and save, so a
  // later SPEED change can't alter the Fuel screen. Gallons become MI / GAL.
  if (fuelUnitsMode < 0 || fuelUnitsMode >= FUEL_UNITS_COUNT)
  {
    if (oldFuelLevelUnit == 1)
    {
      fuelUnitsMode = speedUnitMode == SPEED_UNIT_KPH ? FUEL_UNITS_KM_L : FUEL_UNITS_MI_L;
    }
    else
    {
      fuelUnitsMode = FUEL_UNITS_MI_GAL;
    }
    saveFuelUnitsSettings();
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

  nightBrightnessPercent = constrain(nightBrightnessPercent,
                                     NIGHT_BRIGHTNESS_MIN, NIGHT_BRIGHTNESS_MAX);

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
  prefs.putInt("pedalsRing", pedalsRingColor);

  prefs.end();
}

// Saved by screen number, so reordering GAUGE_ORDER keeps the colors.
void textColorKey(const char *prefix, int gaugeIndex, char *key, size_t size)
{
  snprintf(key, size, "%s%d", prefix, GAUGE_ORDER[gaugeIndex]);
}

void saveNumberColorSettings()
{
  prefs.begin("blueline", false);
  for (int i = 0; i < GAUGE_COUNT; i++)
  {
    char key[16];
    textColorKey("numCol", i, key, sizeof(key));
    prefs.putInt(key, numberColors[i]);
  }
  prefs.end();
}

void saveTitleColorSettings()
{
  prefs.begin("blueline", false);
  for (int i = 0; i < GAUGE_COUNT; i++)
  {
    char key[16];
    textColorKey("titleCol", i, key, sizeof(key));
    prefs.putInt(key, titleColors[i]);
  }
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

void saveFuelUnitsSettings()
{
  prefs.begin("blueline", false);
  prefs.putInt("fuelRegion", fuelUnitsMode);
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

