// Part of Blueline_One (see the tab order note at the top of Blueline_One.ino).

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
// Repeat Hold for Shift + / - and the color pages' PREV / NEXT
// =====================================================

void handleRepeatButtonHold()
{
  if (!touchActive)
  {
    repeatButtonActive = false;
    repeatButtonType = REPEAT_NONE;
    return;
  }

  if (currentScreen != SCREEN_SHIFT_SETTINGS && currentScreen != SCREEN_RING_SETUP)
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

  if (currentScreen == SCREEN_RING_SETUP)
  {
    if (pendingTouchRelease) return;   // finger lifted: stop exactly here

    const bool due = repeatButtonActive ? now - repeatButtonLastTime >= RING_SLIDER_REPEAT_MS
                                        : now - touchStartTime >= REPEAT_BUTTON_DELAY;
    if (due)
    {
      repeatButtonActive = true;
      repeatButtonLastTime = now;
      stepRingSlider(repeatButtonType == REPEAT_PLUS ? 1 : -1);
    }
    return;
  }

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

  // Double tap on any gauge screen: day (full) / night brightness for all
  // screens. Not on Settings pages, where quick taps on a button (- / +)
  // must not count as a double tap.
  if (isGaugeScreen() && checkDoubleTap(x, y))
  {
    toggleNightMode();
    return;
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
    //   Row 3: LATENCY / DEMO   / NIGHT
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
    if (isInRect(x, y, SETTINGS_COL_CENTER_X - 44, row3RectY, 88, 92))
    {
      if (!bleConnected)
      {
        setDemoMode(!demoMode);
      }
      redrawUI();
      return;
    }

    // LATENCY (global on/off, saved immediately)
    if (isInRect(x, y, SETTINGS_COL_LEFT_X - 44, row3RectY, 88, 92))
    {
      showObdLatency = !showObdLatency;
      saveObdLatencySettings();
      Serial.println(showObdLatency ? "Latency label ON" : "Latency label OFF");
      redrawUI();
      return;
    }

    // NIGHT (the brightness a double tap switches to)
    if (isInRect(x, y, SETTINGS_COL_RIGHT_X - 44, row3RectY, 88, 92))
    {
      currentScreen = SCREEN_NIGHT_SETUP;
      redrawUI();
      return;
    }

    return;
  }

  if (currentScreen == SCREEN_NIGHT_SETUP)
  {
    const int rowRectY = NIGHT_BTN_ROW_Y - 37;
    int step = 0;

    if (isInRect(x, y, NIGHT_BTN_MINUS_X - 44, rowRectY, 88, 92)) step = -NIGHT_BRIGHTNESS_STEP;
    if (isInRect(x, y, NIGHT_BTN_PLUS_X - 44, rowRectY, 88, 92))  step = NIGHT_BRIGHTNESS_STEP;

    // - / + (saved immediately; the display previews it on this page)
    if (step != 0)
    {
      nightBrightnessPercent = constrain(nightBrightnessPercent + step,
                                         NIGHT_BRIGHTNESS_MIN, NIGHT_BRIGHTNESS_MAX);
      saveNightBrightnessSettings();
      redrawUI();
      return;
    }

    // BACK
    if (isInRect(x, y, NIGHT_BTN_BACK_X - 44, NIGHT_BTN_BACK_Y - 37, 88, 92))
    {
      openSettings();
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

    // RING: ring on / off and color of the gauge being edited
    if (isInRect(x, y, SCREENS_BTN_CENTER_X - 44, topRectY, 88, 92))
    {
      openRingSetup(COLOR_PAGE_RING);
      return;
    }

    // TITLE: title color of the gauge being edited (All-In-One has no title)
    if (isInRect(x, y, SCREENS_BTN_RIGHT_X - 44, topRectY, 88, 92))
    {
      if (GAUGE_ORDER[screensEditIndex] != SCREEN_ALL_IN_ONE)
      {
        openRingSetup(COLOR_PAGE_TITLE);
      }
      return;
    }

    // NUMBERS: number color, for the gauges that don't color theirs by the reading
    if (isInRect(x, y, SCREENS_BTN_NUMBERS_X - 44, bottomRectY, 88, 92))
    {
      if (gaugeHasNumberColor(GAUGE_ORDER[screensEditIndex]))
      {
        openRingSetup(COLOR_PAGE_NUMBERS);
      }
      return;
    }

    // BACK
    if (isInRect(x, y, SCREENS_BTN_BACK_X - 44, bottomRectY, 88, 92))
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
      stepRingSlider(-1);
      redrawUI();
      return;
    }

    // Ring on / off: 78 wide, the space between PREV and NEXT
    if (colorPageTarget == COLOR_PAGE_RING &&
        isInRect(x, y, RING_PAGE_ONOFF_X - 38, arrowRectY, 76, 92))
    {
      toggleRingPageOnOff();
      return;
    }

    if (isInRect(x, y, RING_PAGE_NEXT_X - 44, arrowRectY, 88, 92))
    {
      stepRingSlider(1);
      redrawUI();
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
        currentScreen == SCREEN_NIGHT_SETUP ||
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
        currentScreen == SCREEN_PEDALS ||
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
    // Quick double tap: the finger lifted (release still in its grace wait)
    // and came back down close by, early in a short tap. Without this the
    // two taps merge into one touch. The rest of this touch is then ignored.
    if (pendingTouchRelease && touchActive && !touchConsumed && isGaugeScreen() &&
        now - lastTouchSeenTime >= DOUBLE_TAP_MIN_GAP &&
        now - touchStartTime <= DOUBLE_TAP_TIME &&
        abs(touchLastX - touchStartX) <= LONG_PRESS_MOVE_LIMIT &&
        abs(touchLastY - touchStartY) <= LONG_PRESS_MOVE_LIMIT &&
        abs(x - touchStartX) <= DOUBLE_TAP_DISTANCE &&
        abs(y - touchStartY) <= DOUBLE_TAP_DISTANCE)
    {
      Serial.println("Double tap (quick)");
      toggleNightMode();
      touchConsumed = true;
      longPressTarget = LONG_TARGET_NONE;
    }

    lastUserTouchActivityTime = now;
    lastTouchSeenTime = now;
    pendingTouchRelease = false;

    if (!touchActive)
    {
      touchActive = true;
      touchConsumed = false;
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

      // Color pages: holding PREV / NEXT keeps moving the slider.
      if (currentScreen == SCREEN_RING_SETUP)
      {
        const int arrowRectY = RING_PAGE_ARROW_Y - 37;

        if (isInRect(touchStartX, touchStartY, RING_PAGE_PREV_X - 44, arrowRectY, 88, 92))
        {
          repeatButtonType = REPEAT_MINUS;
        }
        else if (isInRect(touchStartX, touchStartY, RING_PAGE_NEXT_X - 44, arrowRectY, 88, 92))
        {
          repeatButtonType = REPEAT_PLUS;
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

    // Second tap of a quick double tap (handled when it touched down).
    if (touchConsumed)
    {
      touchConsumed = false;
      longPressTriggered = false;
      longPressTarget = LONG_TARGET_NONE;
      repeatButtonType = REPEAT_NONE;
      return;
    }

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

      // Color pages: the buttons pick up the new color now.
      if (currentScreen == SCREEN_RING_SETUP)
      {
        redrawUI();
      }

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

