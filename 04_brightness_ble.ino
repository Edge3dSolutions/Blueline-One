// Part of Blueline_One (see the tab order note at the top of Blueline_One.ino).

// =====================================================
// Brightness Helpers
// =====================================================

// What the panel should show now: the night level in night mode (and on the
// NIGHT page itself, as a live preview), full otherwise. The shift alert is
// always at full brightness, night mode or not: it has to be seen at once.
int targetBrightness()
{
  if (shiftAlertDrawn && shiftAlertDrawnScreen == currentScreen)
  {
    return 255;
  }

  bool night = currentScreen == SCREEN_NIGHT_SETUP || nightModeOn;

  if (!night)
  {
    return 255;
  }

  return (255 * nightBrightnessPercent + 50) / 100;
}

// Called every loop() pass (core 1); only talks to the panel on a change.
void updateDisplayBrightness()
{
  int target = targetBrightness();

  if (target != appliedBrightness)
  {
    gfx->setBrightness(target);
    appliedBrightness = target;

    Serial.print("Brightness: ");
    Serial.println(target);
  }
}

void saveNightBrightnessSettings()
{
  prefs.begin("blueline", false);
  prefs.putInt("nightBright", nightBrightnessPercent);
  prefs.end();
}

// Double tap on a gauge screen: day (full) / night brightness, all screens.
void toggleNightMode()
{
  nightModeOn = !nightModeOn;
  lastTapTime = 0;   // a following tap starts a new double tap
  Serial.println(nightModeOn ? "Night brightness ON" : "Night brightness OFF");
}

