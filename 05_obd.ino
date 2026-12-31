// Part of Blueline_One (see the tab order note at the top of Blueline_One.ino).

// =====================================================
// OBD Live Data
// =====================================================

void onObdNotify(BLERemoteCharacteristic &characteristic, const uint8_t *data, size_t length, BLESubscription kind)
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

// addCr false: send the text alone. Used to stop ATMA monitoring: any
// character stops it, but a carriage return would then repeat the last
// command (ATMA) and start monitoring again.
bool sendObdCommandRaw(const String &command, bool addCr)
{
  if (!bleConnected || !obdReady ||
      !obdCharacteristic ||
      !obdWriteCharacteristic)
  {
    return false;
  }

  if (!bleClient || !bleClient.isConnected())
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
    obdCharacteristic = BLERemoteCharacteristic();
    obdWriteCharacteristic = BLERemoteCharacteristic();
    connectedBleProfile = "";
    obdWriteWithResponse = false;
    clearLiveData();
    return false;
  }

  String out = command;

  if (addCr && !out.endsWith("\r"))
  {
    out += "\r";
  }

  obdWriteCharacteristic.writeValue(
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

  // Log on one line: the reply's own line breaks become " | " and the '>'
  // prompt is dropped (raw, they made the terminal overwrite the line).
  String logText = response;
  logText.replace(">", "");
  logText.replace("\n", "\r");
  while (logText.indexOf("\r\r") >= 0) logText.replace("\r\r", "\r");
  logText.trim();
  logText.replace("\r", " | ");

  Serial.print("OBD ");
  Serial.print(command);
  Serial.print(" => ");
  Serial.println(logText);

  return response;
}

bool initializeObdAdapter()
{
  if (!bleConnected ||
      !obdCharacteristic ||
      !obdWriteCharacteristic)
  {
    return false;
  }

  obdNotifyReady = false;
  obdInitDone = false;

  if (obdCharacteristic.canNotify())
  {
    // Safe to register again after profile verification.
    if (!obdCharacteristic.subscribe(BLESubscription::Notify, onObdNotify))
    {
      Serial.println("OBD notify failed");
      return false;
    }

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
  resetObdMultiPid();   // try combined requests again on this connection
  resetCanListen();     // and listening to 0x202 (RPM / Speed pages)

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
    liveSpeedKphExact = (float)speed;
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
int obdValueMissCount[OBD_VALUE_SLOTS] = {0};   // consecutive misses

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
    obdValueMissCount[i] = 0;
  }
}

// Parses one reply, then applies the miss hold: the parsers clear the value's
// hasLive flag on a miss but leave the value itself alone, so if the last
// good reading is recent enough the flag is simply set back and the gauge
// keeps showing it.
// "Recent enough": within OBD_VALUE_HOLD_MS, or fewer than
// OBD_VALUE_HOLD_MISSES misses in a row, capped at OBD_VALUE_HOLD_MAX_MS.
// The miss count matters where a value is read less often (All-In-One reads
// speed / throttle about every 0.8 s, so one timeout could outlast 1 s); a
// value read every 50 ms (RPM page) still gives up after about 1 s.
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
    obdValueMissCount[slot] = 0;
    return true;
  }

  obdValueMissCount[slot]++;

  unsigned long sinceGood = now - obdValueLastGoodMs[slot];

  if (obdValueLastGoodMs[slot] != 0 &&
      sinceGood < OBD_VALUE_HOLD_MAX_MS &&
      (sinceGood < OBD_VALUE_HOLD_MS || obdValueMissCount[slot] < OBD_VALUE_HOLD_MISSES))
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

