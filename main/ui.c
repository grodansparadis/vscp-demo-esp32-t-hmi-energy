/*
  ui.c - Screens of the energy display (LVGL)

  Splash        VSCP logo
  Main screen   Tabs: Total | Power | Current | Voltage | All | Info
                Power, Current and Voltage show L1-L3 as gauges or a graph,
                as on https://demo.vscp.org/power.html
  Detail        One reading as a gauge, the last 10 minutes or hour (from
                memory), or the last 24 hours or 7 days (from the SD card)
  Calibration   Three point touch calibration
  Wi-Fi setup   Choose a network and enter the password

  The values are read from the store (energy.c) by an LVGL timer, so no
  other task touches LVGL.

  This file is part of the VSCP (https://www.vscp.org)

  The MIT License (MIT)
  Copyright (C) 2026 Ake Hedman, the VSCP project <info@vscp.org>
*/

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <cJSON.h>
#include <driver/gpio.h>
#include <esp_app_desc.h>
#include <esp_log.h>
#include <esp_system.h>
#include <nvs.h>

#include "board.h"
#include "config.h"
#include "datalog.h"
#include "display.h"
#include "energy.h"
#include "net.h"
#include "touch.h"
#include "ui.h"

extern const lv_image_dsc_t vscp_logo;
extern const uint32_t vscp_logo_background;

#define COLOR_BG     0x101418
#define COLOR_PANEL  0x1C232B
#define COLOR_TEXT   0xE8E8E8
#define COLOR_DIM    0x8A949E
#define COLOR_ARC    0x3A444F
#define COLOR_SERIES 0x6FADCF
#define COLOR_ALARM  0xE53935

static const char *TAG = "ui";

static const uint32_t phase_colors[3] = { 0xFF9F40, 0x4BC0C0, 0xC86DD7 };

#define TAB_BAR_H     30
#define CHART_POINTS  240
#define UPDATE_MS     500
#define VALUE_SCALE   100.0f // Gauge and chart values are in 1/100 of the shown unit

enum { TAB_TOTAL = 0, TAB_POWER, TAB_CURRENT, TAB_VOLTAGE, TAB_ALL, TAB_INFO, TAB_COUNT };

static lv_obj_t *s_main;
static lv_obj_t *s_tabview;

///////////////////////////////////////////////////////////////////////////////
// Helpers

static lv_obj_t *
label(lv_obj_t *parent, const lv_font_t *font, uint32_t color, const char *text)
{
  lv_obj_t *l = lv_label_create(parent);
  lv_obj_set_style_text_font(l, font, 0);
  lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
  lv_label_set_text(l, text);
  return l;
}

// A value over its alarm level: white on red (LV_STATE_USER_1)
static void
alarm_prepare(lv_obj_t *lbl)
{
  lv_obj_set_style_bg_color(lbl, lv_color_hex(COLOR_ALARM), LV_STATE_USER_1);
  lv_obj_set_style_bg_opa(lbl, LV_OPA_COVER, LV_STATE_USER_1);
  lv_obj_set_style_text_color(lbl, lv_color_hex(0xFFFFFF), LV_STATE_USER_1);
  lv_obj_set_style_radius(lbl, 3, 0);
  lv_obj_set_style_pad_hor(lbl, 3, 0);
}

static void
alarm_mark(lv_obj_t *lbl, int ch)
{
  lv_obj_set_state(lbl, LV_STATE_USER_1, energy_alarm(ch));
}

static lv_obj_t *
box(lv_obj_t *parent)
{
  lv_obj_t *o = lv_obj_create(parent);
  lv_obj_remove_style_all(o);
  lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
  return o;
}

static int32_t
to_int(float v)
{
  return (int32_t) lroundf(v * VALUE_SCALE);
}

static lv_style_t *
zone_style(uint32_t color, int32_t width)
{
  // One style per colour and width. Few combinations are used.
  static struct {
    uint32_t color;
    int32_t width;
    lv_style_t style;
  } styles[12];
  static int count;
  for (int i = 0; i < count; i++) {
    if (styles[i].color == color && styles[i].width == width) {
      return &styles[i].style;
    }
  }
  if (count == sizeof(styles) / sizeof(styles[0])) {
    return &styles[0].style;
  }
  lv_style_init(&styles[count].style);
  lv_style_set_arc_color(&styles[count].style, lv_color_hex(color));
  lv_style_set_arc_width(&styles[count].style, width);
  lv_style_set_line_color(&styles[count].style, lv_color_hex(color));
  styles[count].color = color;
  styles[count].width = width;
  return &styles[count++].style;
}

///////////////////////////////////////////////////////////////////////////////
// Gauge: a round scale with the zones of the reading, a needle and the value

typedef struct {
  lv_obj_t *scale;
  lv_obj_t *needle;
  lv_obj_t *value;
  int ch;
  int32_t needle_len;
  char **labels;
} gauge_t;

static void open_detail(int ch);

static void
gauge_delete_cb(lv_event_t *e)
{
  gauge_t *g = lv_event_get_user_data(e);
  for (int i = 0; g->labels[i]; i++) {
    lv_free(g->labels[i]);
  }
  lv_free(g->labels);
  lv_free(g);
}

static void
open_detail_cb(lv_event_t *e)
{
  open_detail((int) (intptr_t) lv_event_get_user_data(e));
}

