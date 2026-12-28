#include "settings.h"

#include "../driver/bk4819.h"
#include "../driver/st7565.h"
#include "../external/printf/printf.h"
#include "../helper/menu.h"
#include "analyser.h"
#include "aprs_rx.h"
#include "sstv_rx.h"
#include "backlight.h"
#include "fc.h"
#include "hfscan.h"
#include "misc.h"
#include "panorama.h"
#include "radio.h"
#include "scan.h"
#include "save.h"
#include "torch.h"
#include "loot.h"
#include "vfomenu.h"

/* Настройки, которые имеет смысл менять на приёмнике TK11. Всё остальное
 * из k1-fw (TX, батарея, EQ) здесь неприменимо. */
typedef enum {
  ST_CONTRAST,
  ST_BL_MAX,
  ST_BL_MIN,
  ST_BL_TIME,
  ST_BL_SQL,
  ST_RSSI,
  ST_BAT_TEXT,
  ST_INVERT,
  ST_MENU_STYLE,
  ST_MULTIWATCH,
  ST_TORCH,
  ST_SCAN_DWELL,
  ST_SCAN_CONFIRM,
  ST_SCAN_MARGIN,
  ST_SCAN_NOISE,
  ST_SCAN_GLITCH,
  ST_SCAN_NEED,
  FEATURE_ANALYSER,
  FEATURE_HFSCAN,
  FEATURE_SCAN,
  FEATURE_PANORAMA,
  FEATURE_FC,
  FEATURE_LOOT,
  FEATURE_SSTV_RX,
  FEATURE_APRS_RX,
} SettingId;

static uint8_t s_contrast = 10; /* ST7565_Init ставит 10 */
static bool s_battery_text = true;
static bool s_display_inverted;
static bool s_active;
static uint8_t s_unavailable_feature = 0xFFu;

uint32_t SETTINGS_GetFilterBound(void) { return VHF_UHF_BOUND2; }

static uint32_t step_val(uint32_t v, uint32_t min, uint32_t max, uint32_t step,
                         bool up) {
  if (up)
    return (v + step > max) ? min : v + step;
  return (v < min + step) ? max : v - step;
}

static uint32_t setting_get(uint8_t s) {
  switch (s) {
  case ST_CONTRAST:
    return s_contrast;
  case ST_BL_MAX:
    return BL_GetMax();
  case ST_BL_MIN:
    return BL_GetMin();
  case ST_BL_TIME:
    return BL_GetTime();
  case ST_BL_SQL:
    return BL_GetSqlMode();
  case ST_RSSI:
    return RADIO_RssiUpdatesEnabled();
  case ST_BAT_TEXT:
    return s_battery_text;
  case ST_INVERT:
    return s_display_inverted;
  case ST_MENU_STYLE:
    return MENU_CarouselEnabled();
  case ST_MULTIWATCH:
    return RADIO_MultiwatchOn();
  case ST_TORCH:
    return TORCH_IsOn();
  case ST_SCAN_DWELL:
    return SCAN_Dwell();
  case ST_SCAN_CONFIRM:
    return SCAN_Confirm();
  case ST_SCAN_MARGIN:
    return SCAN_Margin();
  case ST_SCAN_NOISE:
    return SCAN_NoiseMargin();
  case ST_SCAN_GLITCH:
    return SCAN_GlitchMax();
  case ST_SCAN_NEED:
    return SCAN_ConfirmNeed();
  default:
    return 0;
  }
}

static void setting_set(uint8_t s, uint32_t v) {
  switch (s) {
  case ST_CONTRAST:
    if (v > 40u)
      v = 40u;
    s_contrast = (uint8_t)v;
    ST7565_SetContrast(s_contrast);
    break;
  case ST_BL_MAX:
    BL_SetMax((uint8_t)v);
    break;
  case ST_BL_MIN:
    BL_SetMin((uint8_t)v);
    break;
  case ST_BL_TIME:
    BL_SetTime((uint8_t)v);
    break;
  case ST_BL_SQL:
    BL_SetSqlMode((uint8_t)v);
    break;
  case ST_RSSI:
    RADIO_SetRssiUpdates(v != 0);
    break;
  case ST_BAT_TEXT:
    s_battery_text = v != 0;
    break;
  case ST_INVERT:
    s_display_inverted = v != 0;
    ST7565_SetInvert(s_display_inverted);
    break;
  case ST_MENU_STYLE:
    MENU_SetCarouselEnabled(v != 0);
    break;
  case ST_MULTIWATCH:
    RADIO_SetMultiwatch(v != 0);
    break;
  case ST_TORCH:
    TORCH_Set(v != 0);
    break;
  case ST_SCAN_DWELL:
    SCAN_SetDwell(v);
    break;
  case ST_SCAN_CONFIRM:
    SCAN_SetConfirm(v);
    break;
  case ST_SCAN_MARGIN:
    SCAN_SetMargin((uint16_t)v);
    break;
  case ST_SCAN_NOISE:
    SCAN_SetNoiseMargin((uint8_t)v);
    break;
  case ST_SCAN_GLITCH:
    SCAN_SetGlitchMax((uint8_t)v);
    break;
  case ST_SCAN_NEED:
    SCAN_SetConfirmNeed((uint8_t)v);
    break;
  default:
    break;
  }
  /* Фонарь — не настройка: при включении он должен быть погашен. */
  if (s != ST_TORCH)
    SAVE_MarkDirty();
}

