#include "aprs_rx.h"

#include "audio_rx.h"
#include "radio.h"
#include "driver/st7565.h"
#include "driver/systick.h"
#include "misc.h"
#include "ui/graphics.h"
#include <stdio.h>
#include <string.h>

#define NSL 3u
#define FRAME_MAX 330u
#define FRAME_MIN 18u
#define FCS_GOOD 0xF0B8u
#define PLL_STEP 8192
#define PLL_CTR 36864
#define PLL_SHIFT 2
#define AGC_ATT 5
#define AGC_DEC 10
#define PK_MIN 16
#define DUP_MS 1000u
#define FRAME_COUNT 4u

static const int8_t s_cos1200[8] = {127, 90, 0, -90, -127, -90, 0, 90};
static const int8_t s_cos2200[48] = {
    127, 17, -123, -49, 110, 77, -90, -101, 64, 117, -33, -126,
    0,   126, 33,   -117, -63, 101,  90, -77, -110, 49, 123, -17,
    -127, -17, 123, 49, -110, -77, 90, 101, -64, -117, 33, 126,
    0, -126, -33, 117, 63, -101, -90, 77, 110, -49, -123, 17,
};

typedef struct {
  int32_t dc, x1, x2, y1, y2;
  int32_t im, qm, is, qs, pm, ps;
  uint32_t r, ks;
  int16_t ring[8][4];
} Demod;

typedef struct {
  int32_t dprev, phase;
  uint16_t n, crc;
  uint8_t wa, wb, last, sr, ones, byte, nb, in_frame;
  uint8_t buf[FRAME_MAX];
} Slicer;

typedef struct {
  uint16_t len;
  uint8_t data[FRAME_MAX];
} RxFrame;

static Demod s_demod;
static Slicer s_slicers[NSL];
static RxFrame s_frames[FRAME_COUNT];
static uint16_t s_last_frame[FRAME_MAX / 2u];
static uint16_t s_last_len;
static uint32_t s_last_ms, s_received;
static uint16_t s_samples[AUDIO_RX_OUTPUT_MAX];
static uint8_t s_vfo, s_saved_audio, s_frame_count, s_newest, s_selected_age;
static bool s_active, s_dirty;

static void reset_decoder(void) {
  memset(&s_demod, 0, sizeof(s_demod));
  s_demod.dc = 2048 << 4;
  s_demod.pm = 64;
  s_demod.ps = 64;

  memset(s_slicers, 0, sizeof(s_slicers));
  s_slicers[0].wa = 2;
  s_slicers[0].wb = 3;
  s_slicers[1].wa = 1;
  s_slicers[1].wb = 1;
  s_slicers[2].wa = 3;
  s_slicers[2].wb = 2;

  memset(s_frames, 0, sizeof(s_frames));
  memset(s_last_frame, 0, sizeof(s_last_frame));
  s_last_len = 0;
  s_last_ms = 0;
  s_received = 0;
  s_frame_count = 0;
  s_newest = FRAME_COUNT - 1u;
  s_selected_age = 0;
}

static bool is_ui_frame(const uint8_t *frame, uint16_t length) {
  uint16_t end = (uint16_t)(length - 2u);
  uint16_t address_end = 13u;
  while (!(frame[address_end] & 1u) && address_end + 7u < end)
    address_end += 7u;
  return (frame[address_end] & 1u) && address_end + 2u < end &&
         frame[address_end + 1u] == 0x03u &&
         frame[address_end + 2u] == 0xF0u;
}

static void accept_frame(const Slicer *slicer) {
  uint16_t length = slicer->n;
  uint32_t now = systick_ms();
  if (length == s_last_len && length >= FRAME_MIN &&
      now - s_last_ms < DUP_MS &&
      memcmp(s_last_frame, slicer->buf, length) == 0)
    return;

  s_newest = (uint8_t)((s_newest + 1u) % FRAME_COUNT);
  s_frames[s_newest].len = length;
  memcpy(s_frames[s_newest].data, slicer->buf, length);
  memcpy(s_last_frame, slicer->buf, length);
  s_last_len = length;
  s_last_ms = now;
  s_received++;
  if (s_frame_count < FRAME_COUNT)
    s_frame_count++;
  s_selected_age = 0;
  s_dirty = true;
}

