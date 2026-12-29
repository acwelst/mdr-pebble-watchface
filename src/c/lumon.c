#include <pebble.h>

// MacroData Refinement: a Lumon terminal watchface for Pebble Time 2 (emery).
//
// Layout (200x228 on emery, drawn relative to the window bounds):
//   top bar    location from the phone (left), Lumon logo (right)
//   grid       6x4 field of random digits; the row above the time and the
//              digits left of the time are drawn larger, like the
//              cursor-hover swell in the show
//   time       four large 24h digits, bottom right, no colon
//   bottom     DATE / STEP / WTHR / BATT boxes, like the refinement bins
//
// On wake (backlight on) the digits wobble/float and the time digits grow
// into place over about a second. A tap/shake reshuffles the grid digits.
// The grid also drifts throughout the day: a few digits change each minute.

#define GRID_COLS 7
#define GRID_ROWS 7
#define ANIM_FRAMES 12
#define ANIM_FRAME_MS 90

#define PERSIST_LOCATION 1
#define PERSIST_TEMPERATURE 2
#define PERSIST_HAS_TEMPERATURE 3

static Window *s_window;
static Layer *s_canvas;

static char s_grid[GRID_ROWS][GRID_COLS];
static char s_time[5] = "0000";
static char s_location[24] = "Locating";
static int32_t s_temperature = 0;
static bool s_has_temperature = false;
static int s_battery_percent = 100;
static int s_steps = 0;
static int s_day = 1;

static int s_anim_frame = -1;
static GFont s_font_time_30;
static GFont s_font_time_36;
static GFont s_font_time_44;
static GFont s_font_time_52;
static AppTimer *s_anim_timer = NULL;

static uint32_t prv_rand_state = 0x2f6e2b1d;

static uint32_t prv_rand(void) {
  // splitmix32: good enough for scary numbers.
  prv_rand_state += 0x9e3779b9;
  uint32_t z = prv_rand_state;
  z = (z ^ (z >> 16)) * 0x85ebca6b;
  z = (z ^ (z >> 13)) * 0xc2b2ae35;
  return z ^ (z >> 16);
}

static void prv_reshuffle_all(void) {
  for (int row = 0; row < GRID_ROWS; row++) {
    for (int col = 0; col < GRID_COLS; col++) {
      s_grid[row][col] = '0' + (prv_rand() % 10);
    }
  }
}

static void prv_reshuffle_some(int count) {
  for (int i = 0; i < count; i++) {
    s_grid[prv_rand() % GRID_ROWS][prv_rand() % GRID_COLS] =
        '0' + (prv_rand() % 10);
  }
}

static void prv_update_clock(void) {
  time_t now = time(NULL);
  struct tm *tick_time = localtime(&now);
  strftime(s_time, sizeof(s_time), "%H%M", tick_time);
  s_day = tick_time->tm_mday;
  s_steps = (int)health_service_sum_today(HealthMetricStepCount);
  s_battery_percent = battery_state_service_peek().charge_percent;
}

static void prv_mark_dirty(void) {
  if (s_canvas) {
    layer_mark_dirty(s_canvas);
  }
}

// --- Animation ------------------------------------------------------------

static void prv_anim_timer_callback(void *data) {
  s_anim_timer = NULL;
  s_anim_frame++;
  if (s_anim_frame >= ANIM_FRAMES) {
    s_anim_frame = -1;
  } else {
    s_anim_timer = app_timer_register(ANIM_FRAME_MS, prv_anim_timer_callback, NULL);
  }
  prv_mark_dirty();
}

static void prv_start_animation(void) {
  s_anim_frame = 0;
  if (s_anim_timer) {
    app_timer_cancel(s_anim_timer);
  }
  s_anim_timer = app_timer_register(ANIM_FRAME_MS, prv_anim_timer_callback, NULL);
  prv_mark_dirty();
}

