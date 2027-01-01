// Part of Blueline_One (see the tab order note at the top of Blueline_One.ino).

// =====================================================
// CAN sniff (debug, Serial Monitor)
// =====================================================
//
// Listens to all CAN traffic on the OBD port for a few seconds and prints a
// summary per message ID, to find which message carries a value the car does
// not offer as a standard PID (e.g. headlights / dash dimmer on the ND).
//
// Type in the Serial Monitor (115200, line ending "Newline" or "Both"):
//   sniff <seconds> <label> [id=<one CAN ID>]
//   e.g.  sniff 10 lights_off
//         sniff 10 lights_on id=09A
//
// While it runs, normal polling is paused (gauges hold, then show "--").
// Without id= the adapter can only pass on part of a busy bus over BLE; when
// its buffer fills (BUFFER FULL) monitoring is restarted. With id= only that
// message passes (ATCRA), so every frame of it arrives, and the summary also
// lists every value each byte took. The LELink takes exact IDs only: a
// wildcard (ATCRA 09X) is answered "?".
// Afterwards the filter is cleared with ATAR; if the adapter refuses that,
// it is reset (ATD) and set up again like at connect.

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

// Filtered runs: every value seen per byte (bit v of canSniffByteValues[b]
// set = byte b was v at least once).
uint32_t canSniffByteValues[8][8];   // 8 bytes x 256 bits

void canSniffNoteByteValues(const uint8_t *data, uint8_t len)
{
  for (int b = 0; b < len; b++)
  {
    canSniffByteValues[b][data[b] >> 5] |= (1UL << (data[b] & 31));
  }
}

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

  // A frame cut short (the adapter's buffer filled mid-line) is shorter than
  // the ones before it: ignore it rather than record half a frame. A longer
  // one means the first was the cut one, so it takes over.
  if (entry->count > 0 && len < entry->len)
  {
    return;
  }
  if (len > entry->len)
  {
    memcpy(entry->first, data, len);
    memcpy(entry->last, data, len);
    entry->len = len;
    entry->changedMask = 0;
  }

  if (canSniffFilter[0] != '\0' && id == strtoul(canSniffFilter, nullptr, 16))
  {
    canSniffNoteByteValues(data, len);
  }

  for (int b = 0; b < len && b < entry->len; b++)
  {
    if (data[b] != entry->last[b]) entry->changedMask |= (1 << b);
  }

  memcpy(entry->last, data, len);
  entry->len = len;
  entry->count++;
}

// Clears an ATCRA receive filter, back to receiving the answers to our own
// requests (left filtered, the adapter drops every normal OBD reply).
// If the adapter refuses ATAR, its settings are reset (ATD) and set up again
// as initializeObdAdapter does; the protocol is found again on the next
// request. Returns false in that case.
bool clearCanReceiveFilter()
{
  String reply = sendObdCommand("ATAR", 300);

  if (reply.indexOf("OK") >= 0)
  {
    return true;
  }

  Serial.println("ATAR refused, resetting the adapter settings");
  resetObdAdapterSettings();
  return false;
}

// Same settings as initializeObdAdapter, from the adapter's defaults (which
// also clears every receive filter).
void resetObdAdapterSettings()
{
  sendObdCommand("ATD", 700);
  sendObdCommand("ATE0", 300);
  sendObdCommand("ATL0", 300);
  sendObdCommand("ATS0", 300);
  sendObdCommand("ATH0", 300);
  sendObdCommand("ATAT1", 300);
  sendObdCommand("ATST0A", 300);
  sendObdCommand("ATSP0", 450);
}

