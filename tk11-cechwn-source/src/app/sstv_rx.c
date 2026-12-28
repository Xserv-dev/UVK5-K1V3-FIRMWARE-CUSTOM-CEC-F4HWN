#include "sstv_rx.h"

#include "audio_rx.h"
#include "radio.h"
#include "driver/st7565.h"
#include "driver/systick.h"
#include "misc.h"
#include "ui/graphics.h"
#include <string.h>

#define BP_B0 21424
#define BP_A1 (-10714)
#define BP_A2 5673
#define LEAD_MIN 384
#define VIS_RUN 192
#define VIS_BIT 288
#define SYNC_WIN 96
#define MISS_MAX 20u
#define RELOCK 3u

typedef struct {
  const char *name;
  uint8_t vis, row_a, row_b, nscan, sync_min, weight[3];
  uint16_t periods;
  int32_t per0, step_num, first, offset[3];
} SstvMode;

static const SstvMode s_modes[] = {
    {"Robot 36", 136, 4, 15, 1, 35, {4, 0, 0}, 240, 23040, 228787200,
     2966, {22, 0, 0}},
    {"Robot 72", 12, 4, 15, 1, 35, {4, 0, 0}, 240, 46080, 291778560,
     2966, {22, 0, 0}},
    {"Martin M1", 172, 1, 4, 3, 19, {2, 1, 1}, 256, 68574, 409181058,
     2927, {-1, 1410, 2821}},
    {"Martin M2", 40, 1, 4, 3, 19, {2, 1, 1}, 256, 34836, 415767660,
     2927, {-1, 707, 1415}},
    {"Scottie S1", 60, 1, 4, 3, 35, {1, 2, 1}, 256, 65775, 415763775,
     5736, {8, 1349, 2691}},
    {"Scottie S2", 184, 1, 4, 3, 35, {1, 2, 1}, 256, 42653, 423203066,
     4772, {8, 867, 1727}},
    {"Scottie DX", 204, 1, 4, 3, 35, {1, 2, 1}, 256, 161326, 407832128,
     9717, {8, 3340, 6672}},
};

enum { H_HUNT, H_VIS, H_LINE };

static uint8_t s_image[1024];
static uint16_t s_acc[128], s_line[128], s_samples[AUDIO_RX_OUTPUT_MAX];
static const SstvMode *s_mode;
static uint8_t s_state, s_status, s_mode_index, s_vfo;
static uint8_t s_bit, s_code, s_votes, s_row, s_row_acc, s_row_count;
static uint8_t s_pixel, s_scan, s_found, s_prev_found, s_miss;
static uint8_t s_dirty, s_view_image, s_saved_audio;
static uint16_t s_line_index;
static int32_t s_x1, s_x2, s_y1, s_y2, s_p, s_q, s_sp, s_sq;
static int32_t s_n, s_lead, s_lead_at, s_sync_run;
static int32_t s_t0, s_cycle, s_prediction, s_step, s_period, s_scan_start;
static bool s_active;

static void hunt(void) {
  s_state = H_HUNT;
  s_lead = 0;
  s_sync_run = 0;
}

static void scan_start(void) {
  int32_t offset = s_mode->offset[s_scan];
  s_scan_start =
      s_cycle + offset + offset * (s_period - s_mode->per0) / s_mode->per0;
  s_pixel = 0;
  s_sp = 0;
  s_sq = 0;
}

static void restart_line(void) {
  s_step = s_mode->step_num / s_period;
  s_scan = 0;
  memset(s_line, 0, sizeof(s_line));
  scan_start();
}

static void start_image(void) {
  s_line_index = 0;
  s_row = s_row_acc = s_row_count = 0;
  memset(s_acc, 0, sizeof(s_acc));
  memset(s_image, 0, sizeof(s_image));
  s_period = s_mode->per0;
  s_miss = RELOCK;
  s_cycle = s_prediction = s_t0 + s_mode->first;
  s_found = s_prev_found = 0;
  s_state = H_LINE;
  s_status = 1;
  s_view_image = 1;
  s_dirty = 1;
  restart_line();
}

static uint8_t luminance(int32_t sp, int32_t sq) {
  if (sq <= 0)
    return 0;
  while (sq >= (1 << 22)) {
    sp >>= 1;
    sq >>= 1;
  }
  int32_t value = 285 - sp * 256 / sq;
  return (uint8_t)(value < 0 ? 0 : value > 255 ? 255 : value);
}

