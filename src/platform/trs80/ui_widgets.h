#ifndef TRS80_UI_WIDGETS_H
#define TRS80_UI_WIDGETS_H

#include <stdint.h>

/* Widgets over the con_* console. Selection is marked with '>' (the 4P has no usable reverse
 * video), so no widget depends on attributes; borders and tabs use the block graphics in
 * trs80_glyphs.h. */

/* ---- list ---- */
typedef const char *(*list_item_fn)(uint16_t index, void *ctx);

typedef struct {
  uint8_t row, col, width, height;   /* screen rectangle */
  uint16_t count;                    /* items known */
  uint16_t sel, top;                 /* selected index, first visible index */
  list_item_fn item;
  void *ctx;
  uint8_t inactive;                  /* not the focused pane: the selected row is marked '-' instead of '>' */
} list_t;

enum { LIST_NONE = 0, LIST_MOVED = 1, LIST_EDGE_UP = 2, LIST_EDGE_DOWN = 3 };

void list_draw(const list_t *l);
void list_draw_row(const list_t *l, uint8_t r);      /* row r of the window (0..height-1) */
/* Up/Down move one, SHIFT+Up/Down move height-1 (clamped). Returns LIST_MOVED when the
 * selection changed, LIST_EDGE_UP / LIST_EDGE_DOWN for Up on the first / Down on the last
 * item (the caller may then load the previous / next page), LIST_NONE for any other key. */
int list_key(list_t *l, int key);
/* list_key, then redraws only what moved: the two rows involved, or the whole list when it scrolled. */
int list_key_draw(list_t *l, int key);

/* ---- text field ---- */
/* Edits buf (room for max+1 bytes) at row/col, shown through a `width` window that scrolls to
 * the end. ENTER accepts (returns 1); BREAK returns 0 and leaves buf half-edited, for the caller to discard.
 * Left (Backspace) deletes the last character; SHIFT+Left clears the field. Printable ASCII
 * is inserted at the end. max must be <= 255. */
int field_edit(char *buf, uint8_t max, uint8_t row, uint8_t col, uint8_t width);

/* One line of scratch text, shared with the screens to save memory: the widgets build each row here, and a
 * list item function may return its text in it. */
extern char ui_line[];

/* ---- tabs and messages ---- */
/* Draws the tab names on `row` and a block-graphics rule on row+1, open under the active tab. */
void tabs_draw(uint8_t row, const char *const *names, uint8_t n, uint8_t active);
void msg_draw(uint8_t row, const char *text);

#endif