// Two separate taps within DOUBLE_TAP_TIME and DOUBLE_TAP_DISTANCE of each
// other. A quicker second tap, landing inside the release grace wait, is
// caught in handleTouch instead.
bool checkDoubleTap(int x, int y)
{
  unsigned long now = millis();

  int dx = abs(x - lastTapX);
  int dy = abs(y - lastTapY);

  bool isDoubleTap = lastTapTime > 0 &&
                     now - lastTapTime <= DOUBLE_TAP_TIME &&
                     dx <= DOUBLE_TAP_DISTANCE &&
                     dy <= DOUBLE_TAP_DISTANCE;

  if (isDoubleTap)
  {
    // Start fresh, so a third tap doesn't count as another double tap.
    lastTapTime = 0;
    return true;
  }

  lastTapTime = now;
  lastTapX = x;
  lastTapY = y;
  return false;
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
         currentScreen == SCREEN_FUEL ||
         currentScreen == SCREEN_PEDALS;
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
    BLE.begin("BlueLine One");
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

  BLEScan scanner = BLE.getScan();
  scanner.setActiveScan(true);
  scanner.setInterval(100);
  scanner.setWindow(80);

  BLEScan::Results foundDevices = scanner.startBlocking(5000);
  int count = foundDevices.size();

  Serial.print("BLE devices found: ");
  Serial.println(count);

  for (int i = 0; i < count; i++)
  {
    BLEAdvertisedDevice device = foundDevices.getDevice(i);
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
  scanner.clearResults();

  bleSelectIndex = 0;   // start on the most likely adapter
  bleMenuState = BLE_MENU_SELECT;
  bleStatusText = bleResultCount == 0 ? "NO DEVICES" : "SELECT DEVICE";
  redrawUI();
}


void disconnectBle()
{
  ObdLinkGuard linkGuard;   // wait for any in-flight poll on core 0

  if (bleClient)
  {
    if (bleClient.isConnected())
    {
      bleClient.disconnect();
    }
  }

  obdCharacteristic = BLERemoteCharacteristic();
  obdNotifyReady = false;
  obdInitDone = false;
  bleConnected = false;
  obdReady = false;
  connectedBleName = "";
  connectedBleAddress = "";
  bleStatusText = "DISCONNECTED";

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
  if (!obdCharacteristic || !obdWriteCharacteristic)
  {
    return false;
  }

  if (!obdCharacteristic.canNotify())
  {
    Serial.println("[BLE PROFILE] RX characteristic cannot notify");
    return false;
  }

  if (!obdCharacteristic.subscribe(BLESubscription::Notify, onObdNotify))
  {
    Serial.println("[BLE PROFILE] Could not enable notifications");
  }

  delay(80);

  // First try the normal Write Without Response behavior.
  obdWriteWithResponse = false;
  clearObdRxBuffer();

  String command = "ATI\r";

  Serial.println("[BLE PROFILE] Testing ATI with Write Without Response");
  obdWriteCharacteristic.writeValue(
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

  obdWriteCharacteristic.writeValue(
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
  if (!bleClient || !bleClient.isConnected())
  {
    return false;
  }

  Serial.println();
  Serial.print("[BLE PROFILE] Trying ");
  Serial.println(profileName);

  BLERemoteService service = bleClient.getService(serviceUuid);

  if (!service)
  {
    Serial.print("[BLE PROFILE] ");
    Serial.print(profileName);
    Serial.println(" service not found");
    return false;
  }

  BLERemoteCharacteristic notifyChar = service.getCharacteristic(notifyUuid);

  if (!notifyChar)
  {
    Serial.print("[BLE PROFILE] ");
    Serial.print(profileName);
    Serial.println(" notify/RX characteristic not found");
    return false;
  }

  BLERemoteCharacteristic writeChar = notifyChar;

  if (!sharedCharacteristic)
  {
    writeChar = service.getCharacteristic(writeUuid);

    if (!writeChar)
    {
      Serial.print("[BLE PROFILE] ");
      Serial.print(profileName);
      Serial.println(" write/TX characteristic not found");
      return false;
    }
  }

  if (!writeChar.canWrite())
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

    obdCharacteristic = BLERemoteCharacteristic();
    obdWriteCharacteristic = BLERemoteCharacteristic();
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
  obdCharacteristic = BLERemoteCharacteristic();
  obdWriteCharacteristic = BLERemoteCharacteristic();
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

  if (bleClient)
  {
    if (bleClient.isConnected())
    {
      bleClient.disconnect();
      delay(200);
    }

    bleClient = BLEClient();
  }

  bleClient = BLE.createClient();
  BTAddress bleAddress(address.c_str());

  if (!bleClient.connect(bleAddress, BLE_CONNECT_TIMEOUT_MS))
  {
    Serial.println("BLE connect failed");
    bleConnected = false;
    obdReady = false;
    obdCharacteristic = BLERemoteCharacteristic();
    obdWriteCharacteristic = BLERemoteCharacteristic();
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
    obdCharacteristic = BLERemoteCharacteristic();
    obdWriteCharacteristic = BLERemoteCharacteristic();
    connectedBleProfile = "";
    bleConnectMessage = "FAILED";
    bleStatusText = "UNSUPPORTED BLE";
    redrawUI();
    forceLvglRefresh();
    delay(1200);

    if (bleClient && bleClient.isConnected())
    {
      bleClient.disconnect();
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

    if (bleClient && bleClient.isConnected())
    {
      bleClient.disconnect();
    }

    bleConnected = false;
    obdReady = false;
    obdInitDone = false;
    obdCharacteristic = BLERemoteCharacteristic();
    obdWriteCharacteristic = BLERemoteCharacteristic();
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

  if (lastGaugeScreen != SCREEN_ALL_IN_ONE && lastGaugeScreen != SCREEN_BATTERY && lastGaugeScreen != SCREEN_RPM && lastGaugeScreen != SCREEN_SPEED && lastGaugeScreen != SCREEN_COOLANT && lastGaugeScreen != SCREEN_THROTTLE && lastGaugeScreen != SCREEN_INTAKE_AIR && lastGaugeScreen != SCREEN_AIRFLOW && lastGaugeScreen != SCREEN_MPG && lastGaugeScreen != SCREEN_TPMS && lastGaugeScreen != SCREEN_FUEL && lastGaugeScreen != SCREEN_PEDALS)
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
  clearLiveData();

  String savedName = connectedBleName.length() > 0 ? connectedBleName : "SAVED DEVICE";
  String savedAddress = connectedBleAddress;

  Serial.print("Quiet auto reconnect to ");
  Serial.print(savedName);
  Serial.print(" at ");
  Serial.println(savedAddress);

  if (bleClient)
  {
    if (bleClient.isConnected())
    {
      bleClient.disconnect();
      delay(150);
    }

    bleClient = BLEClient();
  }

  bleClient = BLE.createClient();
  BTAddress bleAddress(savedAddress.c_str());

  if (!bleClient.connect(bleAddress, BLE_CONNECT_TIMEOUT_MS))
  {
    Serial.println("Quiet auto reconnect failed");
    bleConnected = false;
    obdReady = false;
    obdCharacteristic = BLERemoteCharacteristic();
    obdWriteCharacteristic = BLERemoteCharacteristic();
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

    if (bleClient && bleClient.isConnected())
    {
      bleClient.disconnect();
    }

    bleConnected = false;
    obdReady = false;
    obdCharacteristic = BLERemoteCharacteristic();
    obdWriteCharacteristic = BLERemoteCharacteristic();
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

    if (bleClient && bleClient.isConnected())
    {
      bleClient.disconnect();
    }

    bleConnected = false;
    obdReady = false;
    obdInitDone = false;
    obdCharacteristic = BLERemoteCharacteristic();
    obdWriteCharacteristic = BLERemoteCharacteristic();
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
       currentScreen == SCREEN_PEDALS ||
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