// Wobble offset for a digit while animating: a small float that decays.
static GPoint prv_wobble(int seed) {
  if (s_anim_frame < 0) {
    return GPoint(0, 0);
  }
  int32_t amplitude = (ANIM_FRAMES - s_anim_frame) / 3;  // 4 -> 0 px
  int32_t angle_x = (seed * 47 + s_anim_frame * 60) % 360;
  int32_t angle_y = (seed * 91 + s_anim_frame * 45) % 360;
  return GPoint(
      (int16_t)(sin_lookup(DEG_TO_TRIGANGLE(angle_x)) * amplitude / TRIG_MAX_RATIO),
      (int16_t)(cos_lookup(DEG_TO_TRIGANGLE(angle_y)) * amplitude / TRIG_MAX_RATIO));
}

static GFont prv_time_font(void) {
  // Bundled Noto Sans Medium: the system fonts jump from light to bold
  // at this size, and the time digits need the weight in between.
#ifdef PBL_ROUND
  if (s_anim_frame >= 0 && s_anim_frame < 3) {
    return s_font_time_30;
  }
  if (s_anim_frame >= 0 && s_anim_frame < 6) {
    return s_font_time_36;
  }
  return s_font_time_44;
#else
  if (s_anim_frame >= 0 && s_anim_frame < 3) {
    return s_font_time_30;
  }
  if (s_anim_frame >= 0 && s_anim_frame < 6) {
    return s_font_time_36;
  }
  return s_font_time_44;
#endif
}

// Font-size falloff by distance from the time digits, like the swell
// around the cursor in the show: 42 -> 28 -> 24 -> 18 -> 14.
static GFont prv_tier_font(int tier) {
  // During the wake animation every tier steps up briefly, then settles.
  if (s_anim_frame >= 0 && s_anim_frame < 6 && tier > 0) {
    tier--;
  }
  switch (tier) {
    case 0: return fonts_get_system_font(FONT_KEY_GOTHIC_28);
    case 1: return fonts_get_system_font(FONT_KEY_GOTHIC_24);
    case 2: return fonts_get_system_font(FONT_KEY_GOTHIC_18);
    default: return fonts_get_system_font(FONT_KEY_GOTHIC_14);
  }
}

static int prv_tier_height(int tier) {
  if (s_anim_frame >= 0 && s_anim_frame < 6 && tier > 0) {
    tier--;
  }
  switch (tier) {
    case 0: return 28;
    case 1: return 24;
    case 2: return 18;
    default: return 14;
  }
}

static GColor prv_tier_color(int tier) {
  switch (tier) {
    case 0: return COLOR_FALLBACK(GColorCeleste, GColorWhite);
    case 1: return COLOR_FALLBACK(GColorElectricBlue, GColorWhite);
    case 2: return COLOR_FALLBACK(GColorCyan, GColorWhite);
    default: return COLOR_FALLBACK(GColorPictonBlue, GColorWhite);
  }
}

// --- Drawing --------------------------------------------------------------

static void prv_draw_centered(GContext *ctx, const char *text, GFont font,
                              GRect box) {
  graphics_draw_text(ctx, text, font, box, GTextOverflowModeFill,
                     GTextAlignmentCenter, NULL);
}

static void prv_draw_ellipse(GContext *ctx, int cx, int cy, int rx, int ry) {
  GPoint prev = GPoint(cx + rx, cy);
  for (int deg = 10; deg <= 360; deg += 10) {
    GPoint point = GPoint(
        cx + cos_lookup(DEG_TO_TRIGANGLE(deg)) * rx / TRIG_MAX_RATIO,
        cy + sin_lookup(DEG_TO_TRIGANGLE(deg)) * ry / TRIG_MAX_RATIO);
    graphics_draw_line(ctx, prev, point);
    prev = point;
  }
}

static void prv_draw_logo(GContext *ctx, GRect box) {
  // Simple globe: three ellipses of different widths, same height,
  // with the wordmark over the top. Nothing else.
  int cx = box.origin.x + box.size.w / 2;
  int cy = box.origin.y + box.size.h / 2;
  int rx = box.size.w / 2 - 1;
  int ry = box.size.h / 2 - 1;
  graphics_context_set_stroke_color(ctx, COLOR_FALLBACK(GColorCyan, GColorWhite));
  graphics_context_set_stroke_width(ctx, 1);
  prv_draw_ellipse(ctx, cx, cy, rx, ry);
  prv_draw_ellipse(ctx, cx, cy, rx * 5 / 8, ry);
  prv_draw_ellipse(ctx, cx, cy, rx * 2 / 7, ry);
  graphics_context_set_text_color(ctx, COLOR_FALLBACK(GColorCeleste, GColorWhite));
  prv_draw_centered(ctx, "LUMON", fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
                    GRect(box.origin.x, cy - 9, box.size.w, 18));
}