static void put_row(void) {
  const uint8_t threshold = 128;
  uint8_t *page = s_image + (s_row >> 3) * LCD_WIDTH;
  const uint8_t mask = (uint8_t)(1u << (s_row & 7u));
  const uint16_t divisor = (uint16_t)s_row_count * 4u;
  for (uint16_t x = 0; x < LCD_WIDTH; x++) {
    if (s_acc[x] < (uint16_t)threshold * divisor)
      page[x] |= mask;
    else
      page[x] &= (uint8_t)~mask;
    s_acc[x] = 0;
  }
  s_dirty = 1;
}

static void end_line(void) {
  if (!s_found && ++s_miss > MISS_MAX) {
    s_status = 2;
    s_dirty = 1;
    hunt();
    return;
  }

  for (uint16_t x = 0; x < LCD_WIDTH; x++)
    s_acc[x] += s_line[x];
  s_row_count++;
  s_row_acc += s_mode->row_a;
  if (s_row_acc >= s_mode->row_b) {
    s_row_acc -= s_mode->row_b;
    put_row();
    s_row_count = 0;
    s_row++;
  }
  if (++s_line_index >= s_mode->periods) {
    s_status = 3;
    s_dirty = 1;
    hunt();
    return;
  }
  s_cycle = s_prediction = s_cycle + (s_period >> 4);
  s_prev_found = s_found;
  s_found = 0;
  restart_line();
}

static void process_sample(int32_t adc) {
  int32_t x = adc - 2048;
  int32_t y =
      (BP_B0 * (x - s_x2) - BP_A1 * s_y1 - BP_A2 * s_y2) >> 14;
  int32_t y1 = s_y1;
  int32_t p = y1 * (y + s_y2);
  int32_t q = y1 * y1;
  s_x2 = s_x1;
  s_x1 = x;
  s_y2 = y1;
  s_y1 = y;
  int32_t P = s_p += (p - s_p) >> 3;
  int32_t Q = s_q += (q - s_q) >> 3;
  bool sync = 4 * P > 5 * Q;
  int32_t n = s_n;

  if (s_state == H_HUNT) {
    if (2 * P > Q && 4 * P < 3 * Q) {
      if (++s_lead >= LEAD_MIN)
        s_lead_at = n;
    } else {
      s_lead = 0;
    }
    if (!sync)
      s_sync_run = 0;
    else if (++s_sync_run == VIS_RUN && n - VIS_RUN - s_lead_at < 48) {
      s_t0 = n - (VIS_RUN - 1);
      s_bit = s_code = s_votes = 0;
      s_state = H_VIS;
    }
  } else if (s_state == H_VIS) {
    int32_t k = n - s_t0 - VIS_BIT * (s_bit + 1);
    if (k >= 48 && k < 240 && 32 * P > 45 * Q)
      s_votes++;
    if (k == 240) {
      if (s_votes > 96u)
        s_code |= (uint8_t)(1u << s_bit);
      s_votes = 0;
      if (++s_bit == 8u) {
        hunt();
        for (uint8_t i = 0; i < ARRAY_SIZE(s_modes); i++) {
          if (s_modes[i].vis == s_code) {
            s_mode_index = i;
            s_mode = &s_modes[i];
            start_image();
            break;
          }
        }
      }
    }
  } else {
    if (sync) {
      s_sync_run++;
    } else if (s_sync_run) {
      int32_t sync_length = s_sync_run;
      s_sync_run = 0;
      if (sync_length < s_mode->sync_min)
        goto scan;
      int32_t e = n - (s_cycle + (s_period >> 4));
      if (e >= -SYNC_WIN && e <= SYNC_WIN) {
        end_line();
        if (s_state != H_LINE)
          return;
      }
      int32_t error = n - s_prediction;
      if (!s_found) {
        bool in_window = error >= -SYNC_WIN && error <= SYNC_WIN;
        if (in_window) {
          if (s_prev_found) {
            int32_t period = s_period + error * 2;
            int32_t limit = s_mode->per0 >> 4;
            if (period > s_mode->per0 + limit)
              period = s_mode->per0 + limit;
            if (period < s_mode->per0 - limit)
              period = s_mode->per0 - limit;
            s_period = period;
          }
          s_found = 1;
          s_miss = 0;
        }
        if (in_window || s_miss >= RELOCK) {
          s_cycle = n;
          restart_line();
          return;
        }
      }
    }
  scan:
    {
      int32_t delta = n - s_scan_start;
      if (delta >= 0) {
        unsigned pixel = (unsigned)((delta * s_step) >> 16);
        if (pixel != s_pixel) {
          s_line[s_pixel] +=
              (uint16_t)(s_mode->weight[s_scan] * luminance(s_sp, s_sq));
          s_sp = s_sq = 0;
          s_pixel = (uint8_t)pixel;
          if (pixel >= LCD_WIDTH) {
            if (++s_scan >= s_mode->nscan)
              end_line();
            else
              scan_start();
            return;
          }
        }
        s_sp += p;
        s_sq += q;
      }
    }
  }
}