static void hdlc_bit(Slicer *slicer, uint8_t bit) {
  slicer->sr = (uint8_t)((slicer->sr >> 1) | (bit << 7));
  if (slicer->sr == 0x7Eu) {
    if (slicer->in_frame && slicer->n >= FRAME_MIN &&
        slicer->crc == FCS_GOOD && is_ui_frame(slicer->buf, slicer->n))
      accept_frame(slicer);
    slicer->in_frame = 1;
    slicer->n = 0;
    slicer->crc = 0xFFFFu;
    slicer->ones = slicer->byte = slicer->nb = 0;
    return;
  }
  if (bit) {
    if (++slicer->ones > 6u) {
      slicer->ones = 7u;
      slicer->in_frame = 0;
      return;
    }
  } else {
    if (slicer->ones == 5u) {
      slicer->ones = 0;
      return;
    }
    slicer->ones = 0;
  }
  if (!slicer->in_frame)
    return;

  slicer->byte |= (uint8_t)(bit << slicer->nb);
  if (++slicer->nb == 8u) {
    if (slicer->n < FRAME_MAX) {
      uint16_t crc = slicer->crc ^ slicer->byte;
      for (uint8_t i = 0; i < 8u; i++)
        crc = (crc & 1u) ? (uint16_t)((crc >> 1) ^ 0x8408u)
                         : (uint16_t)(crc >> 1);
      slicer->crc = crc;
      slicer->buf[slicer->n++] = slicer->byte;
    } else {
      slicer->in_frame = 0;
    }
    slicer->byte = slicer->nb = 0;
  }
}

static int32_t magnitude(int32_t i, int32_t q) {
  if (i < 0)
    i = -i;
  if (q < 0)
    q = -q;
  if (i < q) {
    int32_t temp = i;
    i = q;
    q = temp;
  }
  return i + (q >> 2) + (q >> 3);
}

static int32_t tone(int32_t i, int32_t q, int32_t *peak) {
  int32_t mag = magnitude(i, q);
  int32_t p = *peak;
  p += mag > p ? (mag - p) >> AGC_ATT : -(p >> AGC_DEC);
  if (p < PK_MIN)
    p = PK_MIN;
  *peak = p;
  return mag;
}

static void front_end(int32_t adc, int32_t *mark, int32_t *space) {
  Demod *demod = &s_demod;
  demod->dc += ((adc << 4) - demod->dc) >> 6;
  int32_t x = adc - (demod->dc >> 4);
  int32_t y =
      (5356 * (x - demod->x2) + 10714 * demod->y1 - 5673 * demod->y2) >> 14;
  demod->x2 = demod->x1;
  demod->x1 = x;
  demod->y2 = demod->y1;
  demod->y1 = y;

  int16_t *old = demod->ring[demod->r];
  uint32_t k = demod->ks + 12u;
  if (k >= 48u)
    k -= 48u;
  int32_t product;
  product = (y * s_cos1200[demod->r]) >> 8;
  demod->im += product - old[0];
  old[0] = (int16_t)product;
  product = (y * s_cos1200[(demod->r + 6u) & 7u]) >> 8;
  demod->qm += product - old[1];
  old[1] = (int16_t)product;
  product = (y * s_cos2200[demod->ks]) >> 8;
  demod->is += product - old[2];
  old[2] = (int16_t)product;
  product = (y * s_cos2200[k]) >> 8;
  demod->qs += product - old[3];
  old[3] = (int16_t)product;
  demod->r = (demod->r + 1u) & 7u;
  if (++demod->ks >= 48u)
    demod->ks = 0;

  int32_t mm = tone(demod->im, demod->qm, &demod->pm);
  int32_t ms = tone(demod->is, demod->qs, &demod->ps);
  *mark = mm * demod->ps;
  *space = ms * demod->pm;
}

static void slice(Slicer *slicer, int32_t mark, int32_t space) {
  int32_t decision = mark * slicer->wa - space * slicer->wb;
  slicer->phase += PLL_STEP;
  if ((decision > 0) != (slicer->dprev > 0))
    slicer->phase += (PLL_CTR - slicer->phase) >> PLL_SHIFT;
  slicer->dprev = decision;
  if (slicer->phase >= 65536) {
    slicer->phase -= 65536;
    uint8_t level = decision > 0;
    hdlc_bit(slicer, level == slicer->last);
    slicer->last = level;
  }
}

static void process_sample(uint16_t sample) {
  int32_t mark, space;
  front_end(sample, &mark, &space);
  for (uint8_t k = 0; k < NSL; k++)
    slice(&s_slicers[k], mark, space);
}