static void prv_draw_bottom_boxes(GContext *ctx, GRect bounds, int top) {
  const char *labels[4] = {"DATE", "STEP", "WTHR", "BATT"};
  char values[4][12];
  snprintf(values[0], sizeof(values[0]), "%d", s_day);
  if (s_steps >= 10000) {
    snprintf(values[1], sizeof(values[1]), "%d.%dk", s_steps / 1000,
             (s_steps % 1000) / 100);
  } else {
    snprintf(values[1], sizeof(values[1]), "%d", s_steps);
  }
  if (s_has_temperature) {
    snprintf(values[2], sizeof(values[2]), "%d\xc2\xb0" "C", (int)s_temperature);
  } else {
    snprintf(values[2], sizeof(values[2]), "--");
  }
  snprintf(values[3], sizeof(values[3]), "%d%%", s_battery_percent);

  int margin = 4;
  int gap = 3;
  int box_w = (bounds.size.w - margin * 2 - gap * 3) / 4;
  int label_h = 17;
  int value_h = 21;

  graphics_context_set_stroke_width(ctx, 1);
  for (int i = 0; i < 4; i++) {
    int x = margin + i * (box_w + gap);
    graphics_context_set_stroke_color(ctx, COLOR_FALLBACK(GColorCyan, GColorWhite));
    graphics_draw_rect(ctx, GRect(x, top, box_w, label_h));
    graphics_draw_rect(ctx, GRect(x, top + label_h + 2, box_w, value_h));
    graphics_context_set_text_color(ctx, COLOR_FALLBACK(GColorCeleste, GColorWhite));
    prv_draw_centered(ctx, labels[i], fonts_get_system_font(FONT_KEY_GOTHIC_14),
                      GRect(x, top, box_w, label_h));
    prv_draw_centered(ctx, values[i], fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD),
                      GRect(x, top + label_h + 2, box_w, value_h));
  }
}


// --- Round layout (gabbro, Pebble Round 2) --------------------------------
// Time in the centre, grid digits around it swelling towards the centre,
// logo and location at the top, stats in a div across the bottom.

// Horizontal line across the full width of the circle at a given y.
static void prv_draw_chord(GContext *ctx, int cx, int radius, int y) {
  int dy = y - radius;
  int half = 0;
  while ((half + 1) * (half + 1) + dy * dy <= radius * radius) {
    half++;
  }
  graphics_context_set_stroke_color(ctx, COLOR_FALLBACK(GColorCyan, GColorWhite));
  graphics_context_set_stroke_width(ctx, 1);
  graphics_draw_line(ctx, GPoint(cx - half, y), GPoint(cx + half, y));
}

static void prv_draw_stats_row(GContext *ctx, int center_x, int top, int col_w) {
  const char *labels[4] = {"DATE", "STEP", "WTHR", "BATT"};
  char values[4][12];
  snprintf(values[0], sizeof(values[0]), "%d", s_day);
  if (s_steps >= 10000) {
    snprintf(values[1], sizeof(values[1]), "%d.%dk", s_steps / 1000,
             (s_steps % 1000) / 100);
  } else {
    snprintf(values[1], sizeof(values[1]), "%d", s_steps);
  }
  if (s_has_temperature) {
    snprintf(values[2], sizeof(values[2]), "%d\xc2\xb0" "C", (int)s_temperature);
  } else {
    snprintf(values[2], sizeof(values[2]), "--");
  }
  snprintf(values[3], sizeof(values[3]), "%d%%", s_battery_percent);
  for (int i = 0; i < 4; i++) {
    int x = center_x - 2 * col_w + i * col_w;
    graphics_context_set_text_color(ctx, COLOR_FALLBACK(GColorCyan, GColorWhite));
    prv_draw_centered(ctx, labels[i], fonts_get_system_font(FONT_KEY_GOTHIC_14),
                      GRect(x - 6, top, col_w + 12, 16));
    graphics_context_set_text_color(ctx, COLOR_FALLBACK(GColorCeleste, GColorWhite));
    prv_draw_centered(ctx, values[i], fonts_get_system_font(FONT_KEY_GOTHIC_18),
                      GRect(x - 6, top + 15, col_w + 12, 20));
  }
}

