// Part of Blueline_One (see the tab order note at the top of Blueline_One.ino).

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

// =====================================================
// All-In-One
// =====================================================
//
// Speed (top, big), throttle bar under it, and two values at the bottom:
// throttle % (left) and RPM (right), with the 32 shift dots around.
// While the page listens to the 0x202 broadcast (CAN listen) everything
// comes from it, up to 100 times a second: RPM, speed and the accelerator pedal
// (the bottom left then reads PEDAL %). On the request fallback the throttle
// plate (0111) is shown instead, as TPS %.
// The page is built once and then updated in place (updateAllInOneInPlace),
// like the RPM page: dots and throttle segments fade, numbers change text.

// All-In-One throttle source: the pedal from 0x202 while listening, else
// the throttle plate (0111). permille: 0-1000 = 0.0-100.0 %. (The TPS page
// always shows the throttle plate.)
bool allInOneShowsPedal()
{
  return canListenActive;
}

void getAllInOneThrottle(int *permille, bool *hasData)
{
  if (allInOneShowsPedal())
  {
    *permille = livePedalPermille;
    *hasData = hasLivePedal;
  }
  else
  {
    *permille = liveThrottlePercent * 10;
    *hasData = hasLiveThrottle;
  }
}

// Fade level of throttle bar segment i (each covers 10 %), like the shift
// dots: 0 = off .. SHIFT_DOT_FADE_LEVELS = fully lit. The front segment
// brightens as the value moves through its 10 %.
int getThrottleSegmentLevel(int permille, bool hasData, int segment)
{
  if (!hasData) return 0;

  int into = permille - segment * 100;

  if (into <= 0) return 0;
  if (into >= 100) return SHIFT_DOT_FADE_LEVELS;
  return max(into * SHIFT_DOT_FADE_LEVELS / 100, 1);
}

uint32_t getThrottleSegmentColor(int level, uint32_t activeColor)
{
  if (level <= 0) return 0x252525;
  return mixRgb(0x252525, activeColor, 255 * level / SHIFT_DOT_FADE_LEVELS);
}

// keep: store the segments for updateAllInOneInPlace().
void drawAllInOneThrottleBars(int permille, bool hasData, uint32_t activeColor, bool keep)
{
  // Larger throttle bar visuals, matching the individual throttle gauge proportions.
  // Full-screen: 354 px wide (ends ~20 px inside the edge dots) and taller.
  const bool full = useFullScreenLayout();
  const int segmentCount = ALL_IN_ONE_THROTTLE_SEGMENTS;
  const int segmentW = full ? 30 : 28;
  const int segmentH = full ? 16 : 14;
  const int gap = full ? 6 : 7;
  const int totalW = segmentCount * segmentW + (segmentCount - 1) * gap;

  // Center the full bar group underneath the speed number.
  const int startX = -(totalW / 2) + (segmentW / 2);

  // Between the speed number (baseline -35) and the divider (y = 10).
  const int barY = -12;

  for (int i = 0; i < segmentCount; i++)
  {
    int level = getThrottleSegmentLevel(permille, hasData, i);

    lv_obj_t *segment = createSolidRect(
      contentLayer,
      segmentW,
      segmentH,
      startX + i * (segmentW + gap),
      barY,
      getThrottleSegmentColor(level, activeColor),
      LV_OPA_COVER,
      5
    );

    if (keep)
    {
      allInOneThrottleSegments[i] = segment;
      allInOneThrottleSegmentLevel[i] = (uint8_t)level;
    }
  }
}

// Speed number position: right-aligned to a fixed edge so it grows to the
// left, with MPH/KPH right after it on the same baseline.
const int ALL_IN_ONE_SPEED_BASELINE_Y = -35;   // 16 px above the throttle bars (top -19)
const int ALL_IN_ONE_SPEED_RIGHT_X = 90;       // right edge of the number
const int ALL_IN_ONE_SPEED_UNIT_GAP = 3;

void formatAllInOneSpeed(char *text, size_t size)
{
  if (!hasLiveSpeed)
  {
    snprintf(text, size, "---");
    return;
  }

  int shownSpeed = demoMode ? DEMO_SPEED : shownSpeedFromKph(liveSpeedKphExact);
  snprintf(text, size, "%d", shownSpeed);
}