static void setting_step(uint8_t s, bool up) {
  uint32_t v = setting_get(s);

  switch (s) {
  case ST_RSSI:
  case ST_BAT_TEXT:
  case ST_INVERT:
  case ST_MENU_STYLE:
  case ST_MULTIWATCH:
  case ST_TORCH:
    v = !v;
    break;
  case ST_BL_MAX:
  case ST_BL_MIN:
    v = step_val(v, 0, BL_MAX_LEVEL, 1, up);
    break;
  case ST_BL_TIME:
    v = step_val(v, 0, 6, 1, up);
    break;
  case ST_BL_SQL:
    v = step_val(v, 0, 2, 1, up);
    break;
  case ST_CONTRAST:
    v = step_val(v, 0, 40, 1, up);
    break;
  case ST_SCAN_DWELL:
    v = step_val(v, 50, 5000, 50, up);
    break;
  case ST_SCAN_CONFIRM:
    v = step_val(v, 10, 2000, 10, up);
    break;
  case ST_SCAN_MARGIN:
    v = step_val(v, 0, 128, 1, up);
    break;
  case ST_SCAN_NOISE:
    v = step_val(v, 0, 64, 1, up);
    break;
  case ST_SCAN_GLITCH:
    v = step_val(v, 0, 128, 1, up);
    break;
  case ST_SCAN_NEED:
    v = step_val(v, 1, 10, 1, up);
    break;
  default:
    break;
  }

  setting_set(s, v);
}

static void get_val(const MenuItem *item, char *buf, uint8_t buf_size) {
  const uint8_t s = item->setting;
  const uint32_t v = setting_get(s);

  switch (s) {
  case ST_RSSI:
  case ST_BAT_TEXT:
  case ST_INVERT:
  case ST_MULTIWATCH:
  case ST_TORCH:
    snprintf(buf, buf_size, "%s", v ? "On" : "Off");
    break;
  case ST_MENU_STYLE:
    snprintf(buf, buf_size, "%s", v ? "CECHWN" : "List");
    break;
  case ST_BL_MAX:
  case ST_BL_MIN:
    snprintf(buf, buf_size, "%u%%", (unsigned)(v * 100u / BL_MAX_LEVEL));
    break;
  case ST_BL_TIME:
    snprintf(buf, buf_size, "%s", BL_TimeName((uint8_t)v));
    break;
  case ST_BL_SQL:
    snprintf(buf, buf_size, "%s", BL_SqlModeName((uint8_t)v));
    break;
  case ST_SCAN_DWELL:
    snprintf(buf, buf_size, "%uus", v);
    break;
  case ST_SCAN_CONFIRM:
    snprintf(buf, buf_size, "%ums", v);
    break;
  case ST_SCAN_MARGIN:
    snprintf(buf, buf_size, "R%u", v);
    break;
  case ST_SCAN_NOISE:
    snprintf(buf, buf_size, "N%u", v);
    break;
  case ST_SCAN_GLITCH:
    snprintf(buf, buf_size, "G%u", v);
    break;
  case ST_SCAN_NEED:
    snprintf(buf, buf_size, "x%u", v);
    break;
  default:
    snprintf(buf, buf_size, "%u", v);
    break;
  }
}

static void change_val(const MenuItem *item, bool up) {
  setting_step(item->setting, up);
}

static void get_feature_status(const MenuItem *item, char *buf,
                               uint8_t buf_size) {
  snprintf(buf, buf_size, "%s",
           s_unavailable_feature == item->setting ? "Unavailable" : "Open");
}