// =====================================================
// Multi-PID requests
// =====================================================
//
// On CAN cars one mode 01 request may ask for up to 6 PIDs, and the ECU
// answers them all in one reply, e.g. 010C0D11 -> 41 0C A B 0D A 11 A.
// One round trip then brings back several values, so screens that show
// several values update each of them every cycle instead of in turns.
//
// Replies longer than 7 bytes come in several CAN frames, which the adapter
// prints (headers and spaces off) as a byte count, then numbered lines:
//   00A
//   0:410C1AF80D3C
//   1:112E0F45000000
// Shorter replies are one plain line ("410D3C10012C").
//
// Fallback: if a combined request never gives all its values in
// OBD_MULTI_PID_MAX_FAILURES tries in a row, the car or adapter doesn't
// support it: back to one PID per request until the next connect. Once it has
// worked, a failure is just a missed reading (the miss hold covers it).
// Timeouts and "car not answering" replies (obdReplyIsNoCar) don't count.
#define OBD_MULTI_PID_ENABLED true

const char *OBD_MULTI_ALL_IN_ONE = "010C0D11";   // RPM, speed, throttle (All-In-One fallback)
const char *OBD_MULTI_SPEED_MAF  = "010D10";       // speed, MAF (MPG, fuel range)
const unsigned long OBD_MULTI_TIMEOUT = 250;       // two frames + flow control
const int OBD_MULTI_PID_MAX_FAILURES = 3;

// Core 0 (poll task) only, reset on connect (initializeObdAdapter).
bool obdMultiPidDisabled = false;
bool obdMultiPidWorked = false;
int obdMultiPidFailures = 0;

// Response-count suffix state (see that section below), same rules.
bool obdResponseCountDisabled = false;
bool obdResponseCountWorked = false;
int obdResponseCountFailures = 0;

void resetObdMultiPid()
{
  obdMultiPidDisabled = false;
  obdMultiPidWorked = false;
  obdMultiPidFailures = 0;

  // The response-count suffix (below) is tried again on each connect too.
  obdResponseCountDisabled = false;
  obdResponseCountWorked = false;
  obdResponseCountFailures = 0;
}

bool useObdMultiPid()
{
  return OBD_MULTI_PID_ENABLED && !obdMultiPidDisabled;
}

bool isMultiPidCommand(const String &command)
{
  return command.startsWith("01") && command.length() > 4;
}

// Data bytes that follow each PID in a mode 01 reply; -1 = not one we read.
int obdPidDataBytes(int pid)
{
  switch (pid)
  {
    case 0x05: return 1;   // coolant
    case 0x0C: return 2;   // RPM
    case 0x0D: return 1;   // speed
    case 0x0F: return 1;   // intake air
    case 0x10: return 2;   // MAF
    case 0x11: return 1;   // throttle
    case 0x42: return 2;   // control module voltage
  }
  return -1;
}

bool isHexText(const String &text)
{
  for (unsigned int i = 0; i < text.length(); i++)
  {
    if (!isxdigit((unsigned char)text[i])) return false;
  }
  return text.length() > 0;
}

String pidHex(int pid)
{
  char text[3];
  snprintf(text, sizeof(text), "%02X", pid);
  return String(text);
}

