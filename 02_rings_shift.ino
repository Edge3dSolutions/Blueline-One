// Part of Blueline_One (see the tab order note at the top of Blueline_One.ino).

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
    return RING_CYAN;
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

  return getStoredRingColor(screen);
}

// The gauge's ring color even while its ring is off.
int getStoredRingColor(int screen)
{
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
    case SCREEN_PEDALS:     return pedalsRingColor;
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
    case SCREEN_PEDALS:     pedalsRingColor = colorMode;    break;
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
    case RING_WHITE:     return 0x404040;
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
    case RING_WHITE:     return 0xFFFFFF;
    case RING_OFF:       return 0xB0B0B0;   // ring is hidden, but buttons/labels still use this color
    case RING_CYAN:
    default:             return 0x00FFFF;
  }
}

// Color of titles and numbers: like the ring colors. RING_OFF, saved by an
// earlier test build, also means white.
uint32_t textColorFromMode(int mode)
{
  return mode == RING_OFF ? 0xFFFFFF : getRingMainColor(mode);
}

// Gauges whose numbers have a color of their own choice. Coolant, Intake Air,
// Battery, TPMS and Fuel color theirs by the reading.
bool gaugeHasNumberColor(int screen)
{
  switch (screen)
  {
    case SCREEN_ALL_IN_ONE:
    case SCREEN_RPM:
    case SCREEN_SPEED:
    case SCREEN_THROTTLE:
    case SCREEN_AIRFLOW:
    case SCREEN_MPG:
    case SCREEN_PEDALS:
      return true;
  }
  return false;
}