// Stops ATMA monitoring (core 0): any character stops it; wait for the
// prompt, then drop whatever arrived. No CR: that would repeat the last
// command (ATMA) and start monitoring again.
void stopObdMonitor()
{
  sendObdCommandRaw("X", false);
  unsigned long stopStart = millis();
  while (millis() - stopStart < 1000 && !obdRxHasPrompt())
  {
    vTaskDelay(pdMS_TO_TICKS(5));
  }
  clearObdRxBuffer();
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
  memset(canSniffByteValues, 0, sizeof(canSniffByteValues));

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

  stopObdMonitor();

  if (canSniffFilter[0] != '\0')
  {
    clearCanReceiveFilter();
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

  // Filtered run: every value each byte took (the light bits show up as a
  // byte that holds one value per switch position).
  int filteredEntry = -1;
  for (int i = 0; i < canSniffEntryCount && canSniffFilter[0] != '\0'; i++)
  {
    if (canSniffEntries[i].id == strtoul(canSniffFilter, nullptr, 16)) filteredEntry = i;
  }

  if (filteredEntry >= 0)
  {
    Serial.print("Values seen per byte of ");
    Serial.print(canSniffFilter);
    Serial.println(":");

    for (int b = 0; b < canSniffEntries[filteredEntry].len; b++)
    {
      int seen = 0;
      for (int v = 0; v < 256; v++)
      {
        if (canSniffByteValues[b][v >> 5] & (1UL << (v & 31))) seen++;
      }

      Serial.print("  byte ");
      Serial.print(b);
      Serial.print(": ");

      if (seen > 16)
      {
        Serial.print(seen);
        Serial.println(" different values (counter / sensor)");
        continue;
      }

      for (int v = 0; v < 256; v++)
      {
        if (canSniffByteValues[b][v >> 5] & (1UL << (v & 31)))
        {
          printHexByte((uint8_t)v);
          Serial.print(' ');
        }
      }
      Serial.println();
    }
  }

  Serial.println("=== END CAN SNIFF ===");
  Serial.println();
}

// =====================================================
// obd <request> (debug, Serial Monitor)
// =====================================================
//
// Sends one request typed in the Serial Monitor and prints the reply, e.g.
//   obd 0140    supported PIDs 41-60
//   obd 0149    accelerator pedal position D
//   obd ATRV    adapter commands work too
// Runs on core 0 between polls, like sniff; the reply is printed by
// sendObdCommand ("OBD 0149 => 41 49 ...").

volatile bool obdTestPending = false;   // set last by loop(), after the text
char obdTestCommand[24] = "";

void pollObdTest()
{
  if (!obdTestPending) return;

  obdTestPending = false;

  if (!bleConnected || !obdReady || !obdInitDone)
  {
    Serial.println("obd: not connected to the OBD adapter");
    return;
  }

  stopPedalListen();
  stopCanListen();   // the adapter can't answer while monitoring; it starts again afterwards

  String reply = sendObdCommand(String(obdTestCommand), 1000);

  if (reply.length() == 0)
  {
    Serial.println("obd: no reply");
  }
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

  stopPedalListen();
  stopCanListen();   // RPM / Speed page listening; it starts again afterwards
  runCanSniff(seconds);
}

// =====================================================
// CAN listen: RPM and Speed pages read the car's own broadcast
// =====================================================
//
// The ND's engine computer broadcasts CAN ID 0x202 with RPM, speed and
// accelerator pedal, about 100 times a second on an ND2 (README.md has the
// byte table). On the RPM and Speed pages the adapter monitors just
// that ID (ATCRA 202 + ATMA) the whole time, instead of being asked for
// 010C / 010D about 10 times a second: readings arrive far more often and are
// fresher, and speed comes in 0.01 km/h steps instead of whole km/h.
//
// Leaving the page stops monitoring and clears the filter (ATAR); normal
// requests continue. If no 0x202 frames arrive within CAN_LISTEN_NO_FRAME_MS
// (another car, an adapter that can't filter), the page falls back to
// requests and tries listening again after CAN_LISTEN_RETRY_MS. After
// CAN_LISTEN_MAX_FAILS such failures while the car answered requests (so
// it was on), it stays on requests until the next connection.

const unsigned long CAN_LISTEN_NO_FRAME_MS = 500;
const unsigned long CAN_LISTEN_RETRY_MS = 10000;
const int CAN_LISTEN_MAX_FAILS = 3;

unsigned long canListenStartMs = 0;
unsigned long canListenLastFrameMs = 0;
unsigned long canListenFailMs = 0;
bool canListenWaitingRetry = false;
int canListenFails = 0;
bool canListenEverWorked = false;
String canListenPending = "";

// New connection: the adapter was set up again (ATZ clears any filter).
void resetCanListen()
{
  canListenActive = false;
  canListenWaitingRetry = false;
  canListenFails = 0;
  canListenEverWorked = false;
  canFrameIntervalHasValue = false;
  canListenPending = "";
  fastBleRequestMs = 0;
  resetPedalListen();
}

bool canListenWanted()
{
  return CAN_LISTEN_ENABLED && !demoMode && !pedalListenActive &&
         (currentScreen == SCREEN_RPM || currentScreen == SCREEN_SPEED ||
          currentScreen == SCREEN_ALL_IN_ONE) &&
         canListenFails < CAN_LISTEN_MAX_FAILS;
}

// Back to normal requests: filter off (ATAR, or a reset if refused),
// formatted replies, no headers.
void restoreAfterCanListen()
{
  clearCanReceiveFilter();
  sendObdCommand("ATCAF1", 300);
  sendObdCommand("ATH0", 300);
}

bool startCanListen()
{
  bool ok = sendObdCommand("ATH1", 300).indexOf("OK") >= 0 &&     // ID on each line
            sendObdCommand("ATCAF0", 300).indexOf("OK") >= 0 &&   // raw 8 data bytes
            sendObdCommand("ATCRA202", 300).indexOf("OK") >= 0;   // only 0x202

  if (!ok)
  {
    Serial.println("CAN listen: adapter refused the setup");
    restoreAfterCanListen();
    return false;
  }

  clearObdRxBuffer();
  canListenPending = "";
  canListenStartMs = millis();
  canListenLastFrameMs = 0;
  hasLivePedal = false;   // until the first frame
  canFrameIntervalHasValue = false;
  sendObdCommandRaw("ATMA");
  canListenActive = true;
  obdLiveDataChanged = true;   // latency label: "-- ms"

  Serial.println("CAN listen: RPM and speed from 0x202");
  return true;
}

void stopCanListen()
{
  if (!canListenActive)
  {
    return;
  }

  canListenActive = false;
  canListenPending = "";

  if (bleConnected && obdReady)
  {
    stopObdMonitor();
    restoreAfterCanListen();
  }

  lastObdPollTime = 0;         // first request right away
  obdLiveDataChanged = true;   // latency label back to the round trip
  Serial.println("CAN listen: stopped");
}

// No frames (or the setup was refused): requests take over for a while.
// Counted only while 010C / 010D were answering recently, so a car that is
// off (nothing on the bus, no answers either) doesn't use up the tries.
void canListenFailed()
{
  canListenWaitingRetry = true;
  canListenFailMs = millis();

  unsigned long now = millis();
  bool carAnswering =
    (obdValueLastGoodMs[1] != 0 && now - obdValueLastGoodMs[1] < 5000) ||   // RPM
    (obdValueLastGoodMs[2] != 0 && now - obdValueLastGoodMs[2] < 5000);     // speed

  if (!canListenEverWorked && carAnswering)
  {
    canListenFails++;

    if (canListenFails >= CAN_LISTEN_MAX_FAILS)
    {
      Serial.println("CAN listen: no 0x202 on this car, using requests");
    }
  }
}

// One monitor line, headers on, spaces off: "202" + 8 bytes in hex,
// e.g. "2020CCB00000019F9". RPM = bytes 0-1 / 4, speed km/h = bytes 2-3 / 100,
// accelerator pedal = bytes 4-5 / 64 = 0-1000 (0.0-100.0 %).
void canListenParseFrame(String line)
{
  line.replace(" ", "");

  if (line.length() != 19 || !line.startsWith("202"))
  {
    return;
  }

  uint8_t data[8];

  for (int b = 0; b < 8; b++)
  {
    int hi = hexDigitValue(line[3 + b * 2]);
    int lo = hexDigitValue(line[4 + b * 2]);
    if (hi < 0 || lo < 0) return;
    data[b] = (uint8_t)((hi << 4) | lo);
  }

  int rpm = ((data[0] << 8) | data[1]) / 4;
  float speedKph = ((data[2] << 8) | data[3]) / 100.0f;
  int pedalPermille = ((data[4] << 8) | data[5]) / 64;

  if (rpm > 12000 || speedKph > 300.0f || pedalPermille > 1000)
  {
    return;
  }

  unsigned long now = millis();

  // Average time between frames, for the latency label (x8 fixed point,
  // avg += (sample - avg) / 8 like the request round trip).
  if (canListenLastFrameMs != 0)
  {
    uint32_t sampleX8 = (uint32_t)(now - canListenLastFrameMs) * 8;

    if (!canFrameIntervalHasValue)
    {
      canFrameIntervalAvgX8 = sampleX8;
      canFrameIntervalHasValue = true;
    }
    else
    {
      int32_t avg = (int32_t)canFrameIntervalAvgX8;
      avg += ((int32_t)sampleX8 - avg) / 8;
      canFrameIntervalAvgX8 = (uint32_t)avg;
    }
  }

  canListenLastFrameMs = now;
  canListenEverWorked = true;
  canListenFails = 0;

  // Speed page: redraw only when the number on it changes (the page is
  // rebuilt for each redraw; speed changes far slower than the frames arrive).
  bool speedShownChanged = !hasLiveSpeed ||
                           shownSpeedFromKph(speedKph) != shownSpeedFromKph(liveSpeedKphExact);

  liveRpm = rpm;
  hasLiveRpm = true;
  lastRpmUpdateMs = now;
  obdValueLastGoodMs[1] = now;   // same hold bookkeeping as a 010C reply
  obdValueMissCount[1] = 0;

  liveSpeedKph = (int)(speedKph + 0.5f);
  liveSpeedKphExact = speedKph;
  hasLiveSpeed = true;
  obdValueLastGoodMs[2] = now;   // and as a 010D reply
  obdValueMissCount[2] = 0;

  livePedalPermille = pedalPermille;
  hasLivePedal = true;

  // At least once a second anyway, so the latency label keeps up.
  static unsigned long lastSpeedPageRedrawMs = 0;

  if (currentScreen != SCREEN_SPEED || speedShownChanged ||
      now - lastSpeedPageRedrawMs >= 1000)
  {
    lastSpeedPageRedrawMs = now;
    obdLiveDataChanged = true;   // loop() redraws on core 1
  }
}

// Core 0, inside the link guard, every pass of the poll task.
void pollCanListen()
{
  if (!bleConnected || !obdReady || !obdInitDone ||
      !obdCharacteristic || obdLinkLost)
  {
    canListenActive = false;   // link gone; the adapter is set up again on connect
    return;
  }

  if (!canListenWanted())
  {
    stopCanListen();
    return;
  }

  unsigned long now = millis();

  if (!canListenActive)
  {
    if (canListenWaitingRetry && now - canListenFailMs < CAN_LISTEN_RETRY_MS)
    {
      return;   // 010C requests meanwhile
    }

    canListenWaitingRetry = false;

    if (!startCanListen())
    {
      canListenFailed();
    }
    return;
  }

  canListenPending += obdRxTake();

  int cut;
  while ((cut = canListenPending.indexOf('\r')) >= 0)
  {
    String line = canListenPending.substring(0, cut);
    canListenPending.remove(0, cut + 1);
    line.trim();

    if (line.length() > 0)
    {
      canListenParseFrame(line);
    }
  }

  // The adapter stopped by itself (BUFFER FULL, CAN ERROR): its prompt is
  // back. Start monitoring again.
  if (canListenPending.indexOf('>') >= 0)
  {
    canListenPending = "";
    clearObdRxBuffer();
    sendObdCommandRaw("ATMA");
  }

  // A line that never ends is junk; don't let it grow forever.
  if (canListenPending.length() > 128)
  {
    canListenPending = "";
  }

  unsigned long quietMs = now - (canListenLastFrameMs != 0 ? canListenLastFrameMs : canListenStartMs);

  if ((long)quietMs > (long)CAN_LISTEN_NO_FRAME_MS)
  {
    Serial.println("CAN listen: no 0x202 frames, back to 010C requests");
    stopCanListen();
    canListenFailed();
  }
}

// =====================================================
// Pedal listen: Pedals page reads clutch, brake and gas broadcasts
// =====================================================
//
// Three CAN IDs, only while the Pedals page is shown (table from one owner's
// 2020/2021 ND2: github.com/gitgc/mx5-miata-nd2-obd-can):
//   0x202  gas,    bytes 4-5 / 64 = 0-1000
//   0x078  brake,  pressure: low half of byte 3 + byte 4, up to 50/s
//   0x050  clutch, byte 3: 2 = pressed, 1 = released, about 10/s
//
// Ways to listen, best first. When one doesn't work, the next is tried:
//   L  list:  exactly these three IDs together (STFAP + STM, STN adapters)
//   M  mask:  these three and 61 other possible IDs (ATCM585 + ATCF000)
//   P  pair:  brake + clutch together (ATCM7D7 + ATCF050), then gas
//   T  turns: one exact ID after the other (ATCRA), the slowest
// Why a way was given up (shown with Settings -> LATENCY on):
//   R  the adapter refused the command      O  too much traffic for it
//   X  a pedal didn't arrive                N  nothing arrived at all
// R and O last until the next connection, X and N until the page is left.
// No frames any way (car off, another car): "---" and a new try after
// PEDAL_RETRY_MS.
//
// Leaving the page puts the adapter back and, if a filter for several IDs
// was used, checks with one normal request that it is really gone; if not,
// the adapter is reset, so the other pages never inherit it.

#define PEDAL_WAY_LIST  0
#define PEDAL_WAY_MASK  1
#define PEDAL_WAY_PAIR  2
#define PEDAL_WAY_TURNS 3
#define PEDAL_WAY_COUNT 4

const char *const PEDAL_CAN_ID[PEDAL_COUNT] = {"050", "078", "202"};
const uint8_t PEDAL_BIT_CLUTCH = 1 << PEDAL_CLUTCH;
const uint8_t PEDAL_BIT_BRAKE = 1 << PEDAL_BRAKE;
const uint8_t PEDAL_BIT_GAS = 1 << PEDAL_GAS;
const uint8_t PEDAL_BIT_PAIR = PEDAL_BIT_BRAKE | PEDAL_BIT_CLUTCH;

// Pedals waited for in each turn.
const uint8_t PEDAL_PAIR_ORDER[] = {PEDAL_BIT_GAS, PEDAL_BIT_PAIR};
const uint8_t PEDAL_TURN_ORDER[] = {PEDAL_BIT_GAS, PEDAL_BIT_BRAKE, PEDAL_BIT_GAS,
                                    PEDAL_BIT_BRAKE, PEDAL_BIT_CLUTCH};

const unsigned long PEDAL_FIRST_FRAME_MS = 700;   // L, M: nothing at all for this long
const unsigned long PEDAL_MISSING_MS = 1500;      // L, M: one pedal missing for this long
const unsigned long PEDAL_TURN_MS = 250;          // P, T: longest wait in one turn
const unsigned long PEDAL_PAIR_QUIET_MS = 1500;   // P: nothing at all for this long
const unsigned long PEDAL_TURNS_QUIET_MS = 3000;  // T: nothing at all for this long
const int PEDAL_MISSING_ROUNDS = 3;               // P, T: rounds without one of the pedals
const unsigned long PEDAL_STALE_ALL_MS = 1000;    // then "---"
const unsigned long PEDAL_STALE_TURNS_MS = 4000;
const unsigned long PEDAL_RETRY_MS = 5000;
const unsigned long PEDAL_STATS_MS = 2000;
const int PEDAL_OVERFLOW_MAX = 4;                 // in one PEDAL_STATS_MS window

// Core 0 only.
String pedalPending = "";
unsigned long pedalStartMs = 0;
unsigned long pedalFrameMs[PEDAL_COUNT] = {0, 0, 0};   // 0 = none since listening started
unsigned long pedalAnyFrameMs = 0;
unsigned long pedalStatsMs = 0;
int pedalStatsFrames[PEDAL_COUNT] = {0, 0, 0};
int pedalOverflows = 0;
int pedalTurnIndex = 0;
unsigned long pedalTurnStartMs = 0;
uint8_t pedalTurnGot = 0;         // pedals received in this turn
uint8_t pedalRoundsGot = 0;       // ... and since this way of listening started
int pedalTurnRounds = 0;
bool pedalFilterUsed = false;     // several IDs at once: to undo and check when leaving
bool pedalListUsed = false;
bool pedalMissingOk = false;      // a pedal is missing in TURNS too: this car doesn't send it
bool pedalSawFrames = false;      // on this visit: the car is on
bool pedalWaitingRetry = false;
unsigned long pedalFailMs = 0;

void clearPedalPageValues()
{
  for (int i = 0; i < PEDAL_COUNT; i++)
  {
    pedalPageValid[i] = false;
    pedalPagePermille[i] = 0;
  }
}

// Forgets why ways were given up; all = also the lasting reasons.
void clearPedalWays(bool all)
{
  for (int i = 0; i < PEDAL_WAY_COUNT; i++)
  {
    if (all || pedalWayFail[i] == 'X' || pedalWayFail[i] == 'N') pedalWayFail[i] = 0;
  }
}

// New connection: the adapter was set up again (ATZ clears any filter).
void resetPedalListen()
{
  pedalListenActive = false;
  pedalFilterUsed = false;
  pedalListUsed = false;
  pedalMissingOk = false;
  pedalWaitingRetry = false;
  pedalPending = "";
  clearPedalWays(true);
}

bool pedalWayTakesTurns()
{
  return pedalListenWay == PEDAL_WAY_PAIR || pedalListenWay == PEDAL_WAY_TURNS;
}

int pedalTurnsInRound()
{
  return pedalListenWay == PEDAL_WAY_PAIR ? (int)sizeof(PEDAL_PAIR_ORDER)
                                          : (int)sizeof(PEDAL_TURN_ORDER);
}

uint8_t pedalTurnWanted()
{
  return pedalListenWay == PEDAL_WAY_PAIR ? PEDAL_PAIR_ORDER[pedalTurnIndex]
                                          : PEDAL_TURN_ORDER[pedalTurnIndex];
}

// One monitor line, headers on, spaces off: ID + data bytes in hex.
void pedalParseFrame(const String &line)
{
  int pedal = -1;

  for (int i = 0; i < PEDAL_COUNT; i++)
  {
    if (line.startsWith(PEDAL_CAN_ID[i])) pedal = i;
  }

  // 0x202 and 0x078 need bytes 0-5 / 0-4, 0x050 bytes 0-3.
  const int length = line.length();
  if (pedal < 0 || length > 19 || (length - 3) % 2 != 0) return;

  const int bytes = (length - 3) / 2;
  const int needed = pedal == PEDAL_GAS ? 6 : (pedal == PEDAL_BRAKE ? 5 : 4);
  if (bytes < needed) return;

  uint8_t data[8];

  for (int b = 0; b < bytes; b++)
  {
    int hi = hexDigitValue(line[3 + b * 2]);
    int lo = hexDigitValue(line[4 + b * 2]);
    if (hi < 0 || lo < 0) return;
    data[b] = (uint8_t)((hi << 4) | lo);
  }

  int permille;

  if (pedal == PEDAL_GAS)
  {
    permille = ((data[4] << 8) | data[5]) / 64;
    if (permille > 1000) return;
  }
  else if (pedal == PEDAL_BRAKE)
  {
    int raw = ((data[3] & 0x0F) << 8) | data[4];
    permille = constrain((raw - PEDAL_BRAKE_RAW_ZERO) * 1000 /
                         (PEDAL_BRAKE_RAW_FULL - PEDAL_BRAKE_RAW_ZERO), 0, 1000);
  }
  else
  {
    if (data[3] != 1 && data[3] != 2) return;   // not the clutch switch we know
    permille = data[3] == 2 ? 1000 : 0;
  }

  unsigned long now = millis();
  pedalFrameMs[pedal] = now;
  pedalAnyFrameMs = now;
  pedalSawFrames = true;
  pedalStatsFrames[pedal]++;
  pedalTurnGot |= 1 << pedal;
  pedalRoundsGot |= 1 << pedal;

  if (!pedalPageValid[pedal] || pedalPagePermille[pedal] != permille)
  {
    pedalPagePermille[pedal] = permille;
    pedalPageValid[pedal] = true;
    obdLiveDataChanged = true;   // loop() redraws on core 1
  }
}

// Asked twice before it counts as refused: the character that stops
// monitoring can end up in front of the next command and spoil it.
bool pedalAdapterOk(const char *command)
{
  return sendObdCommand(command, 300).indexOf("OK") >= 0 ||
         sendObdCommand(command, 300).indexOf("OK") >= 0;
}

bool pedalSendMonitor()
{
  clearObdRxBuffer();
  pedalPending = "";
  return sendObdCommandRaw(pedalListenWay == PEDAL_WAY_LIST ? "STM" : "ATMA");
}

// Filter for the current turn, then monitoring.
bool startPedalTurn()
{
  const uint8_t wanted = pedalTurnWanted();
  bool ok;

  if (wanted == PEDAL_BIT_PAIR)
  {
    pedalFilterUsed = true;
    ok = pedalAdapterOk("ATCM7D7") && pedalAdapterOk("ATCF050");
  }
  else
  {
    ok = pedalAdapterOk(wanted == PEDAL_BIT_GAS ? "ATCRA202" :
                        (wanted == PEDAL_BIT_BRAKE ? "ATCRA078" : "ATCRA050"));
  }

  if (!ok) return false;

  pedalTurnGot = 0;
  pedalTurnStartMs = millis();
  return pedalSendMonitor();
}

// Filters for the current way, then monitoring. false = refused.
bool startPedalWay()
{
  pedalTurnIndex = 0;
  pedalTurnRounds = 0;
  pedalRoundsGot = 0;

  if (pedalListenWay == PEDAL_WAY_LIST)
  {
    if (!pedalAdapterOk("STFCP")) return false;   // not an STN adapter

    pedalFilterUsed = true;
    pedalListUsed = true;
    return pedalAdapterOk("STFAP202,7FF") && pedalAdapterOk("STFAP078,7FF") &&
           pedalAdapterOk("STFAP050,7FF") && pedalSendMonitor();
  }

  if (pedalListenWay == PEDAL_WAY_MASK)
  {
    pedalFilterUsed = true;   // even if only half of it is accepted
    return pedalAdapterOk("ATCM585") && pedalAdapterOk("ATCF000") && pedalSendMonitor();
  }

  if (pedalListenWay == PEDAL_WAY_PAIR)
  {
    // Ask for the pair's filter now, so a refusal shows before the first turn.
    pedalFilterUsed = true;
    if (!pedalAdapterOk("ATCM7D7") || !pedalAdapterOk("ATCF050")) return false;
  }

  return startPedalTurn();
}

// Adapter back to normal requests. Called with monitoring already stopped.
void restoreAfterPedalListen()
{
  if (pedalListUsed) sendObdCommand("STFCP", 300);
  pedalListUsed = false;
  restoreAfterCanListen();

  if (!pedalFilterUsed) return;
  pedalFilterUsed = false;

  // A filter left behind would hide every normal reply on the other pages.
  if (sendObdCommand("0100", 500).indexOf("4100") >= 0) return;

  Serial.println("Pedal listen: no normal reply, resetting the adapter settings");
  resetObdAdapterSettings();

  // The reset forgot the car's protocol; find it again if the car is on.
  if (!pedalSawFrames || sendObdCommand("0100", 2000).indexOf("4100") >= 0) return;

  Serial.println("Pedal listen: still no normal reply, restarting the adapter");
  sendObdCommand("ATZ", 1000);
  resetObdAdapterSettings();
  sendObdCommand("0100", 2000);
}

void stopPedalListen()
{
  if (!pedalListenActive) return;

  if (bleConnected && obdReady)
  {
    stopObdMonitor();
    restoreAfterPedalListen();
  }

  pedalListenActive = false;   // last: until here nothing else may use the adapter
  pedalPending = "";
  clearPedalPageValues();
  lastObdPollTime = 0;
  obdLiveDataChanged = true;
  Serial.println("Pedal listen: stopped");
}

void pedalListenFailed(const char *reason)
{
  Serial.print("Pedal listen: ");
  Serial.println(reason);
  pedalWaitingRetry = true;
  pedalFailMs = millis();
}

// Starts the best way that hasn't been given up. false = none left, adapter
// back to normal.
bool startPedalListen()
{
  pedalAnyFrameMs = 0;
  pedalOverflows = 0;

  for (int i = 0; i < PEDAL_COUNT; i++)
  {
    pedalFrameMs[i] = 0;
    pedalStatsFrames[i] = 0;
    pedalFramesPerSec[i] = 0;
  }

  if (pedalAdapterOk("ATH1") && pedalAdapterOk("ATCAF0"))   // ID on each line, raw bytes
  {
    for (int way = 0; way < PEDAL_WAY_COUNT; way++)
    {
      if (pedalWayFail[way] != 0) continue;

      pedalListenWay = way;

      if (startPedalWay())
      {
        pedalStartMs = millis();
        pedalStatsMs = pedalStartMs;
        pedalListenActive = true;
        obdLiveDataChanged = true;
        Serial.print("Pedal listen: way ");
        Serial.println(PEDAL_WAY_LETTERS[way]);
        return true;
      }

      // Turns only use what the 4-in-1 page uses too: a refusal there is a
      // hiccup, not a lasting answer.
      pedalWayFail[way] = way == PEDAL_WAY_TURNS ? 'N' : 'R';

      if (way == PEDAL_WAY_LIST && pedalListUsed)
      {
        sendObdCommand("STFCP", 300);   // drop a half-made list
      }
    }
  }

  restoreAfterPedalListen();
  return false;
}

void pedalListenGiveUp(const char *reason)
{
  pedalListenActive = false;
  clearPedalPageValues();
  clearPedalWays(false);
  pedalListenFailed(reason);
  obdLiveDataChanged = true;
}

// Gives up the current way for this reason and starts the next one.
void nextPedalWay(char why)
{
  Serial.print("Pedal listen: next way, reason ");
  Serial.println(why);
  pedalWayFail[pedalListenWay] = why;
  stopObdMonitor();

  if (pedalListUsed)
  {
    sendObdCommand("STFCP", 300);
    pedalListUsed = false;
  }
  clearCanReceiveFilter();

  if (!startPedalListen())
  {
    pedalListenGiveUp("adapter refused the setup");
  }
}

// L, M: everything arrives by itself; watch for trouble.
void checkPedalsTogether(unsigned long now)
{
  if (pedalOverflows >= PEDAL_OVERFLOW_MAX)
  {
    nextPedalWay('O');
    return;
  }

  if (now - (pedalAnyFrameMs != 0 ? pedalAnyFrameMs : pedalStartMs) > PEDAL_FIRST_FRAME_MS)
  {
    nextPedalWay('N');
    return;
  }

  for (int i = 0; i < PEDAL_COUNT && !pedalMissingOk; i++)
  {
    if (now - (pedalFrameMs[i] != 0 ? pedalFrameMs[i] : pedalStartMs) > PEDAL_MISSING_MS)
    {
      nextPedalWay('X');
      return;
    }
  }
}

// P, T: move on once this turn's pedals arrived.
void checkPedalTurn(unsigned long now)
{
  const bool pair = pedalListenWay == PEDAL_WAY_PAIR;

  if (now - (pedalAnyFrameMs != 0 ? pedalAnyFrameMs : pedalStartMs) >
      (pair ? PEDAL_PAIR_QUIET_MS : PEDAL_TURNS_QUIET_MS))
  {
    if (pair)
    {
      nextPedalWay('N');
      return;
    }

    stopObdMonitor();
    restoreAfterPedalListen();
    pedalListenGiveUp("no pedal data, trying again later");
    return;
  }

  const uint8_t wanted = pedalTurnWanted();

  if ((pedalTurnGot & wanted) != wanted && now - pedalTurnStartMs <= PEDAL_TURN_MS)
  {
    return;
  }

  pedalTurnIndex = (pedalTurnIndex + 1) % pedalTurnsInRound();

  if (pedalTurnIndex == 0 && ++pedalTurnRounds == PEDAL_MISSING_ROUNDS && !pedalMissingOk &&
      pedalRoundsGot != (PEDAL_BIT_PAIR | PEDAL_BIT_GAS))
  {
    if (pair)
    {
      nextPedalWay('X');
      return;
    }

    // The filters weren't the problem: this car doesn't send that pedal.
    // Start over with the best way for the others.
    Serial.println("Pedal listen: a pedal is not sent by this car");
    pedalMissingOk = true;
    clearPedalWays(false);
    stopObdMonitor();
    clearCanReceiveFilter();

    if (!startPedalListen())
    {
      pedalListenGiveUp("adapter refused the setup");
    }
    return;
  }

  stopObdMonitor();

  if (!startPedalTurn())
  {
    if (pair)
    {
      nextPedalWay('R');
      return;
    }

    restoreAfterPedalListen();
    pedalListenGiveUp("adapter refused a filter");
  }
}

// Core 0, inside the link guard, every pass of the poll task.
void pollPedalListen()
{
  if (!bleConnected || !obdReady || !obdInitDone ||
      !obdCharacteristic || obdLinkLost)
  {
    if (pedalListenActive)
    {
      pedalListenActive = false;   // link gone; the adapter is set up again on connect
      clearPedalPageValues();
      obdLiveDataChanged = true;
    }
    return;
  }

  if (!CAN_LISTEN_ENABLED || demoMode || currentScreen != SCREEN_PEDALS)
  {
    stopPedalListen();
    pedalWaitingRetry = false;   // coming back tries right away, best way first
    pedalSawFrames = false;
    clearPedalWays(false);
    return;
  }

  unsigned long now = millis();

  if (!pedalListenActive)
  {
    // The page just left still has to put the adapter back (later this pass).
    if (canListenActive || tpmsDebugHeaderSet) return;
    if (pedalWaitingRetry && now - pedalFailMs < PEDAL_RETRY_MS) return;

    pedalWaitingRetry = false;

    if (!startPedalListen())
    {
      pedalListenGiveUp("adapter refused the setup");
    }
    return;
  }

  if (!bleClient || !bleClient.isConnected())
  {
    obdLinkLost = true;   // loop() does the cleanup
    return;
  }

  pedalPending += obdRxTake();

  int from = 0;
  int cut;
  while ((cut = pedalPending.indexOf('\r', from)) >= 0)
  {
    String line = pedalPending.substring(from, cut);
    from = cut + 1;
    line.trim();
    pedalParseFrame(line);
  }
  pedalPending.remove(0, from);

  // The adapter stopped by itself (BUFFER FULL, CAN ERROR) or refused STM.
  if (pedalPending.indexOf('>') >= 0)
  {
    pedalOverflows++;
    pedalSendMonitor();
  }

  if (pedalPending.length() > 128)
  {
    pedalPending = "";
  }

  now = millis();

  // "---" for a pedal that stopped arriving.
  const unsigned long staleMs = pedalWayTakesTurns() ? PEDAL_STALE_TURNS_MS : PEDAL_STALE_ALL_MS;

  for (int i = 0; i < PEDAL_COUNT; i++)
  {
    if (pedalPageValid[i] && now - pedalFrameMs[i] > staleMs)
    {
      pedalPageValid[i] = false;
      obdLiveDataChanged = true;
    }
  }

  if (now - pedalStatsMs >= PEDAL_STATS_MS)
  {
    for (int i = 0; i < PEDAL_COUNT; i++)
    {
      pedalFramesPerSec[i] = (pedalStatsFrames[i] * 1000 + (int)(now - pedalStatsMs) / 2) /
                             (int)(now - pedalStatsMs);
      pedalStatsFrames[i] = 0;
    }

    pedalStatsMs = now;
    pedalOverflows = 0;
    if (showObdLatency) obdLiveDataChanged = true;
  }

  if (pedalWayTakesTurns())
  {
    checkPedalTurn(now);
  }
  else
  {
    checkPedalsTogether(now);
  }
}

// Core 0, inside the link guard: ask once per connection for a faster
// Bluetooth link (see "Faster Bluetooth link" in Blueline_One.ino), once a
// page has listened to the car for FAST_BLE_AFTER_MS. The link keeps that
// speed on the other pages until it is dropped.
void pollFastBle()
{
  if (fastBleBlocked || fastBleRequestMs != 0)
  {
    return;
  }

  const unsigned long now = millis();
  const bool listening =
    (canListenActive && canListenLastFrameMs != 0 && now - canListenStartMs >= FAST_BLE_AFTER_MS) ||
    (pedalListenActive && pedalAnyFrameMs != 0 && now - pedalStartMs >= FAST_BLE_AFTER_MS);

  if (!listening || !bleClient || !bleClient.isConnected())
  {
    return;
  }

  fastBleRequestMs = now;

  const uint32_t interval = bleClient.getConnInfo().getInterval();   // x 1.25 ms, 0 = unknown

  if (interval > 0 && interval <= FAST_BLE_MAX_INTERVAL)
  {
    Serial.println("Fast BLE: already fast");
    return;
  }

  BLEConnParams params = {FAST_BLE_MIN_INTERVAL, FAST_BLE_MAX_INTERVAL, 0, FAST_BLE_TIMEOUT};
  BTStatus status = bleClient.updateConnParams(params);

  Serial.print("Fast BLE: asked for 7.5-15 ms: ");
  Serial.println(status.toString());
}

// Core 1 (loop): reads Serial Monitor commands.
void handleSerialCommands()
{
  static String serialLine = "";

  while (Serial.available() > 0)
  {
    char c = (char)Serial.read();

    if (c != '\n' && c != '\r' && c != '\b' && c != 0x7F && (c < 32 || c > 126))
    {
      continue;   // terminal control characters would spoil the command
    }

    if (c != '\n' && c != '\r')
    {
      // Echo what is typed, so the terminal shows it (and shows it arrived).
      if (c == '\b' || c == 0x7F)
      {
        if (serialLine.length() > 0)
        {
          serialLine.remove(serialLine.length() - 1);
          Serial.print("\b \b");
        }
        continue;
      }

      if (serialLine.length() < 80)
      {
        serialLine += c;
        Serial.print(c);
      }
      continue;
    }

    Serial.println();

    String cmd = serialLine;
    serialLine = "";
    cmd.trim();
    if (cmd.length() == 0) continue;

    Serial.print("Command: ");
    Serial.println(cmd);

    if (cmd == "help")
    {
      Serial.println("Usage: sniff <seconds> <label> [id=<one CAN ID, e.g. 09A>]");
      Serial.println("       obd <request>   e.g. obd 0140, obd 0149, obd ATRV");
      continue;
    }

    // obd <request>: letters and digits only (hex PIDs or AT commands).
    if (cmd.startsWith("obd ") || cmd == "obd")
    {
      String request = cmd.substring(3);
      request.trim();
      request.replace(" ", "");
      request.toUpperCase();

      bool requestOk = request.length() >= 2 && request.length() < sizeof(obdTestCommand);
      for (unsigned int i = 0; i < request.length(); i++)
      {
        if (!isalnum((unsigned char)request[i])) requestOk = false;
      }

      if (!requestOk)
      {
        Serial.println("Usage: obd <request>   e.g. obd 0140, obd 0149, obd ATRV");
        continue;
      }

      if (obdTestPending)
      {
        Serial.println("obd: one is already waiting to be sent");
        continue;
      }

      strncpy(obdTestCommand, request.c_str(), sizeof(obdTestCommand) - 1);
      obdTestCommand[sizeof(obdTestCommand) - 1] = '\0';
      obdTestPending = true;   // last: this sends it
      continue;
    }

    if (!cmd.startsWith("sniff"))
    {
      Serial.print("Unknown command: ");
      Serial.println(cmd);
      Serial.println("Usage: sniff <seconds> <label> [id=<one CAN ID, e.g. 09A>]");
      Serial.println("       obd <request>   e.g. obd 0140, obd 0149, obd ATRV");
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

    // One exact 11-bit ID (000-7FF): the LELink refuses wildcards.
    bool filterOk = filter.length() == 3 && hexDigitValue(filter[0]) >= 0 &&
                    hexDigitValue(filter[0]) <= 7;
    for (unsigned int i = 0; i < filter.length(); i++)
    {
      if (hexDigitValue(filter[i]) < 0) filterOk = false;
    }
    if (filter.length() > 0 && !filterOk)
    {
      Serial.println("sniff: id= takes one CAN ID, 3 hex digits 000-7FF (e.g. id=09A)");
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
      pollObdTest();       // Serial "obd <request>" command (debug)
      pollPedalListen();   // Pedals page: three broadcasts (first, so leaving it frees the adapter)
      pollCanListen();     // RPM / Speed pages: the 0x202 broadcast
      pollFastBle();       // asks once for a faster Bluetooth link
      if (!pedalListenActive)   // the adapter can't answer while monitoring
      {
        pollTpmsDebug();
        pollFuelLevel();     // fuel screen: level every 10 s (header 0x720 and back)
      }
      pollObdLiveData();
    }

    // Gives core 1 a window to take the link for connect/disconnect,
    // and lets core 0's idle task feed the watchdog.
    vTaskDelay(pdMS_TO_TICKS(5));
  }
}