void alignAllInOneSpeed(lv_obj_t *speedLabel, lv_obj_t *unitLabel)
{
  lv_obj_update_layout(speedLabel);
  lv_obj_update_layout(unitLabel);
  int speedW = lv_obj_get_width(speedLabel);
  int unitW = lv_obj_get_width(unitLabel);

  // 32pt unit box is 28 px with the baseline 7 px above its bottom:
  // center = baseline + 7 - 14.
  lv_obj_align(speedLabel, LV_ALIGN_CENTER, ALL_IN_ONE_SPEED_RIGHT_X - speedW / 2,
               ALL_IN_ONE_SPEED_BASELINE_Y - 37);
  lv_obj_align(unitLabel, LV_ALIGN_CENTER,
               ALL_IN_ONE_SPEED_RIGHT_X + ALL_IN_ONE_SPEED_UNIT_GAP + unitW / 2,
               ALL_IN_ONE_SPEED_BASELINE_Y - 7);
}

// Bottom row positions. Full-screen (ring off): the shift dots moved out to
// the edge, so the values move outward/down. Throttle grows 48pt -> 60pt
// ("100" at 60pt is 128 px wide). RPM stays 48pt in both layouts: four
// digits ("8888", ~140 px at 48pt) must clear both the divider at x 0 and
// the lower right dots.
int allInOneBottomX()        { return useFullScreenLayout() ? 85 : 80; }
int allInOneBottomLabelY()   { return useFullScreenLayout() ? 38 : 32; }
int allInOneBottomValueY()   { return useFullScreenLayout() ? 95 : 78; }
int allInOneThrottleValueX() { return useFullScreenLayout() ? -91 : -80; }

void formatAllInOneThrottle(int permille, bool hasData, char *text, size_t size, uint32_t *color)
{
  int percent = (permille + 5) / 10;

  if (hasData)
  {
    snprintf(text, size, "%d", percent);
  }
  else
  {
    snprintf(text, size, "---");
  }

  *color = getThrottleColor(percent, hasData);
}