// Number color of the gauge being shown.
uint32_t getNumberColor()
{
  int gaugeIndex = gaugeOrderIndex(currentScreen);
  return gaugeIndex >= 0 ? textColorFromMode(numberColors[gaugeIndex]) : 0xFFFFFF;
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
    case RING_WHITE:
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
    case RING_WHITE:     return 0x8C8C8C;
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

ShiftArcGeometry getShiftArcGeometry(int arcStyle)
{
  const bool wide = arcStyle == SHIFT_ARC_WIDE;
  const bool edge = wide && useFullScreenLayout();
  ShiftArcGeometry g;

  g.dotCount = wide ? 32 : 22;
  g.startDeg = wide ? 135.0f : 180.0f;   // 135 = 45 degrees below the middle, left side
  const float endDeg = wide ? 405.0f : 360.0f;
  g.stepDeg = (endDeg - g.startDeg) / (g.dotCount - 1);
  // RPM screen: dots pushed out toward the ring lines (innermost ring line is
  // at radius 212-215) and made bigger. Glow edge = 195 + 14 = 209, a ~3 px gap.
  // Full-screen (no ring): out at the screen edge and as big as the spacing
  // allows. Centers are ~32 px apart there: 27 px cores leave a ~5 px gap and
  // the 31 px glows nearly touch, like a continuous light bar.
  g.radius   = edge ? EDGE_DOT_RADIUS : (wide ? 195.0f : 188.0f);
  g.glowSize = edge ? 31 : (wide ? 28 : 26);
  g.coreSize = edge ? 27 : (wide ? 22 : 20);
  g.offSize  = edge ? 25 : (wide ? 20 : 18);
  return g;
}

// RPM page dots fade in: a pair goes from off to fully lit in
// SHIFT_DOT_FADE_LEVELS steps while RPM climbs from its own threshold to the
// next pair's, and dims the same way on the way down. The front edge of the
// lit arc then follows every reading instead of jumping one pair (~190 rpm)
// at a time. 0 = off, SHIFT_DOT_FADE_LEVELS = fully lit.
const int SHIFT_DOT_FADE_LEVELS = 8;
const uint32_t SHIFT_DOT_OFF_COLOR = 0x252525;

int getShiftDotLevel(int rpm, bool showLights, int pair, int pairCount)
{
  if (!showLights)
  {
    return 0;
  }

  int from = getShiftLightThreshold(pair, pairCount);
  int to = getShiftLightThreshold(pair + 1, pairCount);   // last pair: the shift RPM

  if (rpm < from) return 0;
  if (rpm >= to || to <= from) return SHIFT_DOT_FADE_LEVELS;

  // At least level 1 once past the threshold, so a pair turns on where it
  // always did.
  int level = (int)((long)(rpm - from) * SHIFT_DOT_FADE_LEVELS / (to - from));
  return max(level, 1);
}

// Mix of two 0xRRGGBB colors: amount 0 = a, 255 = b.
uint32_t mixRgb(uint32_t a, uint32_t b, int amount)
{
  uint32_t out = 0;

  for (int shift = 0; shift <= 16; shift += 8)
  {
    int ca = (a >> shift) & 0xFF;
    int cb = (b >> shift) & 0xFF;
    out |= (uint32_t)(ca + (cb - ca) * amount / 255) << shift;
  }

  return out;
}

// Kept dot (RPM page). Level 0 = off: glow hidden, smaller dark core.
// Fully lit = glow shown, full-size core in the dot's color. In between the
// core is full size in a color between dark and the dot's color, and the
// glow is that much fainter. Only these two objects are redrawn.
void setShiftDotLevel(ShiftDotObjects &dot, int level, uint32_t color, const ShiftArcGeometry &g)
{
  if (level <= 0)
  {
    lv_obj_add_flag(dot.glow, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_size(dot.core, g.offSize, g.offSize);
    lv_obj_set_style_bg_color(dot.core, lv_color_hex(SHIFT_DOT_OFF_COLOR), LV_PART_MAIN);
  }
  else
  {
    int amount = 255 * level / SHIFT_DOT_FADE_LEVELS;
    lv_obj_clear_flag(dot.glow, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_style_bg_opa(dot.glow, (lv_opa_t)(LV_OPA_50 * level / SHIFT_DOT_FADE_LEVELS), LV_PART_MAIN);
    lv_obj_set_size(dot.core, g.coreSize, g.coreSize);
    lv_obj_set_style_bg_color(dot.core, lv_color_hex(mixRgb(SHIFT_DOT_OFF_COLOR, color, amount)), LV_PART_MAIN);
  }

  lv_obj_align(dot.core, LV_ALIGN_CENTER, dot.x, dot.y);   // stay centered after resizing
  dot.level = (uint8_t)level;
}

// keep (RPM page): every dot gets a glow and a core, kept in keep[] so
// updateRpmGaugeInPlace() can change them without a rebuild, and dots fade
// in (getShiftDotLevel). Without keep, dots are simply on or off and an off
// dot is a single dark dot (fewer objects).
void drawShiftLights(int rpm, bool showLights, int arcStyle, ShiftDotObjects *keep)
{
  const ShiftArcGeometry g = getShiftArcGeometry(arcStyle);
  const int pairCount = g.dotCount / 2;

  for (int i = 0; i < g.dotCount; i++)
  {
    float rad = (g.startDeg + i * g.stepDeg) * 0.01745329252f;

    int x = (int)(cosf(rad) * g.radius);
    int y = (int)(sinf(rad) * g.radius);

    // Dots light in mirrored pairs from both ends toward the top center.
    int pair = min(i, g.dotCount - 1 - i);
    uint32_t color = getShiftLightColor(pair, pairCount);
    bool lit = showLights && rpm >= getShiftLightThreshold(pair, pairCount);

    if (keep != nullptr)
    {
      ShiftDotObjects &dot = keep[i];
      dot.x = (int16_t)x;
      dot.y = (int16_t)y;
      dot.glow = createDot(contentLayer, x, y, g.glowSize, color, LV_OPA_50);
      dot.core = createDot(contentLayer, x, y, g.coreSize, color, LV_OPA_COVER);
      setShiftDotLevel(dot, getShiftDotLevel(rpm, showLights, pair, pairCount), color, g);
      continue;
    }

    // Dot centers are ~28 px apart (top arc) / ~30 px apart (RPM arc); the glow
    // leaves a ~2 px gap so neighbouring dots still read as separate lights.
    if (lit)
    {
      createDot(contentLayer, x, y, g.glowSize, color, LV_OPA_50);
      createDot(contentLayer, x, y, g.coreSize, color, LV_OPA_COVER);
    }
    else
    {
      createDot(contentLayer, x, y, g.offSize, 0x252525, LV_OPA_COVER);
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

// RPM as shown in numbers: rounded to 10. 0x202 gives a new value up to
// 100 times a second, and an exact last digit just flickers. The dots and the shift
// alert still use the exact RPM. Demo keeps 8888 (widest number).
int displayedRpm(int rpm)
{
  if (demoMode)
  {
    return rpm;
  }

  return (rpm + 5) / 10 * 10;
}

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
      shiftAlertDrawnRpm == displayedRpm(liveRpm))
  {
    return;
  }

  clearLayer(ringLayer);
  clearLayer(contentLayer);
  createSolidRect(contentLayer, LCD_WIDTH, LCD_HEIGHT, 0, 0, 0xFFFFFF, LV_OPA_COVER, 0);

  // Same title and value layout as the RPM screen (ring off positions,
  // since the ring is cleared), in red on the white background.
  char rpmText[16];
  snprintf(rpmText, sizeof(rpmText), "%d", displayedRpm(liveRpm));

  createLabel(contentLayer, "RPM", &Xolonium_pn4D60pt7b, 0xFF0000, 0, -120);
  createLabel(contentLayer, rpmText, &Xolonium_digits134, 0xFF0000, 0, -10);

  shiftAlertDrawn = true;
  shiftAlertDrawnScreen = currentScreen;
  shiftAlertDrawnRpm = displayedRpm(liveRpm);
}