static void prv_canvas_update_round(GContext *ctx, GRect bounds) {
  int w = bounds.size.w;
  int cx = w / 2;
  int cy = bounds.size.h / 2;

  // Top div: double bar edge to edge, running through the logo,
  // like the square face. Location under it.
  prv_draw_chord(ctx, cx, w / 2, 20);
  prv_draw_chord(ctx, cx, w / 2, 34);
  prv_draw_logo(ctx, GRect(cx - 34, 14, 68, 26));  // centre on the lattice
  graphics_context_set_text_color(ctx, COLOR_FALLBACK(GColorCeleste, GColorWhite));
  prv_draw_centered(ctx, s_location, fonts_get_system_font(FONT_KEY_GOTHIC_14),
                    GRect(cx - 60, 40, 120, 18));

  // Grid digits on a lattice around the centre. Cells the time occupies
  // and cells outside the circle are skipped; size and brightness fall
  // off with distance from the centre.
  int cell_w = 32;
  int cell_h = 32;
  for (int row = 0; row < GRID_ROWS; row++) {
    for (int col = 0; col < GRID_COLS; col++) {
      int dx = col - 3;
      int dy = row - 3;
      int center_x = cx + dx * cell_w;
      int center_y = cy + dy * cell_h;
      int dist2 = dx * dx + dy * dy;
      if (dist2 > 13) {
        continue;  // outside the circle / into the stats div
      }
      if (dy == 0 && dx >= -2 && dx <= 2) {
        continue;  // the time lives here
      }
      if (center_y > cy + 66 || center_y < 60) {
        continue;  // keep clear of the logo/location and the bottom div
      }
      int tier = (dy == 0) ? 0 : (dist2 <= 5) ? 1 : (dist2 <= 9) ? 2 : 3;
      char digit[2] = {s_grid[row][col], '\0'};
      GPoint offset = prv_wobble(row * GRID_COLS + col);
      int font_h = prv_tier_height(tier);
      graphics_context_set_text_color(ctx, prv_tier_color(tier));
      prv_draw_centered(ctx, digit, prv_tier_font(tier),
                        GRect(center_x - cell_w / 2 + offset.x,
                              center_y - font_h / 2 + offset.y,
                              cell_w, font_h + 4));
    }
  }

  // Time, dead centre.
  int digit_w = 32;
  for (int i = 0; i < 4; i++) {
    char digit[2] = {s_time[i], '\0'};
    GPoint offset = prv_wobble(200 + i);
    graphics_context_set_text_color(ctx, COLOR_FALLBACK(GColorCeleste, GColorWhite));
    prv_draw_centered(ctx, digit, prv_time_font(),
                      GRect(cx - 2 * digit_w + i * digit_w + offset.x,
                            cy - 26 + offset.y, digit_w, 52));
  }

  // Bottom div: divider chord, then the four stats.
  int div_y = bounds.size.h - 52;
  prv_draw_chord(ctx, cx, w / 2, div_y);
  prv_draw_stats_row(ctx, cx, div_y + 4, 32);
}