// New readings on a built All-In-One page: fade the dots and throttle
// segments that changed and replace the numbers' text. Returns false when
// the page has to be built again (not built, the throttle source changed,
// or the latency label appeared / disappeared).
bool updateAllInOneInPlace()
{
  if (!allInOnePageBuilt || currentScreen != SCREEN_ALL_IN_ONE ||
      allInOneSpeedLabel == nullptr || allInOneThrottleValueLabel == nullptr ||
      allInOneRpmValueLabel == nullptr)
  {
    return false;
  }

  if (allInOneShowsPedal() != allInOneBuiltWithPedal)
  {
    return false;   // PEDAL % <-> TPS % title
  }

  char latencyText[32];
  uint32_t latencyColor = 0;
  bool showLatency = obdLatencyLabelText(latencyText, sizeof(latencyText), &latencyColor);

  if (showLatency != (allInOneLatencyLabel != nullptr))
  {
    return false;
  }

  // Shift dots (fading, like the RPM page).
  const ShiftArcGeometry g = getShiftArcGeometry(SHIFT_ARC_WIDE);
  const int pairCount = g.dotCount / 2;

  for (int i = 0; i < g.dotCount && i < RPM_PAGE_DOT_COUNT; i++)
  {
    int pair = min(i, g.dotCount - 1 - i);
    int level = getShiftDotLevel(liveRpm, hasLiveRpm, pair, pairCount);

    if (level != allInOneDots[i].level)
    {
      setShiftDotLevel(allInOneDots[i], level, getShiftLightColor(pair, pairCount), g);
    }
  }

  // Speed.
  char speedText[16];
  formatAllInOneSpeed(speedText, sizeof(speedText));

  if (strcmp(lv_label_get_text(allInOneSpeedLabel), speedText) != 0)
  {
    lv_label_set_text(allInOneSpeedLabel, speedText);
    lv_obj_set_style_text_color(allInOneSpeedLabel,
                                lv_color_hex(hasLiveSpeed ? 0xFFFFFF : 0x666666), LV_PART_MAIN);
    alignAllInOneSpeed(allInOneSpeedLabel, allInOneUnitLabel);
  }

  // Throttle bar and value.
  int permille;
  bool hasThrottle;
  getAllInOneThrottle(&permille, &hasThrottle);

  for (int i = 0; i < ALL_IN_ONE_THROTTLE_SEGMENTS; i++)
  {
    int level = getThrottleSegmentLevel(permille, hasThrottle, i);

    if (level != allInOneThrottleSegmentLevel[i])
    {
      lv_obj_set_style_bg_color(allInOneThrottleSegments[i],
                                lv_color_hex(getThrottleSegmentColor(level, 0xFFFFFF)), LV_PART_MAIN);
      allInOneThrottleSegmentLevel[i] = (uint8_t)level;
    }
  }

  char throttleText[18];
  uint32_t throttleColor;
  formatAllInOneThrottle(permille, hasThrottle, throttleText, sizeof(throttleText), &throttleColor);

  if (strcmp(lv_label_get_text(allInOneThrottleValueLabel), throttleText) != 0)
  {
    lv_label_set_text(allInOneThrottleValueLabel, throttleText);
    lv_obj_set_style_text_color(allInOneThrottleValueLabel, lv_color_hex(throttleColor), LV_PART_MAIN);
    lv_obj_align(allInOneThrottleValueLabel, LV_ALIGN_CENTER,
                 allInOneThrottleValueX(), allInOneBottomValueY());
  }

  // RPM (rounded to 10).
  char rpmText[16];
  uint32_t rpmColor;
  formatRpmPageValue(rpmText, sizeof(rpmText), &rpmColor);

  if (strcmp(lv_label_get_text(allInOneRpmValueLabel), rpmText) != 0)
  {
    lv_label_set_text(allInOneRpmValueLabel, rpmText);
    lv_obj_set_style_text_color(allInOneRpmValueLabel, lv_color_hex(rpmColor), LV_PART_MAIN);
    lv_obj_align(allInOneRpmValueLabel, LV_ALIGN_CENTER, allInOneBottomX(), allInOneBottomValueY());
  }

  if (allInOneLatencyLabel != nullptr &&
      strcmp(lv_label_get_text(allInOneLatencyLabel), latencyText) != 0)
  {
    lv_label_set_text(allInOneLatencyLabel, latencyText);
    lv_obj_set_style_text_color(allInOneLatencyLabel, lv_color_hex(latencyColor), LV_PART_MAIN);
    lv_obj_align(allInOneLatencyLabel, LV_ALIGN_CENTER, 0, OBD_LATENCY_LABEL_Y);
  }

  return true;
}