bool SSTV_RX_Start(void) {
  if (s_active)
    return true;
  s_vfo = gActiveVfo;
  s_saved_audio = gVfo[s_vfo].sql_open;
  RADIO_VfoSetAudio(s_vfo, true);
  if (!AUDIO_RX_Start(s_vfo)) {
    RADIO_VfoSetAudio(s_vfo, s_saved_audio != 0u);
    return false;
  }
  memset(s_image, 0, sizeof(s_image));
  memset(s_acc, 0, sizeof(s_acc));
  memset(s_line, 0, sizeof(s_line));
  s_mode = NULL;
  s_mode_index = 0xFFu;
  s_status = 0;
  s_view_image = 0;
  s_n = 0;
  s_lead_at = -(1 << 20);
  s_x1 = s_x2 = s_y1 = s_y2 = s_p = s_q = 0;
  s_sp = s_sq = 0;
  s_dirty = 1;
  hunt();
  s_active = true;
  return true;
}

void SSTV_RX_Stop(void) {
  if (!s_active)
    return;
  AUDIO_RX_Stop();
  RADIO_VfoSetAudio(s_vfo, s_saved_audio != 0u);
  s_active = false;
}

void SSTV_RX_Update(void) {
  if (!s_active)
    return;
  uint16_t count = AUDIO_RX_Read(s_samples, AUDIO_RX_OUTPUT_MAX);
  for (uint16_t i = 0; i < count; i++) {
    s_n++;
    process_sample(s_samples[i]);
  }
}

void SSTV_RX_HandleKey(KEY_Code_t key, KEY_State_t event) {
  if (!s_active || event != KEY_EVENT_PRESS)
    return;
  if (key == KEY_EXIT) {
    SSTV_RX_Stop();
  } else if (key == KEY_MENU && s_mode) {
    s_view_image = !s_view_image;
    s_dirty = 1;
  }
}

static void render_image(void) {
  for (uint8_t page = 0; page < FRAME_LINES; page++) {
    memcpy(gFrameBuffer[page], s_image + (uint16_t)page * LCD_WIDTH,
           LCD_WIDTH);
    gLineChanged[page] = 1;
  }
  ST7565_ForceFullRedraw();
  ST7565_Blit();
}

void SSTV_RX_Render(void) {
  if (!s_active)
    return;
  if (s_view_image) {
    render_image();
    return;
  }

  UI_ClearScreen();
  PrintSmallEx(0, 6, POS_L, C_FILL, "SSTV RX");
  PrintSmallEx(LCD_WIDTH - 1, 6, POS_R, C_FILL,
               "%s", s_status == 1 ? "RX" :
                     s_status == 2 ? "LOST" :
                     s_status == 3 ? "DONE" : "WAIT");
  if (s_mode) {
    PrintSmallEx(0, 18, POS_L, C_FILL, "%s", s_modes[s_mode_index].name);
    PrintSmallEx(LCD_WIDTH - 1, 18, POS_R, C_FILL, "%u/%u",
                 (unsigned)s_line_index, (unsigned)s_mode->periods);
  } else {
    PrintSmallEx(0, 18, POS_L, C_FILL, "Scottie/Martin/Robot");
  }
  FSmall(0, 30, POS_L, gVfo[s_vfo].f10);
  PrintSmallEx(0, 52, POS_L, C_FILL, "VIS auto-detect  FM");
  PrintSmallEx(0, 62, POS_L, C_FILL, "MENU=IMAGE EXIT=BACK");
  ST7565_Blit();
}

bool SSTV_RX_Active(void) { return s_active; }

bool SSTV_RX_TakeDirty(void) {
  bool dirty = s_dirty != 0;
  s_dirty = 0;
  return dirty;
}