static void prv_canvas_update(Layer *layer, GContext *ctx) {
  GRect bounds = layer_get_bounds(layer);
  int w = bounds.size.w;
  int h = bounds.size.h;

  graphics_context_set_fill_color(ctx, GColorBlack);
  graphics_fill_rect(ctx, bounds, 0, GCornerNone);

#ifdef PBL_ROUND
  prv_canvas_update_round(ctx, bounds);
  return;
#endif

  // Top bar: location left, logo right.
  graphics_context_set_stroke_color(ctx, COLOR_FALLBACK(GColorCyan, GColorWhite));
  graphics_context_set_stroke_width(ctx, 1);
  graphics_draw_rect(ctx, GRect(4, 4, w - 8, 22));
  graphics_context_set_text_color(ctx, COLOR_FALLBACK(GColorCeleste, GColorWhite));
  graphics_draw_text(ctx, s_location, fonts_get_system_font(FONT_KEY_GOTHIC_14),
                     GRect(10, 7, w - 96, 18), GTextOverflowModeTrailingEllipsis,
                     GTextAlignmentLeft, NULL);
  prv_draw_logo(ctx, GRect(w - 74, 0, 68, 30));

  // Grid of scary numbers, on a regular lattice. Each digit's size and
  // brightness fall off with its distance from the time digits.
  int bottom_top = h - 44;
  int time_center_y = bottom_top - 34;
  int cell_w = (w - 8) / 6;
  int row_pitch = 25;
  int last_row_center_y = time_center_y - 38;

  for (int row = 0; row < 4; row++) {
    int center_y = last_row_center_y - (3 - row) * row_pitch;
    for (int col = 0; col < 6; col++) {
      int center_x = 4 + col * cell_w + cell_w / 2;
      // Distance in cells from the nearest time digit (bottom-right 4).
      int dx = col < 2 ? 2 - col : 0;
      int dy = 4 - row;
      int tier = dx + dy - 1;
      if (tier > 3) {
        tier = 3;
      }
      char digit[2] = {s_grid[row][col], '\0'};
      GPoint offset = prv_wobble(row * GRID_COLS + col);
      int font_h = prv_tier_height(tier);
      graphics_context_set_text_color(ctx, prv_tier_color(tier));
      prv_draw_centered(ctx, digit, prv_tier_font(tier),
                        GRect(center_x - cell_w / 2 + offset.x,
                              center_y - font_h / 2 + offset.y,
                              cell_w, font_h + 4));
    }
  }

  // Time row: two neighbour digits, then the four large time digits,
  // all sharing the same centre line.
  for (int i = 0; i < 2; i++) {
    char digit[2] = {s_grid[3][i], '\0'};
    GPoint offset = prv_wobble(100 + i);
    int center_x = 4 + i * cell_w + cell_w / 2;
    int tier = (i == 1) ? 0 : 1;
    graphics_context_set_text_color(ctx, prv_tier_color(tier));
    prv_draw_centered(ctx, digit, prv_tier_font(tier),
                      GRect(center_x - cell_w / 2 + offset.x,
                            time_center_y - 14 + offset.y, cell_w, 32));
  }
  int time_x = 4 + 2 * cell_w;
  int digit_w = (w - 4 - time_x) / 4;
  for (int i = 0; i < 4; i++) {
    char digit[2] = {s_time[i], '\0'};
    GPoint offset = prv_wobble(200 + i);
    graphics_context_set_text_color(ctx, COLOR_FALLBACK(GColorCeleste, GColorWhite));
    prv_draw_centered(ctx, digit, prv_time_font(),
                      GRect(time_x + i * digit_w + offset.x,
                            time_center_y - 24 + offset.y, digit_w, 48));
  }

  // Divider above the bins, then the bins.
  graphics_context_set_stroke_color(ctx, COLOR_FALLBACK(GColorCyan, GColorWhite));
  graphics_draw_line(ctx, GPoint(0, bottom_top - 4), GPoint(w, bottom_top - 4));
  prv_draw_bottom_boxes(ctx, bounds, bottom_top);
}

// --- Events ---------------------------------------------------------------

static void prv_tick_handler(struct tm *tick_time, TimeUnits units_changed) {
  prv_update_clock();
  prv_reshuffle_some(8);  // the numbers drift throughout the day
  prv_mark_dirty();
}

static void prv_backlight_handler(bool on) {
  if (on) {
    prv_start_animation();  // wake: digits float and the time grows in
  }
}