void showAllInOneGauge()
{
  clearLayer(contentLayer);

  int mode = getCurrentRingColor();
  uint32_t highlight = getRingHighlightColor(mode);
  uint32_t main = getRingMainColor(mode);

  // Same 32-dot, 270-degree shift-light arc as the RPM screen, fading and
  // kept for in-place updates.
  drawShiftLights(liveRpm, hasLiveRpm, SHIFT_ARC_WIDE, allInOneDots);

  // Big speed number (112 digits, 74 px tall) with a 32pt MPH/KPH
  // right after it, sharing its baseline. A leading "1" (100-199) still
  // clears the upper-left shift dots.
  char speedText[16];
  formatAllInOneSpeed(speedText, sizeof(speedText));
  const char *speedUnit = speedUnitMode == SPEED_UNIT_KPH ? "KPH" : "MPH";

  allInOneSpeedLabel = createLabel(contentLayer, speedText, &Xolonium_digits112,
                                   hasLiveSpeed ? 0xFFFFFF : 0x666666,
                                   0, ALL_IN_ONE_SPEED_BASELINE_Y - 37);
  allInOneUnitLabel = createLabel(contentLayer, speedUnit, &Xolonium_pn4D32pt7b,
                                  highlight, 0, ALL_IN_ONE_SPEED_BASELINE_Y - 7);
  alignAllInOneSpeed(allInOneSpeedLabel, allInOneUnitLabel);

  drawAllInOneDivider();

  const bool full = useFullScreenLayout();
  const lv_font_t *throttleFont = full ? &Xolonium_pn4D60pt7b : &Xolonium_pn4D48pt7b;

  // Bottom left: pedal (listening) or throttle plate (requests), with the
  // bar under the speed. Units live in the small labels so the big values
  // (max 3 digits) stay narrow enough to clear the lower shift-light dots.
  int permille;
  bool hasThrottle;
  getAllInOneThrottle(&permille, &hasThrottle);
  allInOneBuiltWithPedal = allInOneShowsPedal();

  createLabel(contentLayer, allInOneBuiltWithPedal ? "PEDAL %" : "TPS %", &Xolonium_pn4D24pt7b,
              main, -allInOneBottomX(), allInOneBottomLabelY());

  char throttleText[18];
  uint32_t throttleColor;
  formatAllInOneThrottle(permille, hasThrottle, throttleText, sizeof(throttleText), &throttleColor);

  // With the ring the value is centered under its label; full-screen it
  // sits 6 px left of the label center. "100" ink spans about -128..-32
  // (48pt) / -152..-31 (60pt), clear of the 3 px divider at 0.
  allInOneThrottleValueLabel = createLabel(contentLayer, throttleText, throttleFont, throttleColor,
                                           allInOneThrottleValueX(), allInOneBottomValueY());
  // Filled bar segments are white, the front one fading in.
  drawAllInOneThrottleBars(permille, hasThrottle, 0xFFFFFF, true);

  // Bottom right: RPM, rounded to 10 (was intake air).
  createLabel(contentLayer, "RPM", &Xolonium_pn4D24pt7b, main, allInOneBottomX(), allInOneBottomLabelY());

  char rpmText[16];
  uint32_t rpmColor;
  formatRpmPageValue(rpmText, sizeof(rpmText), &rpmColor);
  allInOneRpmValueLabel = createLabel(contentLayer, rpmText, &Xolonium_pn4D48pt7b, rpmColor,
                                      allInOneBottomX(), allInOneBottomValueY());

  allInOnePageBuilt = true;   // drawCurrentScreen() adds allInOneLatencyLabel next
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

void formatRpmPageValue(char *text, size_t size, uint32_t *color)
{
  if (hasLiveRpm)
  {
    snprintf(text, size, "%d", displayedRpm(liveRpm));   // rounded to 10
    *color = 0xFFFFFF;
  }
  else
  {
    snprintf(text, size, "----");
    *color = 0x666666;
  }
}

// New RPM reading on a built RPM page: switch only the dots whose state
// changed and replace the number, so LVGL redraws just those areas instead
// of the whole screen. Returns false when the page has to be built again
// (not built, or the latency label appeared / disappeared).
bool updateRpmGaugeInPlace()
{
  if (!rpmPageBuilt || currentScreen != SCREEN_RPM || rpmPageValueLabel == nullptr)
  {
    return false;
  }

  char latencyText[32];
  uint32_t latencyColor = 0;
  bool showLatency = obdLatencyLabelText(latencyText, sizeof(latencyText), &latencyColor);

  if (showLatency != (rpmPageLatencyLabel != nullptr))
  {
    return false;
  }

  const ShiftArcGeometry g = getShiftArcGeometry(SHIFT_ARC_WIDE);
  const int pairCount = g.dotCount / 2;

  for (int i = 0; i < g.dotCount && i < RPM_PAGE_DOT_COUNT; i++)
  {
    int pair = min(i, g.dotCount - 1 - i);
    int level = getShiftDotLevel(liveRpm, hasLiveRpm, pair, pairCount);

    if (level != rpmPageDots[i].level)
    {
      setShiftDotLevel(rpmPageDots[i], level, getShiftLightColor(pair, pairCount), g);
    }
  }

  char rpmText[16];
  uint32_t rpmColor;
  formatRpmPageValue(rpmText, sizeof(rpmText), &rpmColor);

  if (strcmp(lv_label_get_text(rpmPageValueLabel), rpmText) != 0)
  {
    lv_label_set_text(rpmPageValueLabel, rpmText);
    lv_obj_set_style_text_color(rpmPageValueLabel, lv_color_hex(rpmColor), LV_PART_MAIN);
    lv_obj_align(rpmPageValueLabel, LV_ALIGN_CENTER, 0, -10);   // stay centered
  }

  if (rpmPageLatencyLabel != nullptr &&
      strcmp(lv_label_get_text(rpmPageLatencyLabel), latencyText) != 0)
  {
    lv_label_set_text(rpmPageLatencyLabel, latencyText);
    lv_obj_set_style_text_color(rpmPageLatencyLabel, lv_color_hex(latencyColor), LV_PART_MAIN);
    lv_obj_align(rpmPageLatencyLabel, LV_ALIGN_CENTER, 0, OBD_LATENCY_LABEL_Y);
  }

  return true;
}

void showRpmGauge()
{
  clearLayer(contentLayer);

  // Every dot gets a glow and a core, kept for updateRpmGaugeInPlace().
  drawShiftLights(liveRpm, hasLiveRpm, SHIFT_ARC_WIDE, rpmPageDots);

  // Title uses the ring highlight color, like the other gauge screens.
  // Full-screen (ring off): the shift dots sit at the edge, so the title moves
  // up into the freed space, away from the number.
  uint32_t highlight = getRingHighlightColor(getCurrentRingColor());
  createLabel(contentLayer, "RPM", &Xolonium_pn4D60pt7b, highlight, 0,
              useFullScreenLayout() ? -120 : -120);

  char rpmText[16];
  uint32_t rpmColor;
  formatRpmPageValue(rpmText, sizeof(rpmText), &rpmColor);

  // Digits-only font, as big as fits inside the shift dots. "8888" ink reaches
  // its farthest corner (with the label 10 px above center) at:
  //   ring on:  124 px font -> 176.5 px from center; dot glows start at 181
  //   ring off: 134 px font -> 189.8 px from center; edge dot glows at 196.5
  // Raised 10 px from the exact center so it looks centered between the
  // title and the open bottom of the dot arc.
  const lv_font_t *rpmFont = useFullScreenLayout() ? &Xolonium_digits134 : &Xolonium_digits124;
  rpmPageValueLabel = createLabel(contentLayer, rpmText, rpmFont, rpmColor, 0, -10);
  rpmPageBuilt = true;   // drawCurrentScreen() adds rpmPageLatencyLabel next
}

// Speed page number in the chosen unit, rounded once from the exact km/h.
int shownSpeedFromKph(float kph)
{
  if (speedUnitMode == SPEED_UNIT_KPH)
  {
    return (int)(kph + 0.5f);
  }

  return (int)(kph * 0.621371f + 0.5f);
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
    shownSpeed = shownSpeedFromKph(liveSpeedKphExact);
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

// Throttle page bar: 10 segments of 10 %, the front one fading in like the
// All-In-One bar (getThrottleSegmentLevel), in the throttle color.
void drawThrottleSegments(int permille, bool hasData, uint32_t activeColor)
{
  const int segmentCount = 10;
  const int segmentW = 28;
  const int segmentH = 14;
  const int gap = 7;
  const int totalW = segmentCount * segmentW + (segmentCount - 1) * gap;
  const int startX = -(totalW / 2) + (segmentW / 2);
  const int barY = 75;

  for (int i = 0; i < segmentCount; i++)
  {
    int level = getThrottleSegmentLevel(permille, hasData, i);
    int x = startX + i * (segmentW + gap);
    createSolidRect(contentLayer, segmentW, segmentH, x, barY,
                    getThrottleSegmentColor(level, activeColor), LV_OPA_COVER, 5);
  }
}

void showThrottleGauge()
{
  clearLayer(contentLayer);

  int mode = getCurrentRingColor();
  uint32_t highlight = getRingHighlightColor(mode);

  // Always the throttle plate (0111), not the pedal: this page is where to
  // check that the throttle body follows the pedal.
  int percent = liveThrottlePercent;
  int permille = percent * 10;
  bool hasData = hasLiveThrottle;

  createLabel(contentLayer, "TPS", &Xolonium_pn4D60pt7b, highlight, 0, -120);

  char throttleText[16];

  if (hasData)
  {
    snprintf(throttleText, sizeof(throttleText), "%d%%", percent);
  }
  else
  {
    snprintf(throttleText, sizeof(throttleText), "---%%");
  }

  uint32_t throttleColor = getThrottleColor(percent, hasData);

  createLabel(contentLayer, throttleText, &Xolonium_digits112, throttleColor, 0, -10);
  drawThrottleSegments(permille, hasData, throttleColor);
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

  // Same 60pt title size and position as the other gauge screens. The unit and
  // the tires sit 26 px lower than before to clear it.
  createLabel(contentLayer, "TPMS", &Xolonium_pn4D60pt7b, highlight, 0, -120);

  const char *unitText =
    tpmsUnitMode == TPMS_UNIT_KPA ? "kPa" :
    tpmsUnitMode == TPMS_UNIT_BAR ? "BAR" :
                                    "PSI";
  createLabel(contentLayer, unitText, &Xolonium_pn4D32pt7b, 0xFFFFFF, 0, 26);

  drawTpmsTire(-105, -54, "FL", liveTpmsPsi[0], hasLiveTpms[0], getTpmsColor(liveTpmsPsi[0], hasLiveTpms[0]));
  drawTpmsTire(105, -54, "FR", liveTpmsPsi[1], hasLiveTpms[1], getTpmsColor(liveTpmsPsi[1], hasLiveTpms[1]));
  drawTpmsTire(-105, 96, "RL", liveTpmsPsi[2], hasLiveTpms[2], getTpmsColor(liveTpmsPsi[2], hasLiveTpms[2]));
  drawTpmsTire(105, 96, "RR", liveTpmsPsi[3], hasLiveTpms[3], getTpmsColor(liveTpmsPsi[3], hasLiveTpms[3]));

}

// Bar fill (0..1) for a level in liters, following the car's gauge marks
// (FUEL_GAUGE_MARK_LITERS): linear between E, 1/4, 1/2, 3/4 and F.
float fuelGaugeFraction(float liters)
{
  if (liters <= FUEL_GAUGE_MARK_LITERS[0]) return 0.0f;
  if (liters >= FUEL_GAUGE_MARK_LITERS[4]) return 1.0f;

  for (int i = 0; i < 4; i++)
  {
    float lo = FUEL_GAUGE_MARK_LITERS[i];
    float hi = FUEL_GAUGE_MARK_LITERS[i + 1];

    if (liters <= hi)
    {
      return (i + (liters - lo) / (hi - lo)) / 4.0f;
    }
  }

  return 1.0f;
}

// Fuel screen: a tall tank-style bar that empties downward. The bar covers
// the fuel above the reserve, so it is empty when the tank reaches
// FUEL_RESERVE_LITERS, like the E mark on a fuel gauge. The amount
// left (liters or gallons, Settings -> UNITS -> FUEL SCREEN) is right of the
// bar, and once the bar is empty it appears under the bar in red instead.
void showFuelGauge()
{
  clearLayer(contentLayer);

  int mode = getCurrentRingColor();
  uint32_t highlight = getRingHighlightColor(mode);

  createLabel(contentLayer, "FUEL", &Xolonium_pn4D48pt7b, highlight, 0, -165);

  const bool hasData = hasLiveFuel;
  const float liters = liveFuelLiters;

  float fraction = hasData ? fuelGaugeFraction(liters) : 0.0f;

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
  // screen; this screen also adds to it). Miles or km follow the FUEL SCREEN unit.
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

  const bool km = fuelUnitsMode == FUEL_UNITS_KM_L;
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

  // Fuel left, in the FUEL SCREEN unit.
  const bool gallons = fuelUnitsMode == FUEL_UNITS_MI_GAL;
  const char *unitText = gallons ? "GAL" : "L";
  const float shown = gallons ? liters / LITERS_PER_US_GALLON : liters;
  char amountText[24];

  if (empty || !hasData)
  {
    // Bar empty (or dashes with no data): large under the bar.
    // 60pt: "4.8 GAL" is ~260 px, inside the ring at this height.
    if (hasData)
    {
      snprintf(amountText, sizeof(amountText), "%.1f %s", shown, unitText);
    }
    else
    {
      snprintf(amountText, sizeof(amountText), "--.- %s", unitText);
    }

    createLabel(contentLayer, amountText, &Xolonium_pn4D60pt7b,
                hasData ? 0xFF0000 : 0x666666, 0, 135);
  }
  else
  {
    // Otherwise right of the bar, mirroring RANGE on the left (the F / E
    // marks sit above and below this height). 48pt: "10.8" is ~116 px.
    const int leftX = 140;
    snprintf(amountText, sizeof(amountText), "%.1f", shown);
    createLabel(contentLayer, "LEFT", &Xolonium_pn4D32pt7b, 0xAAAAAA, leftX, barY - 35);
    createLabel(contentLayer, amountText, &Xolonium_pn4D48pt7b, 0xFFFFFF, leftX, barY + 10);
    createLabel(contentLayer, unitText, &Xolonium_pn4D48pt7b, 0xAAAAAA, leftX, barY + 55);
  }
}

// =====================================================
// Pedals: clutch, brake and gas bars
// =====================================================
//
// Built once, then updated in place like the RPM page: only the bars and
// numbers that changed are redrawn.

const int PEDAL_BAR_X[PEDAL_COUNT] = {-104, 0, 104};
const uint32_t PEDAL_BAR_COLOR[PEDAL_COUNT] = {0x0095FF, 0xFF0000, 0x00FF80};
const char *const PEDAL_BAR_NAME[PEDAL_COUNT] = {"CLUTCH", "BRAKE", "GAS"};
const int PEDAL_BAR_W = 74;
const int PEDAL_BAR_H = 190;
const int PEDAL_BAR_Y = 12;
const int PEDAL_BAR_PAD = 8;
const int PEDAL_FILL_W = PEDAL_BAR_W - PEDAL_BAR_PAD * 2;
const int PEDAL_FILL_H = PEDAL_BAR_H - PEDAL_BAR_PAD * 2;
const int PEDAL_VALUE_Y = -104;
const int PEDAL_NAME_Y = 124;

int getPedalFillHeight(int pedal)
{
  if (!pedalPageValid[pedal]) return 0;
  return (PEDAL_FILL_H * constrain((int)pedalPagePermille[pedal], 0, 1000) + 500) / 1000;
}

void setPedalFillHeight(int pedal, int height)
{
  lv_obj_t *fill = pedalFills[pedal];
  pedalFillHeight[pedal] = height;

  if (height <= 0)
  {
    lv_obj_add_flag(fill, LV_OBJ_FLAG_HIDDEN);
    return;
  }

  lv_obj_clear_flag(fill, LV_OBJ_FLAG_HIDDEN);
  lv_obj_set_size(fill, PEDAL_FILL_W, height);
  lv_obj_align(fill, LV_ALIGN_CENTER, PEDAL_BAR_X[pedal],
               PEDAL_BAR_Y + PEDAL_FILL_H / 2 - height / 2);
}

void formatPedalValue(int pedal, char *text, size_t size, uint32_t *color)
{
  if (!pedalPageValid[pedal])
  {
    snprintf(text, size, "---");
    *color = 0x666666;
    return;
  }

  *color = 0xFFFFFF;

  // The car only reports the clutch as pressed or not.
  if (pedal == PEDAL_CLUTCH)
  {
    snprintf(text, size, "%s", pedalPagePermille[pedal] >= 500 ? "IN" : "OUT");
  }
  else
  {
    snprintf(text, size, "%d", (pedalPagePermille[pedal] + 5) / 10);
  }
}

// Returns false when the page has to be built again (not built, or the
// latency label appeared / disappeared).
bool updatePedalsInPlace()
{
  if (!pedalsPageBuilt || currentScreen != SCREEN_PEDALS)
  {
    return false;
  }

  char latencyText[32];
  uint32_t latencyColor = 0;
  bool showLatency = obdLatencyLabelText(latencyText, sizeof(latencyText), &latencyColor);

  if (showLatency != (pedalsLatencyLabel != nullptr))
  {
    return false;
  }

  for (int i = 0; i < PEDAL_COUNT; i++)
  {
    int height = getPedalFillHeight(i);

    if (height != pedalFillHeight[i])
    {
      setPedalFillHeight(i, height);
    }

    char text[16];
    uint32_t color;
    formatPedalValue(i, text, sizeof(text), &color);

    if (strcmp(lv_label_get_text(pedalValueLabels[i]), text) != 0)
    {
      lv_label_set_text(pedalValueLabels[i], text);
      lv_obj_set_style_text_color(pedalValueLabels[i], lv_color_hex(color), LV_PART_MAIN);
      lv_obj_align(pedalValueLabels[i], LV_ALIGN_CENTER, PEDAL_BAR_X[i], PEDAL_VALUE_Y);
    }
  }

  if (pedalsLatencyLabel != nullptr &&
      strcmp(lv_label_get_text(pedalsLatencyLabel), latencyText) != 0)
  {
    lv_label_set_text(pedalsLatencyLabel, latencyText);
    lv_obj_set_style_text_color(pedalsLatencyLabel, lv_color_hex(latencyColor), LV_PART_MAIN);
    lv_obj_align(pedalsLatencyLabel, LV_ALIGN_CENTER, 0, PEDALS_LATENCY_LABEL_Y);
  }

  return true;
}

void showPedalsGauge()
{
  clearLayer(contentLayer);

  uint32_t highlight = getRingHighlightColor(getCurrentRingColor());
  createLabel(contentLayer, "PEDALS", &Xolonium_pn4D48pt7b, highlight, 0, -153);

  for (int i = 0; i < PEDAL_COUNT; i++)
  {
    const int x = PEDAL_BAR_X[i];

    createSolidRect(contentLayer, PEDAL_FILL_W, PEDAL_FILL_H, x, PEDAL_BAR_Y,
                    0x252525, LV_OPA_COVER, 4);

    pedalFills[i] = createSolidRect(contentLayer, PEDAL_FILL_W, 1, x, PEDAL_BAR_Y,
                                    PEDAL_BAR_COLOR[i], LV_OPA_COVER, 4);
    setPedalFillHeight(i, getPedalFillHeight(i));

    // Quarter marks over the fill.
    for (int q = 1; q <= 3; q++)
    {
      createSolidRect(contentLayer, PEDAL_FILL_W, 2, x,
                      PEDAL_BAR_Y + PEDAL_FILL_H / 2 - PEDAL_FILL_H * q / 4,
                      0x000000, LV_OPA_COVER, 0);
    }

    lv_obj_t *outline = lv_obj_create(contentLayer);
    lv_obj_set_size(outline, PEDAL_BAR_W, PEDAL_BAR_H);
    lv_obj_align(outline, LV_ALIGN_CENTER, x, PEDAL_BAR_Y);
    lv_obj_set_style_bg_opa(outline, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_border_color(outline, lv_color_hex(0xFFFFFF), LV_PART_MAIN);
    lv_obj_set_style_border_width(outline, 4, LV_PART_MAIN);
    lv_obj_set_style_radius(outline, 10, LV_PART_MAIN);
    lv_obj_set_style_pad_all(outline, 0, LV_PART_MAIN);
    lv_obj_clear_flag(outline, LV_OBJ_FLAG_SCROLLABLE);

    char text[16];
    uint32_t color;
    formatPedalValue(i, text, sizeof(text), &color);
    pedalValueLabels[i] = createLabel(contentLayer, text, &Xolonium_pn4D32pt7b, color,
                                      x, PEDAL_VALUE_Y);
    createLabel(contentLayer, PEDAL_BAR_NAME[i], &Xolonium_pn4D18pt7b, 0xAAAAAA, x, PEDAL_NAME_Y);
  }

  pedalsPageBuilt = true;   // drawCurrentScreen() adds pedalsLatencyLabel next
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
  liveSpeedKphExact = 142.0f;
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

  // Braking with the clutch in, a little gas.
  pedalPagePermille[PEDAL_CLUTCH] = 1000;
  pedalPagePermille[PEDAL_BRAKE] = 880;
  pedalPagePermille[PEDAL_GAS] = 380;
  for (int i = 0; i < PEDAL_COUNT; i++) pedalPageValid[i] = true;
}

void setDemoMode(bool on)
{
  if (demoMode == on)
  {
    return;
  }

  demoMode = on;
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
  liveSpeedKphExact = 0.0f;
  hasLiveSpeed = false;

  liveCoolantTempC = 0;
  hasLiveCoolantTemp = false;

  liveThrottlePercent = 0;
  hasLiveThrottle = false;
  livePedalPermille = 0;
  hasLivePedal = false;
  clearPedalPageValues();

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

