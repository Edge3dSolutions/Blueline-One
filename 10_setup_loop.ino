// Part of Blueline_One (see the tab order note at the top of Blueline_One.ino).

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

// LVGL clock (lv_tick_set_cb in setup).
uint32_t lvglTickMs()
{
  return (uint32_t)millis();
}

void setup()
{
  Serial.begin(115200);
  delay(2000);

  Serial.println();
  Serial.println("BlueLine One " FIRMWARE_VERSION);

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
  updateDisplayBrightness();   // starts at full brightness

  gfx->fillScreen(RGB565_BLACK);

  lv_init();

  // LVGL reads real time from millis(). With only lv_tick_inc(5) per pass
  // of loop(), its clock fell behind whenever a pass took longer than 5 ms
  // (a redraw, a touch), so its 33 ms screen refresh came late. The
  // lv_tick_inc() calls that remain are now ignored by LVGL.
  lv_tick_set_cb(lvglTickMs);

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

  // Screen refresh every 16 ms (up to ~60 per second) instead of lv_conf.h's
  // 33 ms. Changes reach the panel sooner after new data arrives; a refresh
  // with nothing changed costs almost nothing. Set back to 33 if touch or
  // swipes feel slower.
  lv_timer_set_period(lv_display_get_refr_timer(display), LVGL_REFRESH_MS);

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
  Serial.println("Ring colors: Settings -> SCREENS -> RING (on/off, presets and slider per screen)");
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
    if (fastBleRequestMs != 0 && millis() - fastBleRequestMs < FAST_BLE_DROP_MS)
    {
      fastBleBlocked = true;
      Serial.println("Fast BLE: link lost right after asking; staying at normal speed");
    }

    disconnectBle();
    obdLinkLost = false;
    redrawUI();
  }

  if (obdLiveDataChanged)
  {
    redrawLiveData();
  }

  // Day / night brightness (double tap) and the NIGHT page preview.
  updateDisplayBrightness();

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