bool APRS_RX_Start(void) {
  if (s_active)
    return true;
  s_vfo = gActiveVfo;
  s_saved_audio = gVfo[s_vfo].sql_open;
  RADIO_VfoSetAudio(s_vfo, true);
  if (!AUDIO_RX_Start(s_vfo)) {
    RADIO_VfoSetAudio(s_vfo, s_saved_audio != 0u);
    return false;
  }
  reset_decoder();
  s_dirty = true;
  s_active = true;
  return true;
}

void APRS_RX_Stop(void) {
  if (!s_active)
    return;
  AUDIO_RX_Stop();
  RADIO_VfoSetAudio(s_vfo, s_saved_audio != 0u);
  s_active = false;
}

void APRS_RX_Update(void) {
  if (!s_active)
    return;
  uint16_t count = AUDIO_RX_Read(s_samples, AUDIO_RX_OUTPUT_MAX);
  for (uint16_t i = 0; i < count; i++)
    process_sample(s_samples[i]);
}

void APRS_RX_HandleKey(KEY_Code_t key, KEY_State_t event) {
  if (!s_active || event != KEY_EVENT_PRESS)
    return;
  if (key == KEY_EXIT) {
    APRS_RX_Stop();
  } else if (key == KEY_LEFT && s_selected_age + 1u < s_frame_count) {
    s_selected_age++;
    s_dirty = true;
  } else if (key == KEY_RIGHT && s_selected_age) {
    s_selected_age--;
    s_dirty = true;
  }
}

static const RxFrame *selected_frame(void) {
  if (!s_frame_count)
    return NULL;
  uint8_t index =
      (uint8_t)((s_newest + FRAME_COUNT - s_selected_age) % FRAME_COUNT);
  return &s_frames[index];
}

static void decode_call(const uint8_t *address, char *out, uint8_t size) {
  uint8_t pos = 0;
  for (uint8_t i = 0; i < 6u && pos + 1u < size; i++) {
    char ch = (char)(address[i] >> 1);
    if (ch == ' ')
      break;
    out[pos++] = (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9')
                     ? ch
                     : '?';
  }
  uint8_t ssid = (uint8_t)((address[6] >> 1) & 0x0Fu);
  if (ssid && pos + 1u < size) {
    int n = snprintf(out + pos, size - pos, "-%u", ssid);
    if (n > 0)
      pos = (uint8_t)(pos + (uint8_t)n < size ? (uint8_t)n : size - pos - 1u);
  }
  out[pos] = '\0';
}

static uint16_t info_offset(const RxFrame *frame) {
  uint16_t end = (uint16_t)(frame->len - 2u);
  uint16_t address_end = 13u;
  while (!(frame->data[address_end] & 1u) && address_end + 7u < end)
    address_end += 7u;
  return address_end + 3u;
}

void APRS_RX_Render(void) {
  if (!s_active)
    return;
  UI_ClearScreen();
  PrintSmallEx(0, 6, POS_L, C_FILL, "APRS RX");
  PrintSmallEx(LCD_WIDTH - 1, 6, POS_R, C_FILL, "%lu frames",
               (unsigned long)s_received);

  const RxFrame *frame = selected_frame();
  if (!frame) {
    PrintSmallEx(0, 22, POS_L, C_FILL, "Waiting for Bell 202");
    PrintSmallEx(0, 32, POS_L, C_FILL, "AX.25 UI frames");
  } else {
    char destination[12], source[12], line[24];
    decode_call(frame->data, destination, sizeof(destination));
    decode_call(frame->data + 7u, source, sizeof(source));
    PrintSmallEx(0, 16, POS_L, C_FILL, "%s>%s", source, destination);
    uint16_t start = info_offset(frame);
    uint16_t end = (uint16_t)(frame->len - 2u);
    for (uint8_t row = 0; row < 4u; row++) {
      uint16_t y = (uint16_t)(25u + row * 9u);
      uint8_t n = 0;
      while (start < end && n < sizeof(line) - 1u) {
        uint8_t ch = frame->data[start++];
        line[n++] = ch >= 0x20u && ch <= 0x7Eu ? (char)ch : '.';
      }
      line[n] = '\0';
      PrintSmallEx(0, (uint8_t)y, POS_L, C_FILL, "%s", line);
      if (start >= end)
        break;
    }
  }
  PrintSmallEx(0, 62, POS_L, C_FILL, "LEFT=OLDER RIGHT=NEWER");
  ST7565_Blit();
}

bool APRS_RX_Active(void) { return s_active; }

bool APRS_RX_TakeDirty(void) {
  bool dirty = s_dirty;
  s_dirty = false;
  return dirty;
}