static gauge_t *
gauge_create(lv_obj_t *parent, int ch, int32_t size, bool clickable)
{
  const energy_channel_t *c = &energy_channels[ch];
  bool big                  = size >= 150;
  int32_t arc_w             = big ? 10 : 6;

  gauge_t *g = lv_malloc_zeroed(sizeof(gauge_t));
  g->ch      = ch;

  lv_obj_t *s = lv_scale_create(parent);
  g->scale    = s;
  lv_obj_set_size(s, size, size);
  lv_scale_set_mode(s, LV_SCALE_MODE_ROUND_INNER);
  lv_scale_set_angle_range(s, 270);
  lv_scale_set_rotation(s, 135);
  lv_scale_set_range(s, to_int(c->gauge_min), to_int(c->gauge_max));
  lv_scale_set_total_tick_count(s, c->gauge_ticks);
  lv_scale_set_major_tick_every(s, c->gauge_major_every);
  lv_scale_set_label_show(s, true);

  // Labels of the major ticks, in the shown unit
  int nlabels = (c->gauge_ticks - 1) / c->gauge_major_every + 1;
  g->labels   = lv_malloc_zeroed((nlabels + 1) * sizeof(char *));
  for (int i = 0; i < nlabels; i++) {
    g->labels[i] = lv_malloc(12);
    float v      = c->gauge_min + i * (c->gauge_max - c->gauge_min) / (nlabels - 1);
    lv_snprintf(g->labels[i], 12, "%g", (double) v);
  }
  lv_scale_set_text_src(s, (const char **) g->labels);

  lv_obj_set_style_arc_width(s, arc_w, LV_PART_MAIN);
  lv_obj_set_style_arc_color(s, lv_color_hex(COLOR_ARC), LV_PART_MAIN);
  lv_obj_set_style_length(s, big ? 10 : 6, LV_PART_INDICATOR);
  lv_obj_set_style_line_width(s, 2, LV_PART_INDICATOR);
  lv_obj_set_style_line_color(s, lv_color_hex(COLOR_TEXT), LV_PART_INDICATOR);
  lv_obj_set_style_length(s, big ? 5 : 3, LV_PART_ITEMS);
  lv_obj_set_style_line_width(s, 1, LV_PART_ITEMS);
  lv_obj_set_style_line_color(s, lv_color_hex(COLOR_DIM), LV_PART_ITEMS);
  lv_obj_set_style_text_font(s, big ? &lv_font_montserrat_12 : &lv_font_montserrat_10, LV_PART_INDICATOR);
  lv_obj_set_style_text_color(s, lv_color_hex(COLOR_DIM), LV_PART_INDICATOR);

  for (int i = 0; i < c->zone_count; i++) {
    lv_scale_section_t *sec = lv_scale_add_section(s);
    lv_scale_section_set_range(sec, to_int(c->zones[i].from), to_int(c->zones[i].to));
    lv_scale_section_set_style(sec, LV_PART_MAIN, zone_style(c->zones[i].color, arc_w));
  }

  g->needle = lv_line_create(s);
  lv_obj_set_style_line_width(g->needle, big ? 4 : 3, 0);
  lv_obj_set_style_line_color(g->needle, lv_color_hex(0xFFFFFF), 0);
  lv_obj_set_style_line_rounded(g->needle, true, 0);
  g->needle_len = size / 2 - arc_w - (big ? 8 : 4);

  // Hub
  lv_obj_t *hub = box(s);
  lv_obj_set_size(hub, big ? 14 : 8, big ? 14 : 8);
  lv_obj_set_style_radius(hub, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(hub, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(hub, lv_color_hex(0xFFFFFF), 0);
  lv_obj_center(hub);

  // Value in the open part at the bottom
  g->value = label(s, big ? &lv_font_montserrat_28 : &lv_font_montserrat_14, COLOR_TEXT, "--");
  alarm_prepare(g->value);
  lv_obj_align(g->value, LV_ALIGN_BOTTOM_MID, 0, big ? -14 : -2);
  if (big) {
    lv_obj_t *unit = label(s, &lv_font_montserrat_12, COLOR_DIM, c->unit);
    lv_obj_align(unit, LV_ALIGN_BOTTOM_MID, 0, 0);
  }

  lv_obj_add_event_cb(s, gauge_delete_cb, LV_EVENT_DELETE, g);
  if (clickable) {
    lv_obj_add_flag(s, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s, open_detail_cb, LV_EVENT_CLICKED, (void *) (intptr_t) ch);
  }
  return g;
}

static void
gauge_update(gauge_t *g)
{
  const energy_channel_t *c = &energy_channels[g->ch];
  float v;
  if (energy_get(g->ch, &v)) {
    lv_scale_set_line_needle_value(g->scale, g->needle, g->needle_len, to_int(v));
    lv_label_set_text_fmt(g->value, "%.*f", c->decimals, (double) v);
    lv_obj_remove_flag(g->needle, LV_OBJ_FLAG_HIDDEN);
  }
  else {
    lv_label_set_text(g->value, "--");
    lv_obj_add_flag(g->needle, LV_OBJ_FLAG_HIDDEN);
  }
  bool alarm = energy_alarm(g->ch);
  lv_obj_set_state(g->value, LV_STATE_USER_1, alarm);
  lv_obj_set_style_line_color(g->needle, lv_color_hex(alarm ? COLOR_ALARM : 0xFFFFFF), 0);
}

///////////////////////////////////////////////////////////////////////////////
// Chart: line chart with up to three series and min/max labels

typedef struct {
  lv_obj_t *chart;
  lv_chart_series_t *ser[3];
  int nser;
  int npoints;
  lv_obj_t *lbl_max;
  lv_obj_t *lbl_min;
  lv_obj_t *lbl_from;
  lv_obj_t *lbl_to;
  lv_obj_t *msg;
} chart_t;

static void
chart_create(chart_t *ch, lv_obj_t *parent, int32_t w, int32_t h, int nser, const uint32_t *colors)
{
  memset(ch, 0, sizeof(*ch));
  lv_obj_t *c = lv_chart_create(parent);
  ch->chart   = c;
  ch->nser    = nser;
  ch->npoints = CHART_POINTS;
  lv_obj_set_size(c, w, h - 14);
  lv_obj_align(c, LV_ALIGN_TOP_RIGHT, 0, 0);
  lv_chart_set_type(c, LV_CHART_TYPE_LINE);
  lv_chart_set_point_count(c, CHART_POINTS);
  lv_chart_set_div_line_count(c, 4, 6);
  lv_chart_set_update_mode(c, LV_CHART_UPDATE_MODE_SHIFT);
  lv_obj_set_style_size(c, 0, 0, LV_PART_INDICATOR); // No point markers
  lv_obj_set_style_line_width(c, 2, LV_PART_ITEMS);
  lv_obj_set_style_bg_color(c, lv_color_hex(COLOR_PANEL), 0);
  lv_obj_set_style_border_width(c, 0, 0);
  lv_obj_set_style_pad_all(c, 2, 0);
  lv_obj_set_style_line_color(c, lv_color_hex(COLOR_ARC), LV_PART_MAIN);
  lv_obj_remove_flag(c, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_remove_flag(c, LV_OBJ_FLAG_CLICKABLE);
  for (int i = 0; i < nser; i++) {
    ch->ser[i] = lv_chart_add_series(c, lv_color_hex(colors[i]), LV_CHART_AXIS_PRIMARY_Y);
    lv_chart_set_all_value(c, ch->ser[i], LV_CHART_POINT_NONE);
  }

  ch->lbl_max = label(c, &lv_font_montserrat_10, COLOR_DIM, "");
  lv_obj_align(ch->lbl_max, LV_ALIGN_TOP_LEFT, 2, 0);
  ch->lbl_min = label(c, &lv_font_montserrat_10, COLOR_DIM, "");
  lv_obj_align(ch->lbl_min, LV_ALIGN_BOTTOM_LEFT, 2, 0);
  ch->lbl_from = label(parent, &lv_font_montserrat_10, COLOR_DIM, "");
  lv_obj_align_to(ch->lbl_from, c, LV_ALIGN_OUT_BOTTOM_LEFT, 0, 1);
  ch->lbl_to = label(parent, &lv_font_montserrat_10, COLOR_DIM, "now");
  lv_obj_align_to(ch->lbl_to, c, LV_ALIGN_OUT_BOTTOM_RIGHT, 0, 1);
  ch->msg = label(c, &lv_font_montserrat_14, COLOR_TEXT, "");
  lv_obj_center(ch->msg);
  lv_obj_add_flag(ch->msg, LV_OBJ_FLAG_HIDDEN);
}

static void
chart_message(chart_t *ch, const char *msg)
{
  if (msg) {
    lv_label_set_text(ch->msg, msg);
    lv_obj_remove_flag(ch->msg, LV_OBJ_FLAG_HIDDEN);
  }
  else {
    lv_obj_add_flag(ch->msg, LV_OBJ_FLAG_HIDDEN);
  }
}

// Down-sample n values to the chart points (mean of each bucket)
static void
chart_set(chart_t *ch, int s, const float *vals, int n)
{
  for (int p = 0; p < ch->npoints; p++) {
    int from  = p * n / ch->npoints;
    int to    = LV_MAX((p + 1) * n / ch->npoints, from + 1); // Fewer values than points: repeat
    float sum = 0;
    int cnt   = 0;
    for (int i = from; i < to; i++) {
      if (!isnan(vals[i])) {
        sum += vals[i];
        cnt++;
      }
    }
    lv_chart_set_value_by_id(ch->chart, ch->ser[s], p, cnt ? to_int(sum / cnt) : LV_CHART_POINT_NONE);
  }
}

// Set the y range from the values in the chart
static void
chart_autoscale(chart_t *ch, int decimals, const char *unit)
{
  int32_t lo = INT32_MAX, hi = INT32_MIN;
  for (int s = 0; s < ch->nser; s++) {
    int32_t *y = lv_chart_get_y_array(ch->chart, ch->ser[s]);
    for (int p = 0; p < ch->npoints; p++) {
      if (y[p] != LV_CHART_POINT_NONE) {
        lo = LV_MIN(lo, y[p]);
        hi = LV_MAX(hi, y[p]);
      }
    }
  }
  if (lo > hi) {
    chart_message(ch, "No data yet");
    lv_label_set_text(ch->lbl_max, "");
    lv_label_set_text(ch->lbl_min, "");
    lv_chart_refresh(ch->chart);
    return;
  }
  chart_message(ch, NULL);
  int32_t pad = LV_MAX((hi - lo) / 10, 1);
  if (hi - lo < 2 * VALUE_SCALE / 10) {
    pad = (int32_t) (VALUE_SCALE / 10); // Flat line: show it in the middle
  }
  lv_chart_set_range(ch->chart, LV_CHART_AXIS_PRIMARY_Y, lo - pad, hi + pad);
  lv_label_set_text_fmt(ch->lbl_max, "max %.*f %s", decimals, (double) (hi / VALUE_SCALE), unit);
  lv_label_set_text_fmt(ch->lbl_min, "min %.*f %s", decimals, (double) (lo / VALUE_SCALE), unit);
  lv_chart_refresh(ch->chart);
}

///////////////////////////////////////////////////////////////////////////////
// Main screen

static gauge_t *s_total_gauge;
static lv_obj_t *s_today_lbl, *s_export_lbl, *s_meter_lbl, *s_phase_lbl[3];

typedef struct {
  int ch[3];
  gauge_t *gauge[3];
  lv_obj_t *names[3];
  lv_obj_t *gauge_box;
  lv_obj_t *chart_box;
  lv_obj_t *legend[3];
  chart_t chart;
  bool show_chart;
} group_t;

static group_t s_groups[3]; // Power, Current, Voltage

static lv_obj_t *s_all_values[ENERGY_CHANNELS];
static lv_obj_t *s_info_net, *s_info_sd, *s_info_time, *s_info_alarm;

static lv_obj_t *s_updated_lbl; // When the meter was last heard from

static void
build_total(lv_obj_t *tab)
{
  s_total_gauge = gauge_create(tab, CH_POWER_OUT, 176, true);
  lv_obj_align(s_total_gauge->scale, LV_ALIGN_LEFT_MID, 0, 0);

  lv_obj_t *col = box(tab);
  lv_obj_set_size(col, 128, LV_PCT(100));
  lv_obj_align(col, LV_ALIGN_RIGHT_MID, 0, 0);
  lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(col, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);

  label(col, &lv_font_montserrat_12, COLOR_DIM, "Used today");
  s_today_lbl = label(col, &lv_font_montserrat_20, COLOR_TEXT, "--");
  label(col, &lv_font_montserrat_12, COLOR_DIM, "Meter reading");
  s_meter_lbl = label(col, &lv_font_montserrat_14, COLOR_TEXT, "--");
  label(col, &lv_font_montserrat_12, COLOR_DIM, "Power in (export)");
  s_export_lbl = label(col, &lv_font_montserrat_14, COLOR_TEXT, "--");
  for (int i = 0; i < 3; i++) {
    s_phase_lbl[i] = label(col, &lv_font_montserrat_12, phase_colors[i], "");
    alarm_prepare(s_phase_lbl[i]);
  }
  s_updated_lbl = label(col, &lv_font_montserrat_10, COLOR_DIM, "");
}

static void
update_total(void)
{
  char buf[32];
  float kwh;
  gauge_update(s_total_gauge);
  if (datalog_today(CH_ENERGY_OUT, &kwh)) {
    lv_label_set_text_fmt(s_today_lbl, "%.2f kWh", (double) kwh);
  }
  else {
    lv_label_set_text(s_today_lbl, "--");
  }
  float meter;
  if (energy_get(CH_ENERGY_OUT, &meter)) {
    lv_label_set_text_fmt(s_meter_lbl, "%.0f kWh", (double) meter);
  }
  else {
    lv_label_set_text(s_meter_lbl, "--");
  }
  energy_format(CH_POWER_IN, buf, sizeof(buf), true);
  lv_label_set_text(s_export_lbl, buf);
  for (int i = 0; i < 3; i++) {
    energy_format(CH_POWER_OUT_L1 + i, buf, sizeof(buf), true);
    lv_label_set_text_fmt(s_phase_lbl[i], "L%d  %s", i + 1, buf);
    alarm_mark(s_phase_lbl[i], CH_POWER_OUT_L1 + i);
  }
  char when[40];
  energy_format_when(energy_last_us(-1), when, sizeof(when));
  lv_label_set_text_fmt(s_updated_lbl, "Updated %s", when);
}

static void
group_load_chart(group_t *g)
{
  float vals[120]; // Last 10 minutes
  for (int i = 0; i < 3; i++) {
    energy_ring_read(g->ch[i], vals, 120);
    chart_set(&g->chart, i, vals, 120);
  }
  const energy_channel_t *c = &energy_channels[g->ch[0]];
  chart_autoscale(&g->chart, c->decimals, c->unit);
}

static void
group_mode_cb(lv_event_t *e)
{
  group_t *g    = lv_event_get_user_data(e);
  lv_obj_t *bm  = lv_event_get_target_obj(e);
  g->show_chart = lv_buttonmatrix_get_selected_button(bm) == 1;
  if (g->show_chart) {
    lv_obj_add_flag(g->gauge_box, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(g->chart_box, LV_OBJ_FLAG_HIDDEN);
    group_load_chart(g);
  }
  else {
    lv_obj_remove_flag(g->gauge_box, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(g->chart_box, LV_OBJ_FLAG_HIDDEN);
  }
}

static void
build_group(lv_obj_t *tab, group_t *g, int first_ch)
{
  static const char *mode_map[] = { "Gauges", "Graph", "" };
  for (int i = 0; i < 3; i++) {
    g->ch[i] = first_ch + i;
  }

  g->gauge_box = box(tab);
  lv_obj_set_size(g->gauge_box, LV_PCT(100), 170);
  lv_obj_align(g->gauge_box, LV_ALIGN_TOP_MID, 0, 0);
  for (int i = 0; i < 3; i++) {
    lv_obj_t *cell = box(g->gauge_box);
    lv_obj_set_size(cell, 104, 170);
    lv_obj_align(cell, LV_ALIGN_TOP_LEFT, i * 104, 0);
    lv_obj_t *name = label(cell, &lv_font_montserrat_14, phase_colors[i], "");
    lv_label_set_text_fmt(name, "L%d", i + 1);
    lv_obj_align(name, LV_ALIGN_TOP_MID, 0, 6);
    g->gauge[i] = gauge_create(cell, g->ch[i], 100, true);
    lv_obj_align(g->gauge[i]->scale, LV_ALIGN_TOP_MID, 0, 30);
    g->names[i] = label(cell, &lv_font_montserrat_12, COLOR_DIM, energy_channels[g->ch[i]].unit);
    lv_obj_align(g->names[i], LV_ALIGN_TOP_MID, 0, 134);
  }

  g->chart_box = box(tab);
  lv_obj_set_size(g->chart_box, LV_PCT(100), 170);
  lv_obj_align(g->chart_box, LV_ALIGN_TOP_MID, 0, 0);
  chart_create(&g->chart, g->chart_box, 312, 150, 3, phase_colors);
  lv_label_set_text(g->chart.lbl_from, "-10 min");
  for (int i = 0; i < 3; i++) {
    g->legend[i] = label(g->chart_box, &lv_font_montserrat_12, phase_colors[i], "");
    alarm_prepare(g->legend[i]);
    lv_obj_align(g->legend[i], LV_ALIGN_BOTTOM_LEFT, 54 + i * 76, 0);
  }
  lv_obj_add_flag(g->chart_box, LV_OBJ_FLAG_HIDDEN);

  lv_obj_t *bm = lv_buttonmatrix_create(tab);
  lv_buttonmatrix_set_map(bm, mode_map);
  lv_buttonmatrix_set_button_ctrl_all(bm, LV_BUTTONMATRIX_CTRL_CHECKABLE);
  lv_buttonmatrix_set_one_checked(bm, true);
  lv_buttonmatrix_set_button_ctrl(bm, 0, LV_BUTTONMATRIX_CTRL_CHECKED);
  lv_obj_set_size(bm, 180, 30);
  lv_obj_set_style_pad_all(bm, 2, 0);
  lv_obj_set_style_text_font(bm, &lv_font_montserrat_12, 0);
  lv_obj_align(bm, LV_ALIGN_BOTTOM_MID, 0, 0);
  lv_obj_add_event_cb(bm, group_mode_cb, LV_EVENT_VALUE_CHANGED, g);
}

static void
update_group(group_t *g, bool new_sample)
{
  char buf[24];
  for (int i = 0; i < 3; i++) {
    if (g->show_chart) {
      energy_format(g->ch[i], buf, sizeof(buf), false);
      lv_label_set_text_fmt(g->legend[i], "L%d %s", i + 1, buf);
      alarm_mark(g->legend[i], g->ch[i]);
    }
    else {
      gauge_update(g->gauge[i]);
    }
  }
  if (g->show_chart && new_sample) {
    group_load_chart(g);
  }
}

static void
build_all(lv_obj_t *tab)
{
  lv_obj_set_flex_flow(tab, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(tab, 2, 0);
  for (int ch = 0; ch < ENERGY_CHANNELS; ch++) {
    lv_obj_t *row = box(tab);
    lv_obj_set_size(row, LV_PCT(100), 26);
    lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(row, lv_color_hex(COLOR_PANEL), 0);
    lv_obj_set_style_bg_color(row, lv_color_hex(COLOR_ARC), LV_STATE_PRESSED);
    lv_obj_set_style_radius(row, 4, 0);
    lv_obj_set_style_pad_hor(row, 6, 0);
    lv_obj_add_flag(row, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(row, open_detail_cb, LV_EVENT_CLICKED, (void *) (intptr_t) ch);

    lv_obj_t *name = label(row, &lv_font_montserrat_12, COLOR_DIM, energy_channels[ch].name);
    lv_obj_align(name, LV_ALIGN_LEFT_MID, 0, 0);
    s_all_values[ch] = label(row, &lv_font_montserrat_14, COLOR_TEXT, "--");
    alarm_prepare(s_all_values[ch]);
    lv_obj_align(s_all_values[ch], LV_ALIGN_RIGHT_MID, 0, 0);
  }
}

static void
update_all(void)
{
  char buf[32];
  for (int ch = 0; ch < ENERGY_CHANNELS; ch++) {
    energy_format(ch, buf, sizeof(buf), true);
    lv_label_set_text(s_all_values[ch], buf);
    alarm_mark(s_all_values[ch], ch);
  }
}

static void
brightness_cb(lv_event_t *e)
{
  lv_obj_t *slider = lv_event_get_target_obj(e);
  int v            = lv_slider_get_value(slider);
  display_backlight(v);
  if (lv_event_get_code(e) == LV_EVENT_RELEASED) {
    // In config.json with the other settings, or in NVS without an SD card
    cJSON *c = cJSON_CreateObject();
    cJSON_AddNumberToObject(c, "brightness", v);
    bool on_sd = config_write(c);
    cJSON_Delete(c);
    if (on_sd) {
      return;
    }
    nvs_handle_t nvs;
    if (nvs_open("ui", NVS_READWRITE, &nvs) == ESP_OK) {
      nvs_set_u8(nvs, "bright", (uint8_t) v);
      nvs_commit(nvs);
      nvs_close(nvs);
    }
  }
}

int
ui_saved_brightness(void)
{
  if (g_config.brightness > 0) {
    return g_config.brightness; // From config.json
  }
  uint8_t v = 80;
  nvs_handle_t nvs;
  if (nvs_open("ui", NVS_READONLY, &nvs) == ESP_OK) {
    nvs_get_u8(nvs, "bright", &v);
    nvs_close(nvs);
  }
  return LV_CLAMP(10, v, 100);
}

static void
calibrate_cb(lv_event_t *e)
{
  ui_show_calibration();
}

static void
wifi_setup_cb(lv_event_t *e)
{
  ui_show_wifi();
}

static void
settings_cb(lv_event_t *e)
{
  ui_show_settings();
}

static lv_obj_t *s_info_about;

static void
build_info(lv_obj_t *tab)
{
  lv_obj_set_flex_flow(tab, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(tab, 6, 0);

  s_info_time  = label(tab, &lv_font_montserrat_14, COLOR_TEXT, "");
  s_info_alarm = label(tab, &lv_font_montserrat_12, COLOR_TEXT, "");
  alarm_prepare(s_info_alarm);
  lv_obj_add_state(s_info_alarm, LV_STATE_USER_1);
  lv_obj_add_flag(s_info_alarm, LV_OBJ_FLAG_HIDDEN);
  s_info_net  = label(tab, &lv_font_montserrat_12, COLOR_TEXT, "");
  lv_label_set_long_mode(s_info_net, LV_LABEL_LONG_WRAP);
  lv_obj_set_width(s_info_net, LV_PCT(100));
  s_info_sd = label(tab, &lv_font_montserrat_12, COLOR_TEXT, "");
  lv_label_set_long_mode(s_info_sd, LV_LABEL_LONG_WRAP);
  lv_obj_set_width(s_info_sd, LV_PCT(100));

  label(tab, &lv_font_montserrat_12, COLOR_DIM, "Brightness");
  lv_obj_t *slider = lv_slider_create(tab);
  lv_obj_set_width(slider, LV_PCT(90));
  lv_slider_set_range(slider, 10, 100);
  lv_slider_set_value(slider, ui_saved_brightness(), LV_ANIM_OFF);
  lv_obj_add_event_cb(slider, brightness_cb, LV_EVENT_VALUE_CHANGED, NULL);
  lv_obj_add_event_cb(slider, brightness_cb, LV_EVENT_RELEASED, NULL);

  lv_obj_t *row = box(tab);
  lv_obj_set_size(row, LV_PCT(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_column(row, 8, 0);
  lv_obj_t *btn = lv_button_create(row);
  lv_obj_t *bl  = label(btn, &lv_font_montserrat_14, 0xFFFFFF, LV_SYMBOL_WIFI " Wi-Fi setup");
  lv_obj_center(bl);
  lv_obj_add_event_cb(btn, wifi_setup_cb, LV_EVENT_CLICKED, NULL);
  btn = lv_button_create(row);
  bl  = label(btn, &lv_font_montserrat_14, 0xFFFFFF, "Calibrate touch");
  lv_obj_center(bl);
  lv_obj_add_event_cb(btn, calibrate_cb, LV_EVENT_CLICKED, NULL);
  btn = lv_button_create(tab);
  bl  = label(btn, &lv_font_montserrat_14, 0xFFFFFF, LV_SYMBOL_SETTINGS " Settings: alarms, event source...");
  lv_obj_center(bl);
  lv_obj_add_event_cb(btn, settings_cb, LV_EVENT_CLICKED, NULL);

  s_info_about = label(tab, &lv_font_montserrat_12, COLOR_DIM, "");
}

static void
update_info(void)
{
  char buf[360];
  time_t now = time(NULL);
  struct tm tm;
  localtime_r(&now, &tm);
  if (now > 1700000000) {
    strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", &tm);
  }
  else {
    strlcpy(buf, "Clock not set yet", sizeof(buf));
  }
  lv_label_set_text(s_info_time, buf);
  if (energy_alarm_text(buf, sizeof(buf))) {
    lv_label_set_text(s_info_alarm, buf);
    lv_obj_remove_flag(s_info_alarm, LV_OBJ_FLAG_HIDDEN);
  }
  else {
    lv_obj_add_flag(s_info_alarm, LV_OBJ_FLAG_HIDDEN);
  }
  net_status(buf, sizeof(buf));
  lv_label_set_text(s_info_net, buf);
  datalog_status(buf, sizeof(buf));
  lv_label_set_text_fmt(s_info_sd, "SD card: %s", buf);

  const esp_app_desc_t *app = esp_app_get_description();
  lv_label_set_text_fmt(s_info_about,
                        "VSCP energy display %s\nSettings: %s%s\nData: VSCP demo server, Raspberry Pi 6\n"
                        "https://www.vscp.org",
                        app->version, g_config.from_sd ? "SD card config.json" : "built in",
                        g_config.wifi_saved ? ", Wi-Fi set on the screen" : "");
}

///////////////////////////////////////////////////////////////////////////////
// Detail screen

static const char *detail_map[] = { "Gauge", "10 min", "1 h", "24 h", "7 d", "" };
static const uint32_t detail_range_s[] = { 0, 600, 3600, 24 * 3600, 7 * 24 * 3600 };

static struct {
  lv_obj_t *scr;
  int ch;
  int mode;
  lv_obj_t *value;
  gauge_t *gauge;
  lv_obj_t *number_box;
  lv_obj_t *number;
  lv_obj_t *number_sub;
  lv_obj_t *chart_box;
  chart_t chart;
  uint32_t hist_id;
  uint32_t hist_ticks;
  lv_obj_t *modes; // Gauge/10 min/... buttons
  lv_obj_t *obis;  // OBIS code and when the reading came
} s_det;

static void
detail_back_cb(lv_event_t *e)
{
  lv_screen_load_anim(s_main, LV_SCR_LOAD_ANIM_NONE, 0, 0, true);
}

static void
detail_deleted_cb(lv_event_t *e)
{
  memset(&s_det, 0, sizeof(s_det));
}

static void
detail_load_chart(void)
{
  const energy_channel_t *c = &energy_channels[s_det.ch];
  static const char *from[] = { "", "-10 min", "-1 h", "-24 h", "-7 days" };
  lv_label_set_text(s_det.chart.lbl_from, from[s_det.mode]);
  s_det.hist_id = 0;

  if (s_det.mode <= 2) { // From memory
    static float vals[ENERGY_RING_LEN];
    int n = detail_range_s[s_det.mode] / ENERGY_RING_PERIOD_S;
    energy_ring_read(s_det.ch, vals, n);
    chart_set(&s_det.chart, 0, vals, n);
    chart_autoscale(&s_det.chart, c->decimals, c->unit);
    return;
  }

  lv_chart_set_all_value(s_det.chart.chart, s_det.chart.ser[0], LV_CHART_POINT_NONE);
  lv_label_set_text(s_det.chart.lbl_max, "");
  lv_label_set_text(s_det.chart.lbl_min, "");
  if (!datalog_sd_ok()) {
    chart_message(&s_det.chart, "No SD card");
    return;
  }
  s_det.hist_id = datalog_history_request(s_det.ch, detail_range_s[s_det.mode], CHART_POINTS);
  chart_message(&s_det.chart, s_det.hist_id ? "Reading SD card..." : "Clock not set yet");
  s_det.hist_ticks = 0;
}

static void
detail_poll_history(void)
{
  static float vals[CHART_POINTS];
  if (!s_det.hist_id) {
    return;
  }
  history_state_t st = datalog_history_poll(s_det.hist_id, vals);
  if (st == HISTORY_BUSY) {
    return;
  }
  s_det.hist_id = 0;
  if (st == HISTORY_FAILED) {
    chart_message(&s_det.chart, "Could not read the log");
    return;
  }
  const energy_channel_t *c = &energy_channels[s_det.ch];
  chart_set(&s_det.chart, 0, vals, CHART_POINTS);
  chart_autoscale(&s_det.chart, c->decimals, c->unit);
}

static void
detail_set_mode(int mode)
{
  s_det.mode = mode;
  if (s_det.modes) {
    lv_buttonmatrix_set_button_ctrl(s_det.modes, mode, LV_BUTTONMATRIX_CTRL_CHECKED);
  }
  if (mode == 0) {
    lv_obj_add_flag(s_det.chart_box, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(s_det.gauge ? s_det.gauge->scale : s_det.number_box, LV_OBJ_FLAG_HIDDEN);
  }
  else {
    lv_obj_add_flag(s_det.gauge ? s_det.gauge->scale : s_det.number_box, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(s_det.chart_box, LV_OBJ_FLAG_HIDDEN);
    detail_load_chart();
  }
}

static void
detail_mode_cb(lv_event_t *e)
{
  detail_set_mode(lv_buttonmatrix_get_selected_button(lv_event_get_target_obj(e)));
}

static void
update_detail(bool new_sample)
{
  char buf[32];
  energy_format(s_det.ch, buf, sizeof(buf), true);
  lv_label_set_text(s_det.value, buf);
  alarm_mark(s_det.value, s_det.ch);
  char when[40];
  energy_format_when(energy_last_us(s_det.ch), when, sizeof(when));
  lv_label_set_text_fmt(s_det.obis, "%s   %s", energy_channels[s_det.ch].obis, when);
  if (s_det.mode == 0) {
    if (s_det.gauge) {
      gauge_update(s_det.gauge);
    }
    else {
      energy_format(s_det.ch, buf, sizeof(buf), false);
      lv_label_set_text(s_det.number, buf);
      float kwh;
      if (datalog_today(s_det.ch, &kwh)) {
        lv_label_set_text_fmt(s_det.number_sub, "Today %.2f %s", (double) kwh, energy_channels[s_det.ch].unit);
      }
    }
  }
  else if (s_det.mode <= 2 && new_sample) {
    detail_load_chart();
  }
  detail_poll_history();
}

static void
open_detail(int ch)
{
  const energy_channel_t *c = &energy_channels[ch];
  memset(&s_det, 0, sizeof(s_det));
  s_det.ch = ch;

  lv_obj_t *scr = lv_obj_create(NULL);
  s_det.scr     = scr;
  lv_obj_set_style_bg_color(scr, lv_color_hex(COLOR_BG), 0);
  lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_event_cb(scr, detail_deleted_cb, LV_EVENT_DELETE, NULL);

  // Header
  lv_obj_t *back = lv_button_create(scr);
  lv_obj_set_size(back, 44, 28);
  lv_obj_align(back, LV_ALIGN_TOP_LEFT, 2, 2);
  lv_obj_t *bl = label(back, &lv_font_montserrat_14, 0xFFFFFF, LV_SYMBOL_LEFT);
  lv_obj_center(bl);
  lv_obj_add_event_cb(back, detail_back_cb, LV_EVENT_CLICKED, NULL);

  lv_obj_t *title = label(scr, &lv_font_montserrat_14, COLOR_TEXT, c->name);
  lv_obj_set_width(title, 150); // Room for the value on the right
  lv_label_set_long_mode(title, LV_LABEL_LONG_SCROLL_CIRCULAR);
  lv_obj_align(title, LV_ALIGN_TOP_LEFT, 52, 2);
  s_det.obis = label(scr, &lv_font_montserrat_10, COLOR_DIM, c->obis);
  lv_obj_align(s_det.obis, LV_ALIGN_TOP_LEFT, 52, 19);
  s_det.value = label(scr, &lv_font_montserrat_14, COLOR_TEXT, "--");
  alarm_prepare(s_det.value);
  lv_obj_align(s_det.value, LV_ALIGN_TOP_RIGHT, -4, 8);

  // Body
  lv_obj_t *body = box(scr);
  lv_obj_set_size(body, 320, 174);
  lv_obj_align(body, LV_ALIGN_TOP_MID, 0, 32);

  if (c->gauge_ticks) {
    s_det.gauge = gauge_create(body, ch, 172, false);
    lv_obj_center(s_det.gauge->scale);
  }
  else {
    s_det.number_box = box(body);
    lv_obj_set_size(s_det.number_box, LV_PCT(100), LV_PCT(100));
    s_det.number = label(s_det.number_box, &lv_font_montserrat_40, COLOR_TEXT, "--");
    lv_obj_align(s_det.number, LV_ALIGN_CENTER, 0, -20);
    lv_obj_t *unit = label(s_det.number_box, &lv_font_montserrat_20, COLOR_DIM, c->unit);
    lv_obj_align(unit, LV_ALIGN_CENTER, 0, 16);
    s_det.number_sub = label(s_det.number_box, &lv_font_montserrat_14, COLOR_SERIES, "");
    lv_obj_align(s_det.number_sub, LV_ALIGN_CENTER, 0, 46);
  }

  s_det.chart_box = box(body);
  lv_obj_set_size(s_det.chart_box, 316, 172);
  lv_obj_center(s_det.chart_box);
  static const uint32_t color[] = { COLOR_SERIES };
  chart_create(&s_det.chart, s_det.chart_box, 316, 172, 1, color);
  lv_obj_add_flag(s_det.chart_box, LV_OBJ_FLAG_HIDDEN);

  // Mode
  lv_obj_t *bm = lv_buttonmatrix_create(scr);
  s_det.modes   = bm;
  lv_buttonmatrix_set_map(bm, detail_map);
  lv_buttonmatrix_set_button_ctrl_all(bm, LV_BUTTONMATRIX_CTRL_CHECKABLE);
  lv_buttonmatrix_set_one_checked(bm, true);
  lv_buttonmatrix_set_button_ctrl(bm, 0, LV_BUTTONMATRIX_CTRL_CHECKED);
  lv_obj_set_size(bm, 316, 32);
  lv_obj_set_style_pad_all(bm, 2, 0);
  lv_obj_set_style_text_font(bm, &lv_font_montserrat_12, 0);
  lv_obj_align(bm, LV_ALIGN_BOTTOM_MID, 0, -1);
  lv_obj_add_event_cb(bm, detail_mode_cb, LV_EVENT_VALUE_CHANGED, NULL);

  detail_set_mode(0);
  update_detail(false);
  lv_screen_load(scr);
}

///////////////////////////////////////////////////////////////////////////////
// Updates and buttons

static lv_obj_t *s_alarm_frame; // Red frame round the screen while a value is over its alarm level

// Show the alarm frame (blinking) on the main screen and a reading's page, and log when it starts and ends
static void
update_alarm(void)
{
  static int last_n;
  static bool blink;
  char text[256];
  int n = energy_alarm_text(text, sizeof(text));
  if (n && !last_n) {
    ESP_LOGW(TAG, "Alarm: %s", text);
  }
  else if (!n && last_n) {
    ESP_LOGI(TAG, "Alarm over");
  }
  last_n = n;

  lv_obj_t *scr = lv_screen_active();
  if (n && (scr == s_main || (s_det.scr && scr == s_det.scr))) {
    blink = !blink;
    lv_obj_set_style_border_opa(s_alarm_frame, blink ? LV_OPA_COVER : LV_OPA_40, 0);
    lv_obj_remove_flag(s_alarm_frame, LV_OBJ_FLAG_HIDDEN);
  }
  else {
    lv_obj_add_flag(s_alarm_frame, LV_OBJ_FLAG_HIDDEN);
  }
}

static void
update_timer_cb(lv_timer_t *t)
{
  if (t) {
    update_alarm();
  }
  static int64_t last_sample;
  int64_t sample  = (int64_t) time(NULL) / ENERGY_RING_PERIOD_S;
  bool new_sample = sample != last_sample;
  last_sample     = sample;

  if (s_det.scr && lv_screen_active() == s_det.scr) {
    update_detail(new_sample);
    return;
  }
  if (lv_screen_active() != s_main) {
    return;
  }
  switch (lv_tabview_get_tab_active(s_tabview)) {
    case TAB_TOTAL:
      update_total();
      break;
    case TAB_POWER:
    case TAB_CURRENT:
    case TAB_VOLTAGE:
      update_group(&s_groups[lv_tabview_get_tab_active(s_tabview) - TAB_POWER], new_sample);
      break;
    case TAB_ALL:
      update_all();
      break;
    case TAB_INFO:
      update_info();
      break;
  }
}

static void
button_timer_cb(lv_timer_t *t)
{
  static bool was_down[2];
  // BOOT: next tab. Reed switch (magnet): previous tab. Both: back from a reading's page
  static const int pins[2] = { BOARD_BOOT_PIN, BOARD_REED_PIN };
  for (int i = 0; i < 2; i++) {
    bool down = gpio_get_level(pins[i]) == 0;
    if (down && !was_down[i]) {
      if (s_det.scr && lv_screen_active() == s_det.scr) {
        lv_screen_load_anim(s_main, LV_SCR_LOAD_ANIM_NONE, 0, 0, true);
      }
      else if (lv_screen_active() == s_main) {
        int tab = lv_tabview_get_tab_active(s_tabview);
        tab     = (i == 0) ? (tab + 1) % TAB_COUNT : (tab + TAB_COUNT - 1) % TAB_COUNT;
        lv_tabview_set_active(s_tabview, tab, LV_ANIM_ON);
      }
    }
    was_down[i] = down;
  }
}

static void
tab_changed_cb(lv_event_t *e)
{
  update_timer_cb(NULL);
}

static void
build_main(void)
{
  s_main = lv_obj_create(NULL);
  lv_obj_set_style_bg_color(s_main, lv_color_hex(COLOR_BG), 0);

  s_tabview = lv_tabview_create(s_main);
  lv_tabview_set_tab_bar_position(s_tabview, LV_DIR_TOP);
  lv_tabview_set_tab_bar_size(s_tabview, TAB_BAR_H);
  lv_obj_set_style_bg_color(s_tabview, lv_color_hex(COLOR_BG), 0);
  lv_obj_t *bar = lv_tabview_get_tab_bar(s_tabview);
  lv_obj_set_style_text_font(bar, &lv_font_montserrat_12, 0);
  lv_obj_set_style_bg_color(bar, lv_color_hex(COLOR_PANEL), 0);

  static const char *names[TAB_COUNT] = { "Total", "Power", "Current", "Voltage", "All", "Info" };
  lv_obj_t *tabs[TAB_COUNT];
  for (int i = 0; i < TAB_COUNT; i++) {
    tabs[i] = lv_tabview_add_tab(s_tabview, names[i]);
    lv_obj_set_style_pad_all(tabs[i], 4, 0);
    if (i != TAB_ALL && i != TAB_INFO) {
      lv_obj_remove_flag(tabs[i], LV_OBJ_FLAG_SCROLLABLE);
    }
  }
  lv_obj_add_event_cb(s_tabview, tab_changed_cb, LV_EVENT_VALUE_CHANGED, NULL);

  build_total(tabs[TAB_TOTAL]);
  build_group(tabs[TAB_POWER], &s_groups[0], CH_POWER_OUT_L1);
  build_group(tabs[TAB_CURRENT], &s_groups[1], CH_CURRENT_L1);
  build_group(tabs[TAB_VOLTAGE], &s_groups[2], CH_VOLTAGE_L1);
  build_all(tabs[TAB_ALL]);
  build_info(tabs[TAB_INFO]);

  gpio_config_t io = {
    .pin_bit_mask = (1ULL << BOARD_BOOT_PIN) | (1ULL << BOARD_REED_PIN),
    .mode         = GPIO_MODE_INPUT,
    .pull_up_en   = GPIO_PULLUP_ENABLE,
  };
  gpio_config(&io);

  s_alarm_frame = box(lv_layer_top());
  lv_obj_set_size(s_alarm_frame, BOARD_LCD_H_RES, BOARD_LCD_V_RES);
  lv_obj_set_style_border_color(s_alarm_frame, lv_color_hex(COLOR_ALARM), 0);
  lv_obj_set_style_border_width(s_alarm_frame, 4, 0);
  lv_obj_remove_flag(s_alarm_frame, LV_OBJ_FLAG_CLICKABLE); // Touches go through
  lv_obj_add_flag(s_alarm_frame, LV_OBJ_FLAG_HIDDEN);

  lv_timer_create(update_timer_cb, UPDATE_MS, NULL);
  lv_timer_create(button_timer_cb, 50, NULL);
}

void
ui_show_main(void)
{
  if (!s_main) {
    build_main();
    update_timer_cb(NULL);
  }
  lv_screen_load_anim(s_main, LV_SCR_LOAD_ANIM_FADE_IN, 400, 0, true);
}

///////////////////////////////////////////////////////////////////////////////
// Splash

void
ui_show_splash(lv_display_t *disp)
{
  lv_theme_t *theme = lv_theme_default_init(disp, lv_color_hex(0x2F6FAF), lv_color_hex(0xFFDD00), true,
                                            &lv_font_montserrat_14);
  lv_display_set_theme(disp, theme);

  lv_obj_t *scr = lv_obj_create(NULL);
  lv_obj_set_style_bg_color(scr, lv_color_hex(vscp_logo_background), 0);
  lv_obj_t *img = lv_image_create(scr);
  lv_image_set_src(img, &vscp_logo);
  lv_obj_center(img);
  lv_screen_load(scr);
}

///////////////////////////////////////////////////////////////////////////////
// Touch calibration

static struct {
  lv_obj_t *scr;
  lv_obj_t *cross;
  lv_obj_t *text;
  lv_timer_t *timer;
  int point;
  int screen[6];
  int raw[6];
  int sum_x, sum_y, n;
  bool wait_release;
  uint32_t idle;
} s_cal;

static const int cal_points[6] = { 30, 30, 290, 120, 160, 210 };

static void
cal_show_point(void)
{
  lv_obj_set_pos(s_cal.cross, cal_points[s_cal.point * 2] - 15, cal_points[s_cal.point * 2 + 1] - 15);
  lv_label_set_text_fmt(s_cal.text, "Touch the centre of the cross\nwith a stylus (%d of 3)", s_cal.point + 1);
}

// With an SD card the calibration goes in config.json too, which is read after NVS
static void
cal_save_to_sd(void)
{
  float cal[6];
  touch_get_calibration(cal);
  cJSON *c   = cJSON_CreateObject();
  cJSON *arr = cJSON_AddArrayToObject(c, "touch_calibration");
  for (int i = 0; i < 6; i++) {
    // Rounded, so the file is readable: 6 decimals for the factors, 1 for the offsets
    double v = (i % 3 == 2) ? round(cal[i] * 10) / 10 : round(cal[i] * 1000000) / 1000000;
    cJSON_AddItemToArray(arr, cJSON_CreateNumber(v));
  }
  config_write(c);
  cJSON_Delete(c);
}

static void
cal_done(const char *msg)
{
  lv_timer_delete(s_cal.timer);
  s_cal.timer = NULL;
  lv_label_set_text(s_cal.text, msg);
  lv_obj_add_flag(s_cal.cross, LV_OBJ_FLAG_HIDDEN);
  ui_show_main();
}

static void
cal_timer_cb(lv_timer_t *t)
{
  int rx, ry;
  bool pressed = touch_read_raw(&rx, &ry);

  if (s_cal.wait_release) {
    if (!pressed && ++s_cal.idle > 4) {
      s_cal.wait_release = false;
      s_cal.idle         = 0;
      if (s_cal.point == 3) {
        bool ok = touch_calibrate(cal_points, s_cal.raw); // Saved in NVS
        if (!ok) {
          touch_default_calibration();
        }
        else {
          cal_save_to_sd();
        }
        cal_done(ok ? "Saved" : "Failed, default calibration is used");
      }
      else {
        cal_show_point();
      }
    }
    return;
  }

  if (pressed) {
    s_cal.sum_x += rx;
    s_cal.sum_y += ry;
    s_cal.n++;
    s_cal.idle = 0;
    if (s_cal.n == 12) {
      s_cal.raw[s_cal.point * 2]     = s_cal.sum_x / s_cal.n;
      s_cal.raw[s_cal.point * 2 + 1] = s_cal.sum_y / s_cal.n;
      s_cal.sum_x = s_cal.sum_y = s_cal.n = 0;
      s_cal.point++;
      s_cal.wait_release = true;
      lv_label_set_text(s_cal.text, "Release");
    }
  }
  else {
    s_cal.sum_x = s_cal.sum_y = s_cal.n = 0;
    if (++s_cal.idle > 30 * 1000 / 25) { // 30 s without touch
      touch_default_calibration();
      cal_done("No touch, calibration not changed");
    }
  }
}

void
ui_show_calibration(void)
{
  memset(&s_cal, 0, sizeof(s_cal));
  lv_obj_t *scr = lv_obj_create(NULL);
  s_cal.scr     = scr;
  lv_obj_set_style_bg_color(scr, lv_color_hex(0x000000), 0);
  lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);

  s_cal.text = label(scr, &lv_font_montserrat_14, COLOR_TEXT, "");
  lv_obj_set_style_text_align(s_cal.text, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_align(s_cal.text, LV_ALIGN_CENTER, 0, -20);

  // A 31x31 cross
  s_cal.cross = box(scr);
  lv_obj_set_size(s_cal.cross, 31, 31);
  for (int i = 0; i < 2; i++) {
    lv_obj_t *bar = box(s_cal.cross);
    lv_obj_set_size(bar, i ? 31 : 3, i ? 3 : 31);
    lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(bar, lv_color_hex(0xFF4040), 0);
    lv_obj_center(bar);
  }

  cal_show_point();
  s_cal.timer = lv_timer_create(cal_timer_cb, 25, NULL);

  // The main screen is shown when done. Delete the screen replaced
  // here unless it is the main screen (the splash when started at boot).
  bool from_main = s_main && lv_screen_active() == s_main;
  if (!s_main) {
    build_main();
  }
  lv_screen_load_anim(scr, LV_SCR_LOAD_ANIM_NONE, 0, 0, !from_main);
}


///////////////////////////////////////////////////////////////////////////////
// Wi-Fi setup
//
// List of networks (scan) -> password with a keyboard -> connect. The
// network is saved in NVS when the connection works. If it does not, the
// network used before is connected again.

#define WIFI_MAX_APS     20
#define WIFI_CONNECT_S   25
#define WIFI_PAGE_LIST   0
#define WIFI_PAGE_SSID   1
#define WIFI_PAGE_PASS   2
#define WIFI_PAGE_CONN   3
#define WIFI_PAGE_RESULT 4

static struct {
  lv_obj_t *scr;
  lv_timer_t *timer;
  int page;
  lv_obj_t *list;
  lv_obj_t *status;
  lv_obj_t *ta;
  net_ap_t aps[WIFI_MAX_APS];
  int n_aps;
  bool scanning;
  int scan_retries;
  char ssid[33];
  bool secure;
  char prev_ssid[33];
  char prev_password[65];
  uint32_t ticks;
} s_wifi;

static void wifi_page_list(bool scan);
static void wifi_page_text(int page);

static void
wifi_close_cb(lv_event_t *e)
{
  ui_show_main();
}

static void
wifi_deleted_cb(lv_event_t *e)
{
  if (s_wifi.timer) {
    lv_timer_delete(s_wifi.timer);
  }
  memset(&s_wifi, 0, sizeof(s_wifi));
}

static lv_obj_t *
wifi_header(const char *title, lv_event_cb_t back_cb)
{
  lv_obj_clean(s_wifi.scr);
  lv_obj_t *back = lv_button_create(s_wifi.scr);
  lv_obj_set_size(back, 44, 30);
  lv_obj_set_pos(back, 4, 4);
  lv_obj_t *bl = label(back, &lv_font_montserrat_14, 0xFFFFFF, LV_SYMBOL_LEFT);
  lv_obj_center(bl);
  lv_obj_add_event_cb(back, back_cb, LV_EVENT_CLICKED, NULL);
  lv_obj_t *t = label(s_wifi.scr, &lv_font_montserrat_14, COLOR_TEXT, title);
  lv_label_set_long_mode(t, LV_LABEL_LONG_DOT);
  lv_obj_set_width(t, 210);
  lv_obj_set_pos(t, 56, 4);
  s_wifi.status = label(s_wifi.scr, &lv_font_montserrat_12, COLOR_DIM, "");
  lv_label_set_long_mode(s_wifi.status, LV_LABEL_LONG_DOT);
  lv_obj_set_width(s_wifi.status, 210);
  lv_obj_set_pos(s_wifi.status, 56, 22);
  return t;
}

static void
wifi_connect(void)
{
  const char *pw = s_wifi.secure ? lv_textarea_get_text(s_wifi.ta) : "";
  if (s_wifi.secure && strlen(pw) < 8) {
    lv_obj_set_style_text_color(s_wifi.status, lv_color_hex(0xFF6060), 0);
    lv_label_set_text(s_wifi.status, "At least 8 characters");
    return;
  }
  char password[65];
  strlcpy(password, pw, sizeof(password));
  strlcpy(s_wifi.prev_ssid, g_config.wifi_ssid, sizeof(s_wifi.prev_ssid));
  strlcpy(s_wifi.prev_password, g_config.wifi_password, sizeof(s_wifi.prev_password));

  lv_obj_clean(s_wifi.scr);
  s_wifi.page  = WIFI_PAGE_CONN;
  s_wifi.ticks = 0;
  lv_obj_t *sp = lv_spinner_create(s_wifi.scr);
  lv_obj_set_size(sp, 60, 60);
  lv_obj_align(sp, LV_ALIGN_CENTER, 0, -30);
  s_wifi.status = label(s_wifi.scr, &lv_font_montserrat_14, COLOR_TEXT, "");
  lv_label_set_text_fmt(s_wifi.status, "Connecting to %s...", s_wifi.ssid);
  lv_obj_align(s_wifi.status, LV_ALIGN_CENTER, 0, 30);

  net_wifi_set(s_wifi.ssid, password);
}

static void
wifi_again_cb(lv_event_t *e)
{
  if (s_wifi.secure) {
    wifi_page_text(WIFI_PAGE_PASS);
  }
  else {
    wifi_page_list(false);
  }
}

static void
wifi_list_cb(lv_event_t *e)
{
  wifi_page_list(true);
}

static void
wifi_result(bool ok, const char *why)
{
  lv_obj_clean(s_wifi.scr);
  s_wifi.page = WIFI_PAGE_RESULT;
  lv_obj_t *t = label(s_wifi.scr, &lv_font_montserrat_20, ok ? 0x60D060 : 0xFF6060,
                      ok ? LV_SYMBOL_OK " Connected" : LV_SYMBOL_CLOSE " Not connected");
  lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 30);
  lv_obj_t *msg = label(s_wifi.scr, &lv_font_montserrat_14, COLOR_TEXT, "");
  lv_obj_set_width(msg, 300);
  lv_label_set_long_mode(msg, LV_LABEL_LONG_WRAP);
  lv_obj_set_style_text_align(msg, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_align(msg, LV_ALIGN_TOP_MID, 0, 70);
  if (ok) {
    char ip[20];
    net_wifi_ip(ip, sizeof(ip));
    lv_label_set_text_fmt(msg, "%s\nIP address %s\n\nThe network is saved and used from now on.", s_wifi.ssid, ip);
  }
  else if (s_wifi.prev_ssid[0]) {
    lv_label_set_text_fmt(msg, "%s: %s\n\n%s is used again.", s_wifi.ssid, why, s_wifi.prev_ssid);
  }
  else {
    lv_label_set_text_fmt(msg, "%s: %s", s_wifi.ssid, why);
  }

  lv_obj_t *done = lv_button_create(s_wifi.scr);
  lv_obj_set_size(done, 120, 40);
  lv_obj_align(done, ok ? LV_ALIGN_BOTTOM_MID : LV_ALIGN_BOTTOM_RIGHT, ok ? 0 : -20, -16);
  lv_obj_t *dl = label(done, &lv_font_montserrat_14, 0xFFFFFF, ok ? "Done" : "Networks");
  lv_obj_center(dl);
  lv_obj_add_event_cb(done, ok ? wifi_close_cb : wifi_list_cb, LV_EVENT_CLICKED, NULL);
  if (!ok) {
    lv_obj_t *again = lv_button_create(s_wifi.scr);
    lv_obj_set_size(again, 120, 40);
    lv_obj_align(again, LV_ALIGN_BOTTOM_LEFT, 20, -16);
    lv_obj_t *al = label(again, &lv_font_montserrat_14, 0xFFFFFF, "Try again");
    lv_obj_center(al);
    lv_obj_add_event_cb(again, wifi_again_cb, LV_EVENT_CLICKED, NULL);
  }
}

static void
wifi_poll_connect(void)
{
  s_wifi.ticks++;
  if (net_wifi_connected()) {
    config_save_wifi(g_config.wifi_ssid, g_config.wifi_password);
    wifi_result(true, NULL);
    return;
  }
  // The first attempt can fail while the access point is still busy with
  // the earlier one, so a failure must be seen after a few seconds
  const char *why = net_wifi_failure();
  bool give_up    = s_wifi.ticks * 200 >= WIFI_CONNECT_S * 1000 || (why && s_wifi.ticks * 200 >= 8000);
  if (give_up) {
    if (!why) {
      why = "no answer";
    }
    char reason[32];
    strlcpy(reason, why, sizeof(reason));
    if (s_wifi.prev_ssid[0]) {
      net_wifi_set(s_wifi.prev_ssid, s_wifi.prev_password);
    }
    wifi_result(false, reason);
  }
}

static void
wifi_text_cb(lv_event_t *e)
{
  lv_event_code_t code = lv_event_get_code(e);
  if (code == LV_EVENT_CANCEL) {
    wifi_page_list(false);
    return;
  }
  if (code != LV_EVENT_READY) {
    return;
  }
  if (s_wifi.page == WIFI_PAGE_SSID) {
    const char *ssid = lv_textarea_get_text(s_wifi.ta);
    if (!ssid[0]) {
      return;
    }
    strlcpy(s_wifi.ssid, ssid, sizeof(s_wifi.ssid));
    s_wifi.secure = true;
    wifi_page_text(WIFI_PAGE_PASS);
  }
  else {
    wifi_connect();
  }
}

static void
wifi_text_back_cb(lv_event_t *e)
{
  wifi_page_list(false);
}

static void
wifi_show_cb(lv_event_t *e)
{
  lv_obj_t *btn = lv_event_get_target_obj(e);
  bool hidden   = lv_textarea_get_password_mode(s_wifi.ta);
  lv_textarea_set_password_mode(s_wifi.ta, !hidden);
  lv_label_set_text(lv_obj_get_child(btn, 0), hidden ? LV_SYMBOL_EYE_CLOSE : LV_SYMBOL_EYE_OPEN);
}

static void
wifi_open_password_cb(lv_event_t *e)
{
  // An open network without a password: the password field is left empty
  wifi_connect();
}

static void
wifi_page_text(int page)
{
  s_wifi.page = page;
  char title[64];
  if (page == WIFI_PAGE_SSID) {
    strlcpy(title, "Name of the network", sizeof(title));
  }
  else {
    snprintf(title, sizeof(title), "Password for %s", s_wifi.ssid);
  }
  wifi_header(title, wifi_text_back_cb);
  lv_label_set_text(s_wifi.status, page == WIFI_PAGE_SSID ? "For a network that is not in the list"
                                                          : "Touch " LV_SYMBOL_OK " to connect");

  s_wifi.ta = lv_textarea_create(s_wifi.scr);
  lv_textarea_set_one_line(s_wifi.ta, true);
  lv_textarea_set_max_length(s_wifi.ta, page == WIFI_PAGE_SSID ? 32 : 64);
  lv_obj_set_style_text_font(s_wifi.ta, &lv_font_montserrat_14, 0);
  lv_obj_set_size(s_wifi.ta, page == WIFI_PAGE_PASS ? 264 : 312, 34);
  lv_obj_set_pos(s_wifi.ta, 4, 40);
  if (page == WIFI_PAGE_PASS) {
    lv_textarea_set_password_mode(s_wifi.ta, true);
    lv_textarea_set_password_show_time(s_wifi.ta, 1000);
    lv_obj_t *show = lv_button_create(s_wifi.scr);
    lv_obj_set_size(show, 44, 34);
    lv_obj_set_pos(show, 272, 40);
    lv_obj_t *sl = label(show, &lv_font_montserrat_14, 0xFFFFFF, LV_SYMBOL_EYE_OPEN);
    lv_obj_center(sl);
    lv_obj_add_event_cb(show, wifi_show_cb, LV_EVENT_CLICKED, NULL);
  }

  lv_obj_t *kb = lv_keyboard_create(s_wifi.scr);
  lv_obj_set_size(kb, 320, 160);
  lv_obj_align(kb, LV_ALIGN_BOTTOM_MID, 0, 0);
  lv_keyboard_set_textarea(kb, s_wifi.ta);
  lv_obj_add_event_cb(kb, wifi_text_cb, LV_EVENT_READY, NULL);
  lv_obj_add_event_cb(kb, wifi_text_cb, LV_EVENT_CANCEL, NULL);
  lv_obj_add_event_cb(s_wifi.ta, wifi_text_cb, LV_EVENT_READY, NULL); // The Enter key
}

static void
wifi_ap_cb(lv_event_t *e)
{
  int i = (int) (intptr_t) lv_event_get_user_data(e);
  if (i < 0) { // Hidden network
    wifi_page_text(WIFI_PAGE_SSID);
    return;
  }
  strlcpy(s_wifi.ssid, s_wifi.aps[i].ssid, sizeof(s_wifi.ssid));
  s_wifi.secure = s_wifi.aps[i].secure;
  if (s_wifi.secure) {
    wifi_page_text(WIFI_PAGE_PASS);
  }
  else {
    wifi_open_password_cb(e);
  }
}

static void
wifi_forget_cb(lv_event_t *e)
{
  config_forget_wifi();
  net_wifi_set(g_config.wifi_ssid, g_config.wifi_password);
  wifi_page_list(false);
}

static void
wifi_scan_cb(lv_event_t *e)
{
  wifi_page_list(true);
}

static void
wifi_fill_list(void)
{
  lv_obj_clean(s_wifi.list);
  for (int i = 0; i < s_wifi.n_aps; i++) {
    const net_ap_t *ap = &s_wifi.aps[i];
    bool current       = !strcmp(ap->ssid, g_config.wifi_ssid);
    lv_obj_t *btn      = lv_list_add_button(s_wifi.list, current ? LV_SYMBOL_OK : LV_SYMBOL_WIFI, ap->ssid);
    lv_obj_set_style_pad_ver(btn, 8, 0);
    lv_obj_t *info = label(btn, &lv_font_montserrat_12, COLOR_DIM, "");
    lv_label_set_text_fmt(info, "%s%d dBm", ap->secure ? "" : "open, ", ap->rssi);
    lv_obj_add_event_cb(btn, wifi_ap_cb, LV_EVENT_CLICKED, (void *) (intptr_t) i);
  }
  lv_obj_t *hidden = lv_list_add_button(s_wifi.list, LV_SYMBOL_PLUS, "Hidden network...");
  lv_obj_set_style_pad_ver(hidden, 8, 0);
  lv_obj_add_event_cb(hidden, wifi_ap_cb, LV_EVENT_CLICKED, (void *) (intptr_t) -1);
  if (g_config.wifi_saved) {
    lv_obj_t *forget = lv_list_add_button(s_wifi.list, LV_SYMBOL_TRASH, "Forget the saved network");
    lv_obj_set_style_pad_ver(forget, 8, 0);
    lv_obj_add_event_cb(forget, wifi_forget_cb, LV_EVENT_CLICKED, NULL);
  }
}

static void
wifi_list_status(void)
{
  char ip[20];
  net_wifi_ip(ip, sizeof(ip));
  if (s_wifi.scanning) {
    lv_label_set_text(s_wifi.status, "Looking for networks...");
  }
  else if (!s_wifi.n_aps) {
    lv_label_set_text(s_wifi.status, "No networks found. Touch " LV_SYMBOL_REFRESH " to look again");
  }
  else if (!g_config.wifi_ssid[0]) {
    lv_label_set_text(s_wifi.status, "No network set. Touch one to connect");
  }
  else if (ip[0]) {
    lv_label_set_text_fmt(s_wifi.status, "Connected, %s", ip);
  }
  else {
    lv_label_set_text_fmt(s_wifi.status, "Not connected (%s)", g_config.wifi_ssid);
  }
}

static void
wifi_page_list(bool scan)
{
  s_wifi.page = WIFI_PAGE_LIST;
  wifi_header("Wi-Fi setup", wifi_close_cb);

  lv_obj_t *rescan = lv_button_create(s_wifi.scr);
  lv_obj_set_size(rescan, 44, 30);
  lv_obj_set_pos(rescan, 272, 4);
  lv_obj_t *rl = label(rescan, &lv_font_montserrat_14, 0xFFFFFF, LV_SYMBOL_REFRESH);
  lv_obj_center(rl);
  lv_obj_add_event_cb(rescan, wifi_scan_cb, LV_EVENT_CLICKED, NULL);

  s_wifi.list = lv_list_create(s_wifi.scr);
  lv_obj_set_size(s_wifi.list, 320, 240 - 40);
  lv_obj_set_pos(s_wifi.list, 0, 40);
  lv_obj_set_style_bg_color(s_wifi.list, lv_color_hex(COLOR_BG), 0);
  lv_obj_set_style_border_width(s_wifi.list, 0, 0);
  lv_obj_set_style_radius(s_wifi.list, 0, 0);
  lv_obj_set_style_text_font(s_wifi.list, &lv_font_montserrat_14, 0);
  wifi_fill_list();

  if (scan) {
    s_wifi.scanning     = true;
    s_wifi.scan_retries = 0;
    net_scan_start();
  }
  wifi_list_status();
}

static void
wifi_timer_cb(lv_timer_t *t)
{
  switch (s_wifi.page) {
    case WIFI_PAGE_LIST:
      if (s_wifi.scanning) {
        int n;
        net_scan_state_t st = net_scan_poll(s_wifi.aps, WIFI_MAX_APS, &n);
        if ((st == NET_SCAN_FAILED || (st == NET_SCAN_DONE && n == 0)) && s_wifi.scan_retries < 2) {
          s_wifi.scan_retries++; // Often happens while Wi-Fi is busy connecting
          net_scan_start();
        }
        else if (st == NET_SCAN_DONE || st == NET_SCAN_FAILED) {
          s_wifi.scanning = false;
          if (st == NET_SCAN_DONE) {
            s_wifi.n_aps = n;
            wifi_fill_list();
          }
        }
      }
      wifi_list_status();
      break;
    case WIFI_PAGE_CONN:
      wifi_poll_connect();
      break;
    default:
      break;
  }
}

void
ui_show_wifi(void)
{
  lv_obj_t *old = lv_screen_active();
  memset(&s_wifi, 0, sizeof(s_wifi));
  s_wifi.scr = lv_obj_create(NULL);
  lv_obj_set_style_bg_color(s_wifi.scr, lv_color_hex(COLOR_BG), 0);
  lv_obj_remove_flag(s_wifi.scr, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_event_cb(s_wifi.scr, wifi_deleted_cb, LV_EVENT_DELETE, NULL);
  wifi_page_list(true);
  s_wifi.timer = lv_timer_create(wifi_timer_cb, 200, NULL);
  // Keep the main screen, delete anything else (the logo at startup)
  lv_screen_load_anim(s_wifi.scr, LV_SCR_LOAD_ANIM_NONE, 0, 0, old != s_main);
}

///////////////////////////////////////////////////////////////////////////////
// Settings
//
// A list of the settings in config_items[] -> touch one to change it. A
// change is written to config.json on the SD card at once. Alarms are used at once, the others after
// a restart (the Restart button shows when one is needed).

static struct {
  lv_obj_t *scr;
  lv_obj_t *status;
  lv_obj_t *ta;
  int item; // Being changed
} s_set;

static bool s_restart_needed; // A setting was changed that is only used after a restart

static void set_page_list(void);

static void
set_close_cb(lv_event_t *e)
{
  ui_show_main();
}

static void
set_restart_cb(lv_event_t *e)
{
  ESP_LOGI(TAG, "Restart to use the new settings");
  esp_restart();
}

static void
set_header(const char *title, lv_event_cb_t back_cb)
{
  lv_obj_clean(s_set.scr);
  lv_obj_t *back = lv_button_create(s_set.scr);
  lv_obj_set_size(back, 44, 30);
  lv_obj_set_pos(back, 4, 4);
  lv_obj_center(label(back, &lv_font_montserrat_14, 0xFFFFFF, LV_SYMBOL_LEFT));
  lv_obj_add_event_cb(back, back_cb, LV_EVENT_CLICKED, NULL);
  lv_obj_t *t = label(s_set.scr, &lv_font_montserrat_14, COLOR_TEXT, title);
  lv_label_set_long_mode(t, LV_LABEL_LONG_DOT);
  lv_obj_set_width(t, 190);
  lv_obj_set_pos(t, 56, 4);
  s_set.status = label(s_set.scr, &lv_font_montserrat_12, COLOR_DIM, "");
  lv_label_set_long_mode(s_set.status, LV_LABEL_LONG_DOT);
  lv_obj_set_width(s_set.status, 260);
  lv_obj_set_pos(s_set.status, 56, 22);
}

// The value as shown in the list
static void
set_value_text(const config_item_t *it, char *buf, size_t size)
{
  char v[136];
  config_item_text(it, v, sizeof(v));
  if (it->type == CFG_PASSWORD) {
    strlcpy(buf, v[0] ? "********" : "(none)", size);
  }
  else if (!strncmp(it->key, "alarm_", 6) && strcmp(it->key, "alarm_hysteresis_pct") && atof(v) <= 0) {
    strlcpy(buf, "off", size);
  }
  else if (!v[0]) {
    strlcpy(buf, "(none)", size);
  }
  else {
    snprintf(buf, size, "%s%s%s", v, it->unit[0] ? " " : "", it->unit);
  }
}

static void
set_back_cb(lv_event_t *e)
{
  set_page_list();
}

static void
set_done(const char *text)
{
  const config_item_t *it = &config_items[s_set.item];
  const char *why         = config_item_check(it, text);
  if (why) {
    lv_obj_set_style_text_color(s_set.status, lv_color_hex(0xFF6060), 0);
    lv_label_set_text(s_set.status, why);
    return;
  }
  char old[136];
  config_item_text(it, old, sizeof(old));
  bool changed = strcmp(old, text) != 0;
  if (!config_save_item(it, text)) {
    lv_obj_set_style_text_color(s_set.status, lv_color_hex(0xFF6060), 0);
    lv_label_set_text(s_set.status, config_can_save() ? "Could not write config.json" : "No SD card: not saved");
    return;
  }
  if (it->live) {
    energy_use_alarm_settings();
    display_backlight(ui_saved_brightness());
  }
  else if (changed) {
    s_restart_needed = true;
  }
  set_page_list();
}

static void
set_text_cb(lv_event_t *e)
{
  lv_event_code_t code = lv_event_get_code(e);
  if (code == LV_EVENT_CANCEL) {
    set_page_list();
  }
  else if (code == LV_EVENT_READY) {
    set_done(lv_textarea_get_text(s_set.ta));
  }
}

static void
set_show_cb(lv_event_t *e)
{
  lv_obj_t *btn = lv_event_get_target_obj(e);
  bool hidden   = lv_textarea_get_password_mode(s_set.ta);
  lv_textarea_set_password_mode(s_set.ta, !hidden);
  lv_label_set_text(lv_obj_get_child(btn, 0), hidden ? LV_SYMBOL_EYE_CLOSE : LV_SYMBOL_EYE_OPEN);
}

static void
set_choice_cb(lv_event_t *e)
{
  set_done(config_sources[(int) (intptr_t) lv_event_get_user_data(e)]);
}

static void
set_page_edit(int item)
{
  const config_item_t *it = &config_items[item];
  s_set.item              = item;
  char title[64], value[136];
  snprintf(title, sizeof(title), "%s%s%s%s", it->name, it->unit[0] ? " (" : "", it->unit, it->unit[0] ? ")" : "");
  set_header(title, set_back_cb);
  config_item_text(it, value, sizeof(value));

  if (it->type == CFG_CHOICE) {
    lv_label_set_text(s_set.status, "Used after a restart");
    static const char *names[] = { "MQTT", "VSCP multicast", "VSCP UDP", "Websocket ws1", "Websocket ws2" };
    lv_obj_t *list             = lv_list_create(s_set.scr);
    lv_obj_set_size(list, 312, 196);
    lv_obj_set_pos(list, 4, 40);
    for (int i = 0; config_sources[i]; i++) {
      lv_obj_t *b = lv_list_add_button(list, strcmp(value, config_sources[i]) ? NULL : LV_SYMBOL_OK, names[i]);
      lv_obj_add_event_cb(b, set_choice_cb, LV_EVENT_CLICKED, (void *) (intptr_t) i);
    }
    return;
  }

  bool number = it->type == CFG_INT || it->type == CFG_FLOAT;
  if (number) {
    lv_label_set_text_fmt(s_set.status, "%g to %g%s", (double) it->min, (double) it->max,
                          !strncmp(it->key, "alarm_", 6) && strcmp(it->key, "alarm_hysteresis_pct") ? ", 0 = off" : "");
  }
  else {
    lv_label_set_text(s_set.status, it->live ? "Used at once" : "Used after a restart");
  }

  bool pw  = it->type == CFG_PASSWORD;
  s_set.ta = lv_textarea_create(s_set.scr);
  lv_textarea_set_one_line(s_set.ta, true);
  lv_textarea_set_max_length(s_set.ta, number ? 12 : (it->type == CFG_GUID ? 60 : (uint32_t) it->max));
  lv_obj_set_style_text_font(s_set.ta, &lv_font_montserrat_14, 0);
  lv_obj_set_size(s_set.ta, pw ? 264 : 312, 34);
  lv_obj_set_pos(s_set.ta, 4, 40);
  lv_textarea_set_text(s_set.ta, value);
  if (pw) {
    lv_textarea_set_password_mode(s_set.ta, true);
    lv_textarea_set_password_show_time(s_set.ta, 1000);
    lv_obj_t *show = lv_button_create(s_set.scr);
    lv_obj_set_size(show, 44, 34);
    lv_obj_set_pos(show, 272, 40);
    lv_obj_center(label(show, &lv_font_montserrat_14, 0xFFFFFF, LV_SYMBOL_EYE_OPEN));
    lv_obj_add_event_cb(show, set_show_cb, LV_EVENT_CLICKED, NULL);
  }

  lv_obj_t *kb = lv_keyboard_create(s_set.scr);
  lv_obj_set_size(kb, 320, 160);
  lv_obj_align(kb, LV_ALIGN_BOTTOM_MID, 0, 0);
  if (number) {
    lv_keyboard_set_mode(kb, LV_KEYBOARD_MODE_NUMBER);
  }
  lv_keyboard_set_textarea(kb, s_set.ta);
  lv_obj_add_event_cb(kb, set_text_cb, LV_EVENT_READY, NULL);
  lv_obj_add_event_cb(kb, set_text_cb, LV_EVENT_CANCEL, NULL);
  lv_obj_add_event_cb(s_set.ta, set_text_cb, LV_EVENT_READY, NULL); // The Enter key
}

static void
set_item_cb(lv_event_t *e)
{
  set_page_edit((int) (intptr_t) lv_event_get_user_data(e));
}

static void
set_page_list(void)
{
  set_header("Settings", set_close_cb);
  lv_label_set_text(s_set.status, s_restart_needed    ? "Restart to use all changes"
                                  : config_can_save() ? "Saved in config.json on the SD card"
                                                      : "No SD card: settings can't be changed");
  if (s_restart_needed) {
    lv_obj_set_width(s_set.status, 180);
    lv_obj_set_style_text_color(s_set.status, lv_color_hex(0xFFC107), 0);
    lv_obj_t *rb = lv_button_create(s_set.scr);
    lv_obj_set_size(rb, 76, 30);
    lv_obj_set_pos(rb, 240, 4);
    lv_obj_set_style_bg_color(rb, lv_color_hex(0xC77700), 0);
    lv_obj_center(label(rb, &lv_font_montserrat_12, 0xFFFFFF, "Restart"));
    lv_obj_add_event_cb(rb, set_restart_cb, LV_EVENT_CLICKED, NULL);
  }

  lv_obj_t *list = lv_list_create(s_set.scr);
  lv_obj_set_size(list, 312, 196);
  lv_obj_set_pos(list, 4, 40);
  lv_obj_set_style_pad_row(list, 0, 0);
  for (int i = 0; i < config_item_count; i++) {
    const config_item_t *it = &config_items[i];
    if (it->group) {
      lv_obj_t *h = lv_list_add_text(list, it->group);
      lv_obj_set_style_text_font(h, &lv_font_montserrat_12, 0);
    }
    lv_obj_t *b = lv_list_add_button(list, NULL, NULL);
    lv_obj_set_height(b, 30);
    // The button is a flex row: the name takes the free space, the value is one line at the right
    lv_obj_t *n = label(b, &lv_font_montserrat_12, COLOR_TEXT, it->name);
    lv_obj_set_flex_grow(n, 1);
    lv_label_set_long_mode(n, LV_LABEL_LONG_DOT);
    lv_obj_set_height(n, lv_font_get_line_height(&lv_font_montserrat_12));
    char v[64];
    set_value_text(it, v, sizeof(v));
    lv_obj_t *vl = label(b, &lv_font_montserrat_12, COLOR_SERIES, v);
    lv_label_set_long_mode(vl, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(vl, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_size(vl, 132, lv_font_get_line_height(&lv_font_montserrat_12));
    lv_obj_add_event_cb(b, set_item_cb, LV_EVENT_CLICKED, (void *) (intptr_t) i);
  }
  lv_obj_t *h = lv_list_add_text(list, "Wi-Fi: Wi-Fi setup on the Info page. Encryption keys: edit config.json on a computer");
  lv_obj_set_style_text_font(h, &lv_font_montserrat_10, 0);
  lv_label_set_long_mode(h, LV_LABEL_LONG_WRAP);
}

static void
set_deleted_cb(lv_event_t *e)
{
  memset(&s_set, 0, sizeof(s_set));
}

void
ui_show_settings(void)
{
  memset(&s_set, 0, sizeof(s_set));
  s_set.scr = lv_obj_create(NULL);
  lv_obj_set_style_bg_color(s_set.scr, lv_color_hex(COLOR_BG), 0);
  lv_obj_remove_flag(s_set.scr, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_event_cb(s_set.scr, set_deleted_cb, LV_EVENT_DELETE, NULL);
  set_page_list();
  lv_screen_load_anim(s_set.scr, LV_SCR_LOAD_ANIM_NONE, 0, 0, false);
}