static bool launch_feature(const MenuItem *item, KEY_Code_t key,
                           KEY_State_t state) {
  if (key != KEY_MENU || state != KEY_EVENT_RELEASE)
    return false;

  bool started = false;
  switch (item->setting) {
  case FEATURE_ANALYSER:
    started = ANALYSER_Start();
    break;
  case FEATURE_HFSCAN:
    started = HFSCAN_Start();
    break;
  case FEATURE_SCAN:
    started = SCAN_Start();
    break;
  case FEATURE_PANORAMA:
    started = PANORAMA_Start();
    break;
  case FEATURE_FC:
    started = FC_Start();
    break;
  case FEATURE_LOOT:
    LOOT_Open();
    started = true;
    break;
  case FEATURE_SSTV_RX:
    started = SSTV_RX_Start();
    break;
  case FEATURE_APRS_RX:
    started = APRS_RX_Start();
    break;
  default:
    return false;
  }

  if (started) {
    s_unavailable_feature = 0xFFu;
    SETTINGS_Close();
  } else {
    s_unavailable_feature = item->setting;
  }
  return true;
}

/* --- Меню ---------------------------------------------------------------- */

/* Главное меню: крупный шрифт, без рамки. */
#define MAIN_MENU_LAYOUT                                                       \
  .x = 0, .y = MENU_Y, .width = LCD_WIDTH,                                    \
  .height = LCD_HEIGHT - MENU_Y, .itemHeight = MENU_ITEM_H,                   \
  .border = false, .inset = false, .title_in_box = false

static const MenuItem blItems[] = {
    {.name = "BL max",
     .setting = ST_BL_MAX,
     .get_value_text = get_val,
     .change_value = change_val},
    {.name = "BL min",
     .setting = ST_BL_MIN,
     .get_value_text = get_val,
     .change_value = change_val},
    {.name = "BL time",
     .setting = ST_BL_TIME,
     .get_value_text = get_val,
     .change_value = change_val},
    {.name = "BL SQL mode",
     .setting = ST_BL_SQL,
     .get_value_text = get_val,
     .change_value = change_val},
};

static Menu blMenu = {
    .title = "Backlight",
    .items = blItems,
    .num_items = ARRAY_SIZE(blItems),
    MAIN_MENU_LAYOUT,
};

static const MenuItem displayItems[] = {
    {.name = "Contrast",
     .setting = ST_CONTRAST,
     .get_value_text = get_val,
     .change_value = change_val},
    {.name = "Backlight", .submenu = &blMenu},
    {.name = "RSSI poll",
     .setting = ST_RSSI,
     .get_value_text = get_val,
     .change_value = change_val},
    {.name = "Battery %",
     .setting = ST_BAT_TEXT,
     .get_value_text = get_val,
     .change_value = change_val},
    {.name = "Invert",
     .setting = ST_INVERT,
     .get_value_text = get_val,
     .change_value = change_val},
    {.name = "Menu style",
     .setting = ST_MENU_STYLE,
     .get_value_text = get_val,
     .change_value = change_val},
};

static Menu displayMenu = {
    .title = "Display",
    .items = displayItems,
    .num_items = ARRAY_SIZE(displayItems),
    MAIN_MENU_LAYOUT,
};

static const MenuItem scanItems[] = {
    {.name = "Dwell",
     .setting = ST_SCAN_DWELL,
     .get_value_text = get_val,
     .change_value = change_val},
    {.name = "Confirm",
     .setting = ST_SCAN_CONFIRM,
     .get_value_text = get_val,
     .change_value = change_val},
    {.name = "RSSI marg",
     .setting = ST_SCAN_MARGIN,
     .get_value_text = get_val,
     .change_value = change_val},
    {.name = "Noise max",
     .setting = ST_SCAN_NOISE,
     .get_value_text = get_val,
     .change_value = change_val},
    {.name = "Glitch max",
     .setting = ST_SCAN_GLITCH,
     .get_value_text = get_val,
     .change_value = change_val},
    {.name = "Confirm win",
     .setting = ST_SCAN_NEED,
     .get_value_text = get_val,
     .change_value = change_val},
};

static Menu scanMenu = {
    .title = "Scan",
    .items = scanItems,
    .num_items = ARRAY_SIZE(scanItems),
    MAIN_MENU_LAYOUT,
};

static const MenuItem radioItems[] = {
    {.name = "Multiwatch",
     .setting = ST_MULTIWATCH,
     .get_value_text = get_val,
     .change_value = change_val},
};

static Menu radioMenu = {
    .title = "Radio",
    .items = radioItems,
    .num_items = ARRAY_SIZE(radioItems),
    MAIN_MENU_LAYOUT,
};

