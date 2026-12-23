// Part of Blueline_One (see the tab order note at the top of Blueline_One.ino).

// =====================================================
// LVGL Flush
// =====================================================

// The CO5300 can only write windows that start on an even column/row and
// span an even number of pixels. Odd-aligned partial updates land shifted
// and leave garbled glyph fragments, so round every invalidated area out to
// even bounds before LVGL renders it. (Full-screen redraws are always
// aligned, which is why this only showed once pages redrew partially.)
// The 180-degree flip in my_disp_flush keeps the alignment: 465 - odd x2 is even.
void roundInvalidArea(lv_event_t *e)
{
  lv_area_t *area = (lv_area_t *)lv_event_get_param(e);

  area->x1 &= ~1;   // start down to even
  area->y1 &= ~1;
  area->x2 |= 1;    // end up to odd, so the width/height is even
  area->y2 |= 1;
}

void my_disp_flush(lv_display_t *disp, const lv_area_t *area, uint8_t *px_map)
{
  int32_t w = lv_area_get_width(area);
  int32_t h = lv_area_get_height(area);
  uint16_t *src = (uint16_t *)px_map;

  if (displayRotationMode == DISPLAY_ROTATION_INVERTED)
  {
    // Stable true 180-degree rotation.
    //
    // Reverse the active LVGL flush buffer IN PLACE. Because this is the
    // same buffer LVGL owns for the duration of the flush, the pixel data
    // remains valid until lv_display_flush_ready() is called.
    //
    // Reversing all pixels performs both axes at once:
    //   [top-left ... bottom-right]
    // becomes
    //   [bottom-right ... top-left]
    //
    // Then place the rotated rectangle at its 180-degree destination.
    int32_t pixelCount = w * h;

    for (int32_t i = 0, j = pixelCount - 1; i < j; i++, j--)
    {
      uint16_t temp = src[i];
      src[i] = src[j];
      src[j] = temp;
    }

    int32_t dstX = (LCD_WIDTH - 1) - area->x2;
    int32_t dstY = (LCD_HEIGHT - 1) - area->y2;

    gfx->draw16bitRGBBitmap(
      dstX,
      dstY,
      src,
      w,
      h
    );
  }
  else
  {
    gfx->draw16bitRGBBitmap(
      area->x1,
      area->y1,
      src,
      w,
      h
    );
  }

  lv_display_flush_ready(disp);
}

// =====================================================
// Utility
// =====================================================

bool isInRect(int touchX, int touchY, int x, int y, int w, int h)
{
  return touchX >= x &&
         touchX <= x + w &&
         touchY >= y &&
         touchY <= y + h;
}

// Deletes the children one by one instead of lv_obj_clean(), which
// invalidates the whole (full-screen) layer first. This way only the areas
// the old and new objects cover get re-rendered. (LVGL still falls back to a
// full-screen redraw when a page has more than ~32 separate objects, e.g.
// the shift-light dots.)
void clearLayer(lv_obj_t *layer)
{
  if (layer == nullptr)
  {
    return;
  }

  // The RPM page's kept objects are deleted with the layer.
  if (layer == contentLayer)
  {
    rpmPageBuilt = false;
    rpmPageValueLabel = nullptr;
    rpmPageLatencyLabel = nullptr;
    allInOnePageBuilt = false;
    allInOneSpeedLabel = nullptr;
    allInOneUnitLabel = nullptr;
    allInOneThrottleValueLabel = nullptr;
    allInOneRpmValueLabel = nullptr;
    allInOneLatencyLabel = nullptr;
  }

  uint32_t count = lv_obj_get_child_count(layer);

  while (count > 0)
  {
    count--;
    lv_obj_delete(lv_obj_get_child(layer, (int32_t)count));
  }
}

