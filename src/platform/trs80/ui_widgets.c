#include "ui_widgets.h"
#include "trs80_console.h"
#include "trs80_keys.h"
#include "trs80_glyphs.h"

#include <string.h>

char ui_line[CON_COLS + 1];
#define linebuf ui_line

static void list_scroll(list_t *l)
{
  if (l->sel < l->top)
    l->top = l->sel;
  else if (l->sel >= l->top + l->height)
    l->top = l->sel - l->height + 1;
}

/* One list row as a single padded string: a row costs `width` console calls, not about twice that. */
void list_draw_row(const list_t *l, uint8_t r)
{
  static uint8_t n, len;
  static uint16_t idx;
  static const char *s;

  if (r >= l->height)
    return;
  n = 0;
  idx = l->top + r;
  if (idx < l->count) {
    s = l->item(idx, l->ctx);             /* may be linebuf itself: move it right before writing the mark */
    len = (uint8_t) strlen(s);
    if (len > l->width - 2)
      len = l->width - 2;
    memmove(linebuf + 2, s, len);
    linebuf[0] = (idx == l->sel) ? (l->inactive ? '-' : '>') : ' ';
    linebuf[1] = ' ';
    n = len + 2;
  }
  while (n < l->width)
    linebuf[n++] = ' ';
  linebuf[n] = 0;
  con_put(l->row + r, l->col, linebuf);
}

void list_draw(const list_t *l)
{
  uint8_t r;

  for (r = 0; r < l->height; r++)
    list_draw_row(l, r);
}

int list_key(list_t *l, int key)
{
  static uint16_t page;

  page = l->height - 1;
  if (key == KEY_UP) {
    if (l->sel == 0)
      return LIST_EDGE_UP;
    l->sel--;
  } else if (key == KEY_DOWN) {
    if (l->count == 0 || l->sel + 1 >= l->count)
      return LIST_EDGE_DOWN;
    l->sel++;
  } else if (key == KEY_SUP) {
    if (l->sel == 0)
      return LIST_EDGE_UP;
    l->sel = (l->sel > page) ? l->sel - page : 0;
  } else if (key == KEY_SDOWN) {
    if (l->count == 0 || l->sel + 1 >= l->count)
      return LIST_EDGE_DOWN;
    l->sel = (l->sel + page < l->count) ? l->sel + page : l->count - 1;
  } else {
    return LIST_NONE;
  }
  list_scroll(l);
  return LIST_MOVED;
}

static void field_draw(const char *buf, uint8_t len, uint8_t row, uint8_t col, uint8_t width)
{
  static uint8_t start, n;

  start = (len > width - 1) ? len - (width - 1) : 0;
  n = len - start;
  con_fill(row, col, width, ' ');
  memcpy(linebuf, buf + start, n);
  linebuf[n] = '_';
  linebuf[n + 1] = 0;
  con_put(row, col, linebuf);
}

int field_edit(char *buf, uint8_t max, uint8_t row, uint8_t col, uint8_t width)
{
  static uint8_t len;
  static int key;

  len = (uint8_t) strlen(buf);
  for (;;) {
    field_draw(buf, len, row, col, width);
    con_cursor(row, col + (len > width - 1 ? width - 1 : len));
    key = con_getkey();
    if (key == KEY_ENTER)
      return 1;
    if (key == KEY_BREAK || key < 0)
      return 0;
    if (key == KEY_BKSP) {
      if (len)
        buf[--len] = 0;
    } else if (key == KEY_SLEFT) {
      len = 0;
      buf[0] = 0;
    } else if (key >= 32 && key < 127 && len < max) {
      buf[len++] = (char) key;
      buf[len] = 0;
    }
  }
}

/* The active tab stands between half-block sides, and the rule on row+1 leaves a gap under its name,
 * so the tab opens into the body below it. */
void tabs_draw(uint8_t row, const char *const *names, uint8_t n, uint8_t active)
{
  static uint8_t i, p, gap, gap_end;
  static const char *s;

  p = 1;
  gap = 0;
  gap_end = 0;
  linebuf[0] = ' ';
  for (i = 0; i < n && p < CON_COLS - 16; i++) {
    linebuf[p++] = (i == active) ? GFX_TAB_LEFT : ' ';
    if (i == active)
      gap = p;
    for (s = names[i]; *s; s++)
      linebuf[p++] = *s;
    if (i == active)
      gap_end = p;
    linebuf[p++] = (i == active) ? GFX_TAB_RIGHT : ' ';
    linebuf[p++] = ' ';
  }
  while (p < CON_COLS)
    linebuf[p++] = ' ';
  linebuf[p] = 0;
  con_put(row, 0, linebuf);

  for (p = 0; p < CON_COLS; p++)
    linebuf[p] = (p >= gap && p < gap_end) ? ' ' : GFX_RULE_TOP;
  con_put(row + 1, 0, linebuf);
}

void msg_draw(uint8_t row, const char *text)
{
  con_fill(row, 0, CON_COLS, ' ');
  con_put(row, 1, text);
}

int list_key_draw(list_t *l, int key)
{
  static uint16_t old_sel, old_top;
  static int r;

  old_sel = l->sel;
  old_top = l->top;
  r = list_key(l, key);
  if (r != LIST_MOVED)
    return r;
  if (l->top != old_top) {
    list_draw(l);
  } else {
    list_draw_row(l, (uint8_t) (old_sel - l->top));
    list_draw_row(l, (uint8_t) (l->sel - l->top));
  }
  return r;
}