static const MenuItem featureItems[] = {
    {.name = "Spectrum",
     .setting = FEATURE_ANALYSER,
     .get_value_text = get_feature_status,
     .action = launch_feature},
    {.name = "HF scan",
     .setting = FEATURE_HFSCAN,
     .get_value_text = get_feature_status,
     .action = launch_feature},
    {.name = "Band scan",
     .setting = FEATURE_SCAN,
     .get_value_text = get_feature_status,
     .action = launch_feature},
    {.name = "Panorama",
     .setting = FEATURE_PANORAMA,
     .get_value_text = get_feature_status,
     .action = launch_feature},
    {.name = "Freq counter",
     .setting = FEATURE_FC,
     .get_value_text = get_feature_status,
     .action = launch_feature},
    {.name = "Finds",
     .setting = FEATURE_LOOT,
     .get_value_text = get_feature_status,
     .action = launch_feature},
    {.name = "SSTV RX",
     .setting = FEATURE_SSTV_RX,
     .get_value_text = get_feature_status,
     .action = launch_feature},
    {.name = "APRS RX",
     .setting = FEATURE_APRS_RX,
     .get_value_text = get_feature_status,
     .action = launch_feature},
};

static Menu featureMenu = {
    .title = "App menu",
    .items = featureItems,
    .num_items = ARRAY_SIZE(featureItems),
    MAIN_MENU_LAYOUT,
};

static const MenuItem rootItems[] = {
    {.name = "Display", .submenu = &displayMenu},
    {.name = "Scan", .submenu = &scanMenu},
    {.name = "Radio", .submenu = &radioMenu},
    {.name = "VFO", .submenu = &gVfoMenu},
    {.name = "CECHWN tools", .submenu = &featureMenu},
    {.name = "Torch",
     .setting = ST_TORCH,
     .get_value_text = get_val,
     .change_value = change_val},
};

static Menu settingsRoot = {
    .title = "Settings",
    .items = rootItems,
    .num_items = ARRAY_SIZE(rootItems),
    MAIN_MENU_LAYOUT,
};

uint8_t SETTINGS_Contrast(void) { return s_contrast; }
bool SETTINGS_BatteryTextEnabled(void) { return s_battery_text; }
bool SETTINGS_DisplayInverted(void) { return s_display_inverted; }

void SETTINGS_Init(void) {
  SaveData d;
  s_contrast = 10;
  s_battery_text = true;
  s_display_inverted = false;
  MENU_SetCarouselEnabled(true);
  ST7565_SetContrast(s_contrast);
  ST7565_SetInvert(false);

  if (!SAVE_Load(&d))
    return;

  if (d.active_vfo & SAVE_UI_SETTINGS_VALID) {
    s_battery_text = d.battery_text != 0;
    s_display_inverted = d.display_inverse != 0;
    MENU_SetCarouselEnabled(d.menu_carousel != 0);
    ST7565_SetInvert(s_display_inverted);
  }

  if (d.contrast <= 40u)
    s_contrast = d.contrast;
  ST7565_SetContrast(s_contrast);
  BL_SetMax(d.bl_max);
  BL_SetMin(d.bl_min);
  BL_SetTime(d.bl_time);
  BL_SetSqlMode(d.bl_sql);
  RADIO_SetRssiUpdates(d.rssi_updates != 0);
  RADIO_SetMultiwatch(d.multiwatch != 0);
  SCAN_SetDwell(d.scan_dwell);
  SCAN_SetConfirm(d.scan_confirm);
  SCAN_SetMargin(d.scan_margin);
  SCAN_SetNoiseMargin(d.scan_noise);
  SCAN_SetGlitchMax(d.scan_glitch);
  SCAN_SetConfirmNeed(d.scan_need);
  RADIO_Restore(&d.vfo[0], &d.vfo[1], d.active_vfo & 1u);
  SAVE_Cancel();
}

void SETTINGS_Open(void) {
  s_active = true;
  MENU_Init(&settingsRoot);
}

void SETTINGS_OpenAppMenu(void) {
  s_active = true;
  MENU_Init(&featureMenu);
}

void SETTINGS_Close(void) {
  if (!s_active)
    return;
  s_active = false;
  MENU_Deinit();
}

bool SETTINGS_Active(void) { return s_active; }

void SETTINGS_HandleKey(KEY_Code_t key, KEY_State_t event) {
  if (!s_active)
    return;

  MENU_HandleInput(key, event);

  if (!MENU_IsActive())
    s_active = false;
}

void SETTINGS_Render(void) {
  if (!s_active)
    return;
  MENU_Render();
}