// Parses a combined reply and feeds each value to the normal single-PID
// parser (parseObdResponse), so values, flags and the miss hold all work as
// before. Requested PIDs missing from the reply count as misses.
// Returns true when every requested PID came back.
bool parseMultiPidResponse(const String &command, const String &response)
{
  const int MAX_PIDS = 6;
  int requested[MAX_PIDS];
  bool found[MAX_PIDS];
  int requestedCount = 0;

  for (unsigned int i = 2; i + 1 < command.length() && requestedCount < MAX_PIDS; i += 2)
  {
    requested[requestedCount] = hexByteToInt(command.substring(i, i + 2));
    found[requestedCount] = false;
    requestedCount++;
  }

  // Split the reply into messages: plain single-frame lines are one message
  // each; a byte count line (or "0:") starts a multi-frame message that the
  // numbered lines after it add to.
  const int MAX_MESSAGES = 4;
  String messages[MAX_MESSAGES];
  int messageBytes[MAX_MESSAGES];   // from the byte count line, -1 = unknown
  int messageCount = 0;
  bool inMultiFrame = false;

  String text = response;
  text.toUpperCase();
  text.replace('\n', '\r');
  text.replace(">", "");

  int start = 0;
  while (start <= (int)text.length())
  {
    int end = text.indexOf('\r', start);
    if (end < 0) end = text.length();

    String line = text.substring(start, end);
    start = end + 1;

    line.replace(" ", "");
    if (line.length() == 0) continue;

    // Byte count line, e.g. "00A": a multi-frame message follows.
    if (line.length() == 3 && isHexText(line))
    {
      if (messageCount < MAX_MESSAGES)
      {
        messages[messageCount] = "";
        messageBytes[messageCount] = hexByteToInt(line);
        messageCount++;
        inMultiFrame = true;
      }
      continue;
    }

    // Numbered frame, e.g. "0:410C1AF80D3C".
    if (line.length() > 2 && line[1] == ':' && isxdigit((unsigned char)line[0]))
    {
      String data = line.substring(2);
      if (!isHexText(data)) continue;

      if ((line[0] == '0' && !inMultiFrame) || messageCount == 0)
      {
        if (messageCount >= MAX_MESSAGES) continue;
        messages[messageCount] = "";
        messageBytes[messageCount] = -1;
        messageCount++;
      }

      inMultiFrame = false;   // the next "0:" without a count is a new message
      messages[messageCount - 1] += data;
      continue;
    }

    // Plain single-frame reply. Anything else (NO DATA, errors) is skipped.
    inMultiFrame = false;
    if (isHexText(line) && line.length() % 2 == 0 && messageCount < MAX_MESSAGES)
    {
      messages[messageCount] = line;
      messageBytes[messageCount] = -1;
      messageCount++;
    }
  }

  // Walk each message: 41, then PID + its data bytes, repeated.
  for (int m = 0; m < messageCount; m++)
  {
    String data = messages[m];

    if (messageBytes[m] > 0 && (int)data.length() > messageBytes[m] * 2)
    {
      data = data.substring(0, messageBytes[m] * 2);   // drop frame padding
    }

    if (!data.startsWith("41")) continue;

    unsigned int pos = 2;
    while (pos + 2 <= data.length())
    {
      int pid = hexByteToInt(data.substring(pos, pos + 2));
      int bytes = obdPidDataBytes(pid);

      if (bytes < 0 || pos + 2 + bytes * 2 > data.length()) break;

      int index = -1;
      for (int r = 0; r < requestedCount; r++)
      {
        if (requested[r] == pid) index = r;
      }
      if (index < 0) break;   // not something we asked for: stop trusting it

      String single = "41" + data.substring(pos, pos + 2 + bytes * 2);
      parseObdResponse("01" + pidHex(pid), single);
      found[index] = true;

      pos += 2 + bytes * 2;
    }
  }

  bool all = true;

  for (int r = 0; r < requestedCount; r++)
  {
    if (!found[r])
    {
      all = false;
      parseObdResponse("01" + pidHex(requested[r]), "");   // a miss for the hold
    }
  }

  return all;
}

// True when a reply says the car isn't answering at all (ignition off,
// no bus) rather than that a request format isn't supported. Such replies,
// and timeouts, don't count against multi-PID / the suffix, so connecting
// before starting the car doesn't switch them off for the whole drive.
bool obdReplyIsNoCar(const String &response)
{
  if (response.length() == 0) return true;   // timeout: could be anything

  String upper = response;
  upper.toUpperCase();

  return upper.indexOf("NO DATA") >= 0 ||
         upper.indexOf("UNABLE") >= 0 ||
         upper.indexOf("CAN ERROR") >= 0 ||
         upper.indexOf("BUS") >= 0 ||
         upper.indexOf("STOPPED") >= 0;
}

// =====================================================
// Response-count suffix
// =====================================================
//
// "010C1" instead of "010C": the trailing 1 tells the adapter one answer is
// expected, so it replies as soon as the car answers instead of waiting
// (ATST0A, ~40 ms) for other modules. Used on single-PID mode 01 requests
// only; combined requests are left alone until they are tested, because a
// reply split over several frames might count as more than one answer.
//
// Fallback like multi-PID: if suffixed requests never give a reading in
// OBD_RESPONSE_COUNT_MAX_FAILURES tries in a row (some clone adapters
// answer "?"), plain requests until the next connect.
#define OBD_RESPONSE_COUNT_ENABLED true