lv_obj_t *createSolidRect(
  lv_obj_t *parent,
  int w,
  int h,
  int x,
  int y,
  uint32_t color,
  lv_opa_t opacity,
  int radius
)
{
  lv_obj_t *obj = lv_obj_create(parent);
  lv_obj_set_size(obj, w, h);
  lv_obj_align(obj, LV_ALIGN_CENTER, x, y);
  lv_obj_set_style_bg_color(obj, lv_color_hex(color), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(obj, opacity, LV_PART_MAIN);
  lv_obj_set_style_border_width(obj, 0, LV_PART_MAIN);
  lv_obj_set_style_radius(obj, radius, LV_PART_MAIN);
  lv_obj_set_style_pad_all(obj, 0, LV_PART_MAIN);
  lv_obj_clear_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
  return obj;
}

// =====================================================
// LVGL Helpers
// =====================================================

lv_obj_t *createRing(
  lv_obj_t *parent,
  int size,
  int borderWidth,
  uint32_t color,
  lv_opa_t opacity
)
{
  lv_obj_t *ring = lv_obj_create(parent);

  lv_obj_set_size(ring, size, size);
  lv_obj_center(ring);

  lv_obj_set_style_bg_opa(ring, LV_OPA_TRANSP, LV_PART_MAIN);
  lv_obj_set_style_border_color(ring, lv_color_hex(color), LV_PART_MAIN);
  lv_obj_set_style_border_width(ring, borderWidth, LV_PART_MAIN);
  lv_obj_set_style_border_opa(ring, opacity, LV_PART_MAIN);
  lv_obj_set_style_radius(ring, LV_RADIUS_CIRCLE, LV_PART_MAIN);
  lv_obj_set_style_pad_all(ring, 0, LV_PART_MAIN);
  lv_obj_set_style_outline_width(ring, 0, LV_PART_MAIN);
  lv_obj_set_style_shadow_width(ring, 0, LV_PART_MAIN);

  lv_obj_clear_flag(ring, LV_OBJ_FLAG_SCROLLABLE);

  return ring;
}

lv_obj_t *createLabel(
  lv_obj_t *parent,
  const char *text,
  const lv_font_t *font,
  uint32_t color,
  int x,
  int y
)
{
  lv_obj_t *label = lv_label_create(parent);

  lv_label_set_text(label, text);
  lv_obj_set_style_text_font(label, font, LV_PART_MAIN);
  lv_obj_set_style_text_color(label, lv_color_hex(color), LV_PART_MAIN);
  lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
  lv_obj_align(label, LV_ALIGN_CENTER, x, y);

  return label;
}

lv_obj_t *createButton(
  lv_obj_t *parent,
  const char *text,
  int x,
  int y,
  int w,
  int h,
  uint32_t borderColor,
  uint32_t textColor
)
{
  lv_obj_t *btn = lv_obj_create(parent);

  lv_obj_set_size(btn, w, h);
  lv_obj_align(btn, LV_ALIGN_TOP_LEFT, x, y);

  lv_obj_set_style_bg_opa(btn, LV_OPA_TRANSP, LV_PART_MAIN);
  lv_obj_set_style_border_color(btn, lv_color_hex(borderColor), LV_PART_MAIN);
  lv_obj_set_style_border_width(btn, 2, LV_PART_MAIN);
  lv_obj_set_style_radius(btn, 10, LV_PART_MAIN);
  lv_obj_set_style_pad_all(btn, 0, LV_PART_MAIN);

  lv_obj_clear_flag(btn, LV_OBJ_FLAG_SCROLLABLE);

  lv_obj_t *label = lv_label_create(btn);
  lv_label_set_text(label, text);
  lv_obj_set_style_text_font(label, &Xolonium_pn4D18pt7b, LV_PART_MAIN);
  lv_obj_set_style_text_color(label, lv_color_hex(textColor), LV_PART_MAIN);

  lv_obj_center(label);

  return btn;
}

lv_obj_t *createBigButton(
  lv_obj_t *parent,
  const char *text,
  int x,
  int y,
  int w,
  int h,
  uint32_t borderColor,
  uint32_t textColor
)
{
  lv_obj_t *btn = lv_obj_create(parent);

  lv_obj_set_size(btn, w, h);
  lv_obj_align(btn, LV_ALIGN_TOP_LEFT, x, y);

  lv_obj_set_style_bg_opa(btn, LV_OPA_TRANSP, LV_PART_MAIN);
  lv_obj_set_style_border_color(btn, lv_color_hex(borderColor), LV_PART_MAIN);
  lv_obj_set_style_border_width(btn, 2, LV_PART_MAIN);
  lv_obj_set_style_radius(btn, 10, LV_PART_MAIN);
  lv_obj_set_style_pad_all(btn, 0, LV_PART_MAIN);

  lv_obj_clear_flag(btn, LV_OBJ_FLAG_SCROLLABLE);

  lv_obj_t *label = lv_label_create(btn);
  lv_label_set_text(label, text);

  // Bigger + / - text
  lv_obj_set_style_text_font(label, &Xolonium_pn4D32pt7b, LV_PART_MAIN);
  lv_obj_set_style_text_color(label, lv_color_hex(textColor), LV_PART_MAIN);

  lv_obj_center(label);

  return btn;
}


lv_obj_t *createCircleMenuButton(
  lv_obj_t *parent,
  const char *symbol,
  const char *labelText,
  int cx,
  int cy,
  uint32_t borderColor,
  uint32_t symbolColor,
  uint32_t labelColor
)
{
  const int circleSize = 76;

  int offsetX = cx - (LCD_WIDTH / 2);
  int offsetY = cy - (LCD_HEIGHT / 2);

  // Circle tap target
  lv_obj_t *circle = lv_obj_create(parent);
  lv_obj_set_size(circle, circleSize, circleSize);
  lv_obj_align(circle, LV_ALIGN_CENTER, offsetX, offsetY);

  lv_obj_set_style_bg_opa(circle, LV_OPA_TRANSP, LV_PART_MAIN);
  lv_obj_set_style_border_color(circle, lv_color_hex(borderColor), LV_PART_MAIN);
  lv_obj_set_style_border_width(circle, 3, LV_PART_MAIN);
  lv_obj_set_style_radius(circle, LV_RADIUS_CIRCLE, LV_PART_MAIN);
  lv_obj_set_style_pad_all(circle, 0, LV_PART_MAIN);
  lv_obj_clear_flag(circle, LV_OBJ_FLAG_SCROLLABLE);

  // Soft inner glow
  lv_obj_t *glow = lv_obj_create(parent);
  lv_obj_set_size(glow, circleSize - 12, circleSize - 12);
  lv_obj_align(glow, LV_ALIGN_CENTER, offsetX, offsetY);
  lv_obj_set_style_bg_color(glow, lv_color_hex(borderColor), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(glow, LV_OPA_20, LV_PART_MAIN);
  lv_obj_set_style_border_width(glow, 0, LV_PART_MAIN);
  lv_obj_set_style_radius(glow, LV_RADIUS_CIRCLE, LV_PART_MAIN);
  lv_obj_set_style_pad_all(glow, 0, LV_PART_MAIN);
  lv_obj_clear_flag(glow, LV_OBJ_FLAG_SCROLLABLE);

  // Keep the border above the glow
  lv_obj_move_foreground(circle);

  lv_obj_t *symbolLabel = lv_label_create(circle);
  lv_label_set_text(symbolLabel, symbol);
  lv_obj_set_style_text_font(symbolLabel, &Xolonium_pn4D24pt7b, LV_PART_MAIN);
  lv_obj_set_style_text_color(symbolLabel, lv_color_hex(symbolColor), LV_PART_MAIN);
  lv_obj_center(symbolLabel);

  lv_obj_t *textLabel = lv_label_create(parent);
  lv_label_set_text(textLabel, labelText);

  // Keep all BLE menu labels the same size, including RECONNECT
  lv_obj_set_style_text_font(textLabel, &Xolonium_pn4D18pt7b, LV_PART_MAIN);

  lv_obj_set_style_text_color(textLabel, lv_color_hex(labelColor), LV_PART_MAIN);
  lv_obj_set_style_text_align(textLabel, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
  lv_obj_align(textLabel, LV_ALIGN_CENTER, offsetX, offsetY + 56);

  return circle;
}

lv_obj_t *createCircleButtonCustom(
  lv_obj_t *parent,
  const char *symbol,
  const char *labelText,
  int cx,
  int cy,
  int circleSize,
  int labelOffsetY,
  const lv_font_t *symbolFont,
  const lv_font_t *labelFont,
  uint32_t borderColor,
  uint32_t symbolColor,
  uint32_t labelColor
)
{
  int offsetX = cx - (LCD_WIDTH / 2);
  int offsetY = cy - (LCD_HEIGHT / 2);

  lv_obj_t *circle = lv_obj_create(parent);
  lv_obj_set_size(circle, circleSize, circleSize);
  lv_obj_align(circle, LV_ALIGN_CENTER, offsetX, offsetY);

  lv_obj_set_style_bg_opa(circle, LV_OPA_TRANSP, LV_PART_MAIN);
  lv_obj_set_style_border_color(circle, lv_color_hex(borderColor), LV_PART_MAIN);
  lv_obj_set_style_border_width(circle, 3, LV_PART_MAIN);
  lv_obj_set_style_radius(circle, LV_RADIUS_CIRCLE, LV_PART_MAIN);
  lv_obj_set_style_pad_all(circle, 0, LV_PART_MAIN);
  lv_obj_clear_flag(circle, LV_OBJ_FLAG_SCROLLABLE);

  lv_obj_t *glow = lv_obj_create(parent);
  lv_obj_set_size(glow, circleSize - 12, circleSize - 12);
  lv_obj_align(glow, LV_ALIGN_CENTER, offsetX, offsetY);
  lv_obj_set_style_bg_color(glow, lv_color_hex(borderColor), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(glow, LV_OPA_20, LV_PART_MAIN);
  lv_obj_set_style_border_width(glow, 0, LV_PART_MAIN);
  lv_obj_set_style_radius(glow, LV_RADIUS_CIRCLE, LV_PART_MAIN);
  lv_obj_set_style_pad_all(glow, 0, LV_PART_MAIN);
  lv_obj_clear_flag(glow, LV_OBJ_FLAG_SCROLLABLE);

  lv_obj_move_foreground(circle);

  lv_obj_t *symbolLabel = lv_label_create(circle);
  lv_label_set_text(symbolLabel, symbol);
  lv_obj_set_style_text_font(symbolLabel, symbolFont, LV_PART_MAIN);
  lv_obj_set_style_text_color(symbolLabel, lv_color_hex(symbolColor), LV_PART_MAIN);
  lv_obj_center(symbolLabel);

  lv_obj_t *textLabel = lv_label_create(parent);
  lv_label_set_text(textLabel, labelText);
  lv_obj_set_style_text_font(textLabel, labelFont, LV_PART_MAIN);
  lv_obj_set_style_text_color(textLabel, lv_color_hex(labelColor), LV_PART_MAIN);
  lv_obj_set_style_text_align(textLabel, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
  lv_obj_align(textLabel, LV_ALIGN_CENTER, offsetX, offsetY + labelOffsetY);

  return circle;
}

lv_obj_t *createDot(
  lv_obj_t *parent,
  int x,
  int y,
  int size,
  uint32_t color,
  lv_opa_t opacity
)
{
  lv_obj_t *dot = lv_obj_create(parent);

  lv_obj_set_size(dot, size, size);
  lv_obj_align(dot, LV_ALIGN_CENTER, x, y);

  lv_obj_set_style_bg_color(dot, lv_color_hex(color), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(dot, opacity, LV_PART_MAIN);
  lv_obj_set_style_border_width(dot, 0, LV_PART_MAIN);
  lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, LV_PART_MAIN);
  lv_obj_set_style_pad_all(dot, 0, LV_PART_MAIN);

  lv_obj_clear_flag(dot, LV_OBJ_FLAG_SCROLLABLE);

  return dot;
}

// =====================================================
// Bluetooth / Gear Icons
// =====================================================

void openBleMenu()
{
  bleMenuState = BLE_MENU_MAIN;
  bleStatusText = bleConnected ? "CONNECTED" : "READY";
  currentScreen = SCREEN_BLE_MENU;
  redrawUI();
}

void drawCoolantIcon(uint32_t iconColor)
{
  // Simple dashboard-style coolant thermometer icon.
  // Uses LVGL shapes instead of emoji so it renders consistently.

  const int stemX = 0;
  const int stemY = 96;   // +30 px lower than the original 66
  const int bulbY = 130;  // +30 px lower than the original 100

  // Soft glow behind the thermometer bulb.
  createDot(contentLayer, stemX, bulbY, 38, iconColor, LV_OPA_20);

  // Thermometer stem and bulb.
  createSolidRect(contentLayer, 10, 58, stemX, stemY, iconColor, LV_OPA_COVER, 5);
  createDot(contentLayer, stemX, bulbY, 28, iconColor, LV_OPA_COVER);

  // Thermometer tick marks.
  createSolidRect(contentLayer, 17, 4, stemX + 14, stemY - 18, iconColor, LV_OPA_COVER, 2);
  createSolidRect(contentLayer, 14, 4, stemX + 12, stemY - 5, iconColor, LV_OPA_COVER, 2);
  createSolidRect(contentLayer, 17, 4, stemX + 14, stemY + 8, iconColor, LV_OPA_COVER, 2);

  // Coolant wave lines below the bulb.
  createSolidRect(contentLayer, 20, 4, -24, 153, iconColor, LV_OPA_COVER, 2);
  createSolidRect(contentLayer, 24, 4, 0, 153, iconColor, LV_OPA_COVER, 2);
  createSolidRect(contentLayer, 20, 4, 24, 153, iconColor, LV_OPA_COVER, 2);

  createSolidRect(contentLayer, 20, 4, -14, 164, iconColor, LV_OPA_80, 2);
  createSolidRect(contentLayer, 24, 4, 10, 164, iconColor, LV_OPA_80, 2);
}

void drawIntakeAirIcon(uint32_t iconColor)
{
  // Simple intake-air icon drawn with LVGL shapes:
  // filter box on the left, airflow lines and dots moving right.

  const int iconY = 102;  // +20 px lower

  // Soft glow behind the intake icon.
  createDot(contentLayer, 0, iconY, 96, iconColor, LV_OPA_10);

  // Filter box outline.
  lv_obj_t *filterBox = lv_obj_create(contentLayer);
  lv_obj_set_size(filterBox, 64, 56);
  lv_obj_align(filterBox, LV_ALIGN_CENTER, -52, iconY);
  lv_obj_set_style_bg_opa(filterBox, LV_OPA_TRANSP, LV_PART_MAIN);
  lv_obj_set_style_border_color(filterBox, lv_color_hex(iconColor), LV_PART_MAIN);
  lv_obj_set_style_border_width(filterBox, 4, LV_PART_MAIN);
  lv_obj_set_style_radius(filterBox, 6, LV_PART_MAIN);
  lv_obj_set_style_pad_all(filterBox, 0, LV_PART_MAIN);
  lv_obj_clear_flag(filterBox, LV_OBJ_FLAG_SCROLLABLE);

  // Filter ribs.
  createSolidRect(contentLayer, 5, 38, -70, iconY, iconColor, LV_OPA_COVER, 2);
  createSolidRect(contentLayer, 5, 38, -58, iconY, iconColor, LV_OPA_COVER, 2);
  createSolidRect(contentLayer, 5, 38, -46, iconY, iconColor, LV_OPA_COVER, 2);
  createSolidRect(contentLayer, 5, 38, -34, iconY, iconColor, LV_OPA_COVER, 2);

  // Intake neck / airflow path.
  createSolidRect(contentLayer, 34, 7, -6, iconY - 17, iconColor, LV_OPA_COVER, 4);
  createSolidRect(contentLayer, 34, 7, -6, iconY + 17, iconColor, LV_OPA_COVER, 4);

  // Airflow lines.
  createSolidRect(contentLayer, 42, 5, 42, iconY - 20, iconColor, LV_OPA_COVER, 3);
  createSolidRect(contentLayer, 34, 5, 48, iconY, iconColor, LV_OPA_COVER, 3);
  createSolidRect(contentLayer, 42, 5, 42, iconY + 20, iconColor, LV_OPA_COVER, 3);

  // Air dots.
  createDot(contentLayer, 78, iconY - 20, 9, iconColor, LV_OPA_COVER);
  createDot(contentLayer, 86, iconY, 9, iconColor, LV_OPA_90);
  createDot(contentLayer, 78, iconY + 20, 9, iconColor, LV_OPA_80);
}