static void prv_tap_handler(AccelAxisType axis, int32_t direction) {
  prv_reshuffle_all();  // shake: new scary numbers, time untouched
  prv_start_animation();
}

static void prv_battery_handler(BatteryChargeState charge) {
  s_battery_percent = charge.charge_percent;
  prv_mark_dirty();
}

static void prv_inbox_received(DictionaryIterator *iterator, void *context) {
  Tuple *location_tuple = dict_find(iterator, MESSAGE_KEY_LOCATION);
  if (location_tuple) {
    snprintf(s_location, sizeof(s_location), "%s",
             location_tuple->value->cstring);
    persist_write_string(PERSIST_LOCATION, s_location);
  }
  Tuple *temp_tuple = dict_find(iterator, MESSAGE_KEY_TEMPERATURE);
  if (temp_tuple) {
    s_temperature = temp_tuple->value->int32;
    s_has_temperature = true;
    persist_write_int(PERSIST_TEMPERATURE, s_temperature);
    persist_write_bool(PERSIST_HAS_TEMPERATURE, true);
  }
  prv_mark_dirty();
}

static void prv_request_weather(void) {
  DictionaryIterator *iter;
  if (app_message_outbox_begin(&iter) == APP_MSG_OK) {
    dict_write_uint8(iter, MESSAGE_KEY_REQUEST_WEATHER, 1);
    app_message_outbox_send();
  }
}

// --- Lifecycle ------------------------------------------------------------

static void prv_window_load(Window *window) {
  Layer *window_layer = window_get_root_layer(window);
  s_canvas = layer_create(layer_get_bounds(window_layer));
  layer_set_update_proc(s_canvas, prv_canvas_update);
  layer_add_child(window_layer, s_canvas);
}

static void prv_window_unload(Window *window) {
  layer_destroy(s_canvas);
  s_canvas = NULL;
}

static void prv_init(void) {
  s_font_time_30 = fonts_load_custom_font(resource_get_handle(RESOURCE_ID_FONT_TIME_30));
  s_font_time_36 = fonts_load_custom_font(resource_get_handle(RESOURCE_ID_FONT_TIME_36));
  s_font_time_44 = fonts_load_custom_font(resource_get_handle(RESOURCE_ID_FONT_TIME_44));
  s_font_time_52 = fonts_load_custom_font(resource_get_handle(RESOURCE_ID_FONT_TIME_52));
  prv_rand_state ^= (uint32_t)time(NULL);
  prv_reshuffle_all();
  prv_update_clock();

  if (persist_exists(PERSIST_LOCATION)) {
    persist_read_string(PERSIST_LOCATION, s_location, sizeof(s_location));
  }
  if (persist_read_bool(PERSIST_HAS_TEMPERATURE)) {
    s_temperature = persist_read_int(PERSIST_TEMPERATURE);
    s_has_temperature = true;
  }

  s_window = window_create();
  window_set_background_color(s_window, GColorBlack);
  window_set_window_handlers(s_window, (WindowHandlers) {
    .load = prv_window_load,
    .unload = prv_window_unload,
  });
  window_stack_push(s_window, true);

  tick_timer_service_subscribe(MINUTE_UNIT, prv_tick_handler);
  backlight_service_subscribe(prv_backlight_handler);
  accel_tap_service_subscribe(prv_tap_handler);
  battery_state_service_subscribe(prv_battery_handler);

  app_message_register_inbox_received(prv_inbox_received);
  app_message_open(256, 64);
  prv_request_weather();

  prv_start_animation();
}

static void prv_deinit(void) {
  fonts_unload_custom_font(s_font_time_30);
  fonts_unload_custom_font(s_font_time_36);
  fonts_unload_custom_font(s_font_time_44);
  fonts_unload_custom_font(s_font_time_52);
  if (s_anim_timer) {
    app_timer_cancel(s_anim_timer);
  }
  tick_timer_service_unsubscribe();
  backlight_service_unsubscribe();
  accel_tap_service_unsubscribe();
  battery_state_service_unsubscribe();
  window_destroy(s_window);
}

int main(void) {
  prv_init();
  app_event_loop();
  prv_deinit();
}