const int OBD_RESPONSE_COUNT_MAX_FAILURES = 3;

// The command as sent: single mode 01 PIDs get the suffix when enabled.
// Parsing always uses the plain command.
String obdCommandToSend(const String &command)
{
  if (OBD_RESPONSE_COUNT_ENABLED && !obdResponseCountDisabled &&
      command.length() == 4 && command.startsWith("01"))
  {
    return command + "1";
  }
  return command;
}

void noteResponseCountResult(const String &sent, bool gotReading, const String &response)
{
  if (gotReading)
  {
    obdResponseCountWorked = true;
    obdResponseCountFailures = 0;
    return;
  }

  if (obdResponseCountWorked) return;   // works here; this was just a miss
  if (obdReplyIsNoCar(response)) return;   // car not answering: says nothing

  if (++obdResponseCountFailures >= OBD_RESPONSE_COUNT_MAX_FAILURES)
  {
    obdResponseCountDisabled = true;
    Serial.print("OBD response-count suffix (");
    Serial.print(sent);
    Serial.println(") not supported here; using plain requests");
  }
}

// Combined request done: track whether this car / adapter supports it.
void noteMultiPidResult(const String &command, bool allValues, const String &response)
{
  if (allValues)
  {
    obdMultiPidWorked = true;
    obdMultiPidFailures = 0;
    return;
  }

  if (obdMultiPidWorked) return;   // it works here; this was just a miss
  if (obdReplyIsNoCar(response)) return;   // car not answering: says nothing

  if (++obdMultiPidFailures >= OBD_MULTI_PID_MAX_FAILURES)
  {
    obdMultiPidDisabled = true;
    Serial.print("OBD multi-PID ");
    Serial.print(command);
    Serial.println(" not supported here; using one PID per request");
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

    // All four values in one request when the car supports it.
    if (useObdMultiPid()) return OBD_MULTI_ALL_IN_ONE;

    // Otherwise one PID at a time. RPM in slots 0 and 2, speed and
    // throttle in slots 1 and 3. (Intake air is no longer on this page.)
    if (allInOnePollStep % 2 == 0) return "010C";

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
    if (useObdMultiPid()) return OBD_MULTI_SPEED_MAF;   // both at once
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

  // RPM, speed, throttle, and MAF should feel live (also when combined).
  if (command == "010C" || command == "010D" || command == "0111" || command == "0110" ||
      isMultiPidCommand(command))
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
  if (isMultiPidCommand(command))
  {
    return OBD_MULTI_TIMEOUT;
  }

  if (command == "010C" || command == "010D" || command == "0111" || command == "0110")
  {
    return OBD_FAST_TIMEOUT;
  }

  return OBD_SLOW_TIMEOUT;   // coolant, intake air, 0142
}

void pollObdLiveData()
{
  if (!bleConnected || !obdReady || !obdInitDone || !obdCharacteristic)
  {
    return;
  }

  // Do not keep polling OBD while inside menus/settings.
  if (!isGaugeScreen())
  {
    return;
  }

  // RPM / Speed page listening to the car's broadcast: no requests (the adapter is
  // monitoring and can't answer them meanwhile).
  if (canListenActive)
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

  if (!bleClient || !bleClient.isConnected())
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

  // Sent with the response-count suffix when possible ("010C1"); parsed
  // with the plain command.
  String sent = obdCommandToSend(command);
  String response = sendObdCommand(sent, getCurrentGaugeObdTimeout(command));

  if (obdCommandAbortedForTouch)
  {
    return;
  }

  bool freshReading;

  if (isMultiPidCommand(command))
  {
    freshReading = parseMultiPidResponse(command, response);
    noteMultiPidResult(command, freshReading, response);
  }
  else
  {
    freshReading = parseObdResponse(command, response);

    if (sent != command)
    {
      noteResponseCountResult(sent, freshReading, response);
    }
  }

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

  if (currentScreen == SCREEN_ALL_IN_ONE && !isMultiPidCommand(command))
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

