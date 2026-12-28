/*
 * Intuition front end for config-nio.  Uses only the V33 (Kickstart 1.3)
 * gadget, menu and requester structures; DrawInfo pens and new-look props
 * are used when running on V36+ and the build is not the WB1.3 profile.
 * All state changes go through amiga_ctl, which the SCRIPT= driver shares.
 */
#include "amiga_gui.h"
#include "amiga_fmt.h"
#include "amiga_drives.h"
#include "amiga_format.h"
#include "amiga_glyph.h"
#include "amiga_exec.h"
#include "amiga_help.h"
#include "amiga_launch.h"
#include "amiga_input.h"
#include "amiga_layout.h"
#include "amiga_logo.h"
#include "amiga_net.h"
#include "amiga_rate.h"
#include "amiga_script.h"
#include "amiga_splash.h"
#include "amiga_theme.h"

#include <exec/memory.h>
#include <exec/types.h>
#include <graphics/gfxbase.h>
#include <graphics/rastport.h>
#include <graphics/text.h>
#include <intuition/intuition.h>
#include <intuition/intuitionbase.h>
#include <intuition/screens.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <proto/wb.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern struct IntuitionBase *IntuitionBase;
struct Library *WorkbenchBase;

#define FONT_W 8
#define FONT_H 8
#define ROW_TEXT_MAX 128

enum {
  GID_TAB0 = 0,
  GID_LIST = GID_TAB0 + AMIGA_TAB_COUNT,
  GID_PROP,
  GID_EDIT,
  GID_SLOT,
  GID_RO,
  GID_BTN0
};
#define GID_COUNT (GID_BTN0 + AMIGA_BUTTON_COUNT)

enum {
  ACT_NONE = 0,
  ACT_HOST_BROWSE,
  ACT_HOST_ADD,
  ACT_HOST_REPLACE,
  ACT_HOST_REMOVE,
  ACT_HOST_UP,
  ACT_HOST_DOWN,
  ACT_BROWSE_OPEN,
  ACT_BROWSE_PARENT,
  ACT_BROWSE_REFRESH,
  ACT_BROWSE_MOUNT,
  ACT_BROWSE_ADD,
  ACT_BROWSE_COPY,    /* the button reads Paste while a copy is pending */
  ACT_BROWSE_PASTE,
  ACT_ADD_COMMIT,
  ACT_ADD_CANCEL,
  ACT_SLOT_SET,
  ACT_SLOT_CLEAR,
  ACT_SLOT_MOUNT,
  ACT_DRIVE_EJECT,
  ACT_DRIVE_REMOUNT,
  ACT_DRIVE_LAUNCH,
  ACT_MOUNT_COMMIT,
  ACT_MOUNT_CANCEL,
  ACT_HELP_CONTENTS,
  ACT_HELP_PREV,
  ACT_HELP_NEXT,
  ACT_HELP_CLOSE
};

typedef struct {
  const char *label;
  uint8_t action;
} gui_button_t;

/* The mount picker and help have no page button. */
static const char *const tab_labels[AMIGA_TAB_COUNT] = {
  "Hosts", "Browse", "Catalogue", "Drives"
};
static const uint8_t tab_pages[AMIGA_TAB_COUNT] = {
  AMIGA_PAGE_HOSTS, AMIGA_PAGE_BROWSE, AMIGA_PAGE_CATALOGUE, AMIGA_PAGE_DRIVES
};

static const gui_button_t page_buttons[AMIGA_PAGE_COUNT][AMIGA_BUTTON_COUNT] = {
  { { "Browse", ACT_HOST_BROWSE }, { "Add", ACT_HOST_ADD },
    { "Replace", ACT_HOST_REPLACE }, { "Remove", ACT_HOST_REMOVE },
    { "Move Up", ACT_HOST_UP }, { "Move Down", ACT_HOST_DOWN } },
  { { "Open", ACT_BROWSE_OPEN }, { "Parent", ACT_BROWSE_PARENT },
    { "Refresh", ACT_BROWSE_REFRESH }, { "Mount...", ACT_BROWSE_MOUNT },
    { "Catalogue", ACT_BROWSE_ADD }, { "Copy", ACT_BROWSE_COPY } },
  { { "Mount...", ACT_SLOT_MOUNT }, { "Set", ACT_SLOT_SET },
    { "Clear", ACT_SLOT_CLEAR }, { NULL, ACT_NONE }, { NULL, ACT_NONE },
    { NULL, ACT_NONE } },
  { { "Eject", ACT_DRIVE_EJECT }, { "Remount", ACT_DRIVE_REMOUNT },
    { "Launch...", ACT_DRIVE_LAUNCH }, { NULL, ACT_NONE }, { NULL, ACT_NONE },
    { NULL, ACT_NONE } },
  { { "Mount", ACT_MOUNT_COMMIT }, { NULL, ACT_NONE },
    { NULL, ACT_NONE }, { NULL, ACT_NONE }, { NULL, ACT_NONE },
    { "Cancel", ACT_MOUNT_CANCEL } },
  { { "Contents", ACT_HELP_CONTENTS }, { "Previous", ACT_HELP_PREV },
    { "Next", ACT_HELP_NEXT }, { NULL, ACT_NONE }, { NULL, ACT_NONE },
    { "Close", ACT_HELP_CLOSE } },
  { { "Add", ACT_ADD_COMMIT }, { NULL, ACT_NONE },
    { NULL, ACT_NONE }, { NULL, ACT_NONE }, { NULL, ACT_NONE },
    { "Cancel", ACT_ADD_CANCEL } },
};

/* RKM wait pointer image; sprite data must live in chip RAM. */
static const UWORD busy_image[] = {
  0x0000, 0x0000,
  0x0400, 0x07C0, 0x0000, 0x07C0, 0x0100, 0x0380, 0x0000, 0x07E0,
  0x07C0, 0x1FF8, 0x1FF0, 0x3FEC, 0x3FF8, 0x7FDE, 0x3FF8, 0x7FBE,
  0x7FFC, 0xFF7F, 0x7EFC, 0xFFFF, 0x7FFC, 0xFFFF, 0x3FF8, 0x7FFE,
  0x3FF8, 0x7FFE, 0x1FF0, 0x3FFC, 0x07C0, 0x1FF8, 0x0000, 0x07E0,
  0x0000, 0x0000
};

static struct TextAttr topaz8 = { (STRPTR) "topaz.font", 8, 0, 0 };

static struct Window *win;
static struct TextFont *font;
static amiga_layout_t layout;
static amiga_theme_t theme;
static amiga_ctl_t *gctl;
static uint8_t new_look;

static struct Gadget gad[GID_COUNT];
static uint8_t attached[GID_COUNT];
static struct StringInfo edit_si;
static struct StringInfo slot_si;
static struct PropInfo prop_pi;
static struct Image prop_knob;
static UBYTE edit_buf[CONFIG_NIO_URI_MAX + 1];
static UBYTE edit_undo[CONFIG_NIO_URI_MAX + 1];
static UBYTE slot_buf[4];
static UBYTE slot_undo[4];
static uint8_t prop_active;

static UWORD *busy_sprite;
/* Chip-RAM copies of the logo masks; BltTemplate reads them by blitter. */
static UWORD *logo_chip;
/* Chip-RAM glyph strips (outline, fill); NULL means plain text rows. */
static UWORD *glyph_chip;
/* Chip-RAM strips (line, body, paper) of the large drive-tile icons. */
static UWORD *tile_chip;
/* Drive tiles replace the Drives page list when the window has room. */
static amiga_tiles_t tiles;
static uint8_t tiles_ok;
/* Drive tile showing an action in progress (-1 none) and what it is doing. */
static int8_t pending_tile = -1;
static const char *pending_text = "";
static void gui_paint_status(void);
static void cfg_draw_bars(WORD x, WORD top, uint8_t level, int selected);

static int tiles_on(void)
{
  /* The mount picker chooses a drive, so it shows the same tiles. */
  return tiles_ok && gctl &&
         (gctl->page == AMIGA_PAGE_DRIVES || gctl->page == AMIGA_PAGE_MOUNT);
}
#define LOGO_MASK_BYTES (sizeof(amiga_logo_emblem))
static struct Requester block_req;
static uint8_t busy_depth;

/* While a copy runs the only page button is Cancel. */
static uint8_t copying;
static uint8_t copy_cancelled;

static ULONG last_secs;
static ULONG last_micros;
static uint16_t last_index = AMIGA_LIST_NONE;

/* Wrapped lines of the help topic being shown. */
#define HELP_LINES_MAX 400
static amiga_help_line_t help_lines[HELP_LINES_MAX];

static char row_text[ROW_TEXT_MAX + 1];
static char tmp_text[CONFIG_NIO_URI_MAX + ROW_TEXT_MAX + 32];
/* Change rate...'s requester texts are built in tmp_text. */
typedef char rate_ask_fits_tmp_text[sizeof(tmp_text) >= AMIGA_RATE_ASK_MAX ? 1 : -1];
static char uri_text[CONFIG_NIO_URI_MAX + 1];
/* ---- Menus ------------------------------------------------------------ */

enum { MENU_PROJECT, MENU_EDIT, MENU_SETTINGS, MENU_HELP, MENU_COUNT };
enum { EDIT_COPY, EDIT_PASTE, EDIT_FORGET, EDIT_COUNT };

static struct IntuiText menu_text[7 + EDIT_COUNT + AMIGA_HELP_TOPICS];
static struct MenuItem project_items[2];
static struct MenuItem edit_items[EDIT_COUNT];
static struct MenuItem settings_items[5];
static struct MenuItem help_items[AMIGA_HELP_TOPICS];
static struct Menu menus[MENU_COUNT];
static const char *const project_labels[2] = { "About...", "Quit" };
static const char project_keys[2] = { '?', 'Q' };
static const char *const edit_labels[EDIT_COUNT] = {
  "Copy File", "Paste File", "Forget Copy"
};
static const char edit_keys[EDIT_COUNT] = { 'C', 'P', 0 };
static const char *const settings_labels[5] = {
  "Dates YY-MM-DD", "Dates YY-DD-MM", "Sizes Full", "Sizes Compact",
  "Configure"
};
#define SETTINGS_CONFIGURE 4   /* opens the Configuration window */
static uint8_t menus_attached;

/* ---- Small drawing helpers ------------------------------------------- */

static void fill(const amiga_rect_t *r, uint8_t pen)
{
  if (r->width <= 0 || r->height <= 0)
    return;
  SetAPen(win->RPort, pen);
  RectFill(win->RPort, r->left, r->top, (WORD) (r->left + r->width - 1),
           (WORD) (r->top + r->height - 1));
}

/* 2.0 hires style: double left edge, single top edge. */
static void bevel(const amiga_rect_t *r, int recessed)
{
  struct RastPort *rp = win->RPort;
  WORD x0 = r->left;
  WORD y0 = r->top;
  WORD x1 = (WORD) (r->left + r->width - 1);
  WORD y1 = (WORD) (r->top + r->height - 1);

  SetAPen(rp, recessed ? theme.shadow : theme.shine);
  Move(rp, x0, y1);
  Draw(rp, x0, y0);
  Draw(rp, (WORD) (x1 - 1), y0);
  Move(rp, (WORD) (x0 + 1), (WORD) (y1 - 1));
  Draw(rp, (WORD) (x0 + 1), (WORD) (y0 + 1));
  SetAPen(rp, recessed ? theme.shine : theme.shadow);
  Move(rp, x1, y0);
  Draw(rp, x1, y1);
  Draw(rp, (WORD) (x0 + 1), y1);
  Move(rp, (WORD) (x1 - 1), (WORD) (y0 + 1));
  Draw(rp, (WORD) (x1 - 1), (WORD) (y1 - 1));
}

static void text_at(WORD x, WORD top, const char *s, WORD len, uint8_t pen)
{
  struct RastPort *rp = win->RPort;

  SetAPen(rp, pen);
  SetDrMd(rp, JAM1);
  Move(rp, x, (WORD) (top + rp->TxBaseline));
  Text(rp, (CONST_STRPTR) s, len);
}

static void text_centred(const amiga_rect_t *r, const char *s, uint8_t pen)
{
  WORD len = (WORD) strlen(s);
  WORD w = TextLength(win->RPort, (CONST_STRPTR) s, len);

  text_at((WORD) (r->left + (r->width - w) / 2),
          (WORD) (r->top + (r->height - FONT_H) / 2), s, len, pen);
}

/* Copies `s` into row_text padded or clipped to exactly `cols` characters. */
static const char *padded(const char *s, uint8_t cols)
{
  uint8_t i;

  for (i = 0; i < cols && i < ROW_TEXT_MAX && s[i]; i++)
    row_text[i] = s[i];
  for (; i < cols && i < ROW_TEXT_MAX; i++)
    row_text[i] = ' ';
  row_text[i] = 0;
  return row_text;
}

/* ---- Requesters -------------------------------------------------------- */

static void make_itext(struct IntuiText *t, WORD left, WORD top,
                       const char *s, struct IntuiText *next)
{
  t->FrontPen = 0;
  t->BackPen = 1;
  t->DrawMode = JAM1;
  t->LeftEdge = left;
  t->TopEdge = top;
  t->ITextFont = &topaz8;
  t->IText = (UBYTE *) s;
  t->NextText = next;
}

#define REQ_LINES 8
#define REQ_COLS 50

static int requester(struct Window *w, const char *message, const char *yes,
                     const char *no)
{
  static char lines[REQ_LINES][REQ_COLS + 1];
  struct IntuiText body[REQ_LINES];
  struct IntuiText pos;
  struct IntuiText neg;
  int n;
  int i;
  int longest = 0;

  n = amiga_wrap_text(&lines[0][0], REQ_COLS + 1, REQ_LINES, REQ_COLS,
                      message);
  for (i = 0; i < n; i++) {
    int len = (int) strlen(lines[i]);

    if (len > longest)
      longest = len;
    make_itext(&body[i], 8, (WORD) (4 + i * 10), lines[i],
               i + 1 < n ? &body[i + 1] : NULL);
  }
  make_itext(&pos, 6, 3, yes ? yes : "", NULL);
  make_itext(&neg, 6, 3, no, NULL);
  return (int) AutoRequest(w, n ? &body[0] : NULL, yes ? &pos : NULL, &neg,
                           0, 0, (WORD) (longest * FONT_W + 32 > 320
                                         ? longest * FONT_W + 32 : 320),
                           (WORD) (50 + 10 * n));
}

void amiga_gui_fatal(const char *message)
{
  /* The message must not be hidden behind, or wait on, the splash. */
  amiga_splash_close();
  if (!IntuitionBase) {
    puts(message);
    return;
  }
  (void) requester(win, message, NULL, "OK");
}

static int confirm(const char *message)
{
  return requester(win, message, "Yes", "No");
}

static void about(void)
{
  (void) requester(win, "FujiNet Config\nHosts, catalogue and drives\n"
                   "for FujiNet NIO on the Amiga", NULL, "OK");
}

/* ---- Busy state ---------------------------------------------------------- */

static void busy_begin(void)
{
  if (busy_depth++ != 0)
    return;
  InitRequester(&block_req);
  (void) Request(&block_req, win);
  if (busy_sprite)
    SetPointer(win, busy_sprite, 16, 16, -6, 0);
}

static void busy_end(void)
{
  if (busy_depth == 0 || --busy_depth != 0)
    return;
  ClearPointer(win);
  EndRequest(&block_req, win);
}

/* ---- Gadgets ------------------------------------------------------------ */

static void make_gadget(uint8_t id, amiga_rect_t r, UWORD flags,
                        UWORD activation, UWORD type)
{
  struct Gadget *g = &gad[id];

  memset(g, 0, sizeof(*g));
  g->LeftEdge = r.left;
  g->TopEdge = r.top;
  g->Width = r.width;
  g->Height = r.height;
  g->Flags = flags;
  g->Activation = activation;
  g->GadgetType = type;
  g->GadgetID = id;
}

static void gui_make_gadgets(void)
{
  uint8_t i;

  for (i = 0; i < AMIGA_TAB_COUNT; i++)
    make_gadget((uint8_t) (GID_TAB0 + i), layout.tab[i], GADGHCOMP,
                RELVERIFY, BOOLGADGET);
  for (i = 0; i < AMIGA_BUTTON_COUNT; i++)
    make_gadget((uint8_t) (GID_BTN0 + i), layout.button[i], GADGHCOMP,
                RELVERIFY, BOOLGADGET);
  make_gadget(GID_LIST, amiga_rect_inset(layout.list, 2, 2), GADGHNONE,
              GADGIMMEDIATE, BOOLGADGET);

  memset(&prop_pi, 0, sizeof(prop_pi));
  prop_pi.Flags = (UWORD) (AUTOKNOB | FREEVERT | (new_look ? PROPNEWLOOK : 0));
  prop_pi.HorizBody = MAXBODY;
  prop_pi.VertBody = MAXBODY;
  make_gadget(GID_PROP, layout.scroller, GADGHNONE,
              GADGIMMEDIATE | RELVERIFY | FOLLOWMOUSE, PROPGADGET);
  gad[GID_PROP].GadgetRender = (APTR) &prop_knob;
  gad[GID_PROP].SpecialInfo = (APTR) &prop_pi;

  memset(&edit_si, 0, sizeof(edit_si));
  edit_si.Buffer = edit_buf;
  edit_si.UndoBuffer = edit_undo;
  edit_si.MaxChars = sizeof(edit_buf);
  make_gadget(GID_EDIT, amiga_rect_inset(layout.edit, 4, 3), GADGHCOMP,
              RELVERIFY, STRGADGET);
  gad[GID_EDIT].SpecialInfo = (APTR) &edit_si;

  memset(&slot_si, 0, sizeof(slot_si));
  slot_si.Buffer = slot_buf;
  slot_si.UndoBuffer = slot_undo;
  slot_si.MaxChars = sizeof(slot_buf);
  strcpy((char *) slot_buf, "0");
  make_gadget(GID_SLOT, amiga_rect_inset(layout.slot, 4, 3), GADGHCOMP,
              RELVERIFY | LONGINT, STRGADGET);
  gad[GID_SLOT].SpecialInfo = (APTR) &slot_si;

  make_gadget(GID_RO, layout.ro, GADGHNONE, TOGGLESELECT | RELVERIFY,
              BOOLGADGET);
  gad[GID_RO].Flags |= SELECTED;   /* mounting defaults to read-only */
}

static void attach(uint8_t id)
{
  if (attached[id])
    return;
  (void) AddGadget(win, &gad[id], (UWORD) ~0);
  attached[id] = 1;
}

static void detach(uint8_t id)
{
  if (!attached[id])
    return;
  (void) RemoveGadget(win, &gad[id]);
  attached[id] = 0;
}

static int page_has(uint8_t id)
{
  /* Help replaces the page buttons with a heading, so no page looks
   * selected while it is showing. */
  if (id < GID_TAB0 + AMIGA_TAB_COUNT)
    return gctl->page != AMIGA_PAGE_HELP;
  switch (id) {
  case GID_PROP:
    return !tiles_on();
  case GID_EDIT:
    return gctl->page == AMIGA_PAGE_HOSTS ||
           gctl->page == AMIGA_PAGE_CATALOGUE;
  case GID_SLOT:
    return gctl->page == AMIGA_PAGE_CATALOGUE;
  case GID_RO:
    return gctl->page == AMIGA_PAGE_CATALOGUE ||
           gctl->page == AMIGA_PAGE_MOUNT || gctl->page == AMIGA_PAGE_ADD;
  default:
    return 1;
  }
}

/* Attaches exactly the gadgets the current page shows. */
static void gui_sync_gadgets(void)
{
  uint8_t id;

  /* With tiles the list gadget also covers the scroller's strip, so a
   * click anywhere in the tile panel reaches a tile. */
  detach(GID_LIST);
  gad[GID_LIST].Width = (WORD) (layout.list.width - 4 +
                                (tiles_on() ? layout.scroller.width : 0));
  for (id = 0; id < GID_COUNT; id++) {
    if (page_has(id))
      attach(id);
    else
      detach(id);
  }
}

static void set_string(uint8_t id, const char *text)
{
  struct StringInfo *si = (struct StringInfo *) gad[id].SpecialInfo;
  UWORD pos = 0;
  int was_attached = attached[id];

  if (was_attached)
    pos = RemoveGadget(win, &gad[id]);
  strncpy((char *) si->Buffer, text, (size_t) si->MaxChars - 1);
  si->Buffer[si->MaxChars - 1] = 0;
  si->BufferPos = 0;
  si->DispPos = 0;
  if (id == GID_SLOT)
    si->LongInt = atol(text);
  if (was_attached) {
    (void) AddGadget(win, &gad[id], pos);
    RefreshGList(&gad[id], win, NULL, 1);
  }
}

static void set_ro(int readonly)
{
  UWORD pos = 0;
  int was_attached = attached[GID_RO];

  if (was_attached)
    pos = RemoveGadget(win, &gad[GID_RO]);
  if (readonly)
    gad[GID_RO].Flags |= SELECTED;
  else
    gad[GID_RO].Flags &= (UWORD) ~SELECTED;
  if (was_attached)
    (void) AddGadget(win, &gad[GID_RO], pos);
}

static int read_slot(uint8_t *slot)
{
  char *end;
  long v = strtol((const char *) slot_buf, &end, 10);

  if (!slot_buf[0] || *end || v < 0 || v > 255) {
    config_nio_set_status(gctl->state, "Slot must be 0-255");
    return 0;
  }
  *slot = (uint8_t) v;
  return 1;
}

static int read_ro(void)
{
  return (gad[GID_RO].Flags & SELECTED) != 0;
}

/* ---- Painting ---------------------------------------------------------- */

static amiga_list_t *page_list(void)
{
  switch (gctl->page) {
  case AMIGA_PAGE_BROWSE:
    return &gctl->entries;
  case AMIGA_PAGE_ADD:
    return &gctl->slots;
  case AMIGA_PAGE_CATALOGUE:
    return &gctl->catalogue;
  case AMIGA_PAGE_DRIVES:
  case AMIGA_PAGE_MOUNT:
    return &gctl->drives;
  case AMIGA_PAGE_HELP:
    return &gctl->help;
  default:
    return &gctl->hosts;
  }
}

static amiga_rect_t list_interior(void)
{
  return amiga_rect_inset(layout.list, 2, 2);
}

static uint8_t list_cols(void)
{
  amiga_rect_t in = list_interior();
  int cols = (in.width - 4) / FONT_W;

  return (uint8_t) (cols > ROW_TEXT_MAX ? ROW_TEXT_MAX : cols);
}

static void row_string(uint16_t idx, uint8_t cols)
{
  config_nio_state_t *s = gctl->state;
  char size_buf[AMIGA_SIZE_TEXT_MAX];
  char date_buf[AMIGA_DATE_TEXT_MAX];
  const char *uri;

  switch (gctl->page) {
  case AMIGA_PAGE_HELP:
    if (gctl->help_topic == AMIGA_HELP_CONTENTS) {
      amiga_sprintf(tmp_text, "  %s", amiga_help_title((uint8_t) (idx + 1)));
    } else {
      const amiga_help_line_t *hl = &help_lines[idx];

      memset(tmp_text, ' ', hl->indent);
      memcpy(tmp_text + hl->indent,
             amiga_help_text(gctl->help_topic) + hl->start, hl->len);
      tmp_text[hl->indent + hl->len] = 0;
    }
    break;
  case AMIGA_PAGE_HOSTS:
    amiga_clip_head(uri_text, sizeof(uri_text), s->hosts[idx],
                    (uint8_t) (cols - 3));
    amiga_sprintf(tmp_text, "%2u %s", (unsigned) idx, uri_text);
    break;
  case AMIGA_PAGE_ADD: {
    int c = amiga_ctl_catalogue_index(gctl, (uint8_t) idx);

    if (c < 0) {
      amiga_sprintf(tmp_text, "%4u      (empty)", (unsigned) idx);
    } else {
      amiga_clip_tail(uri_text, sizeof(uri_text), gctl->cat_uri[c],
                      (uint8_t) (cols - 10));
      amiga_sprintf(tmp_text, "%4u %s   %s", (unsigned) idx,
                    gctl->cat_ro[c] ? "RO" : "RW", uri_text);
    }
    break;
  }
  case AMIGA_PAGE_BROWSE: {
    config_nio_entry_t *e = amiga_ctl_browse_row_entry(gctl, idx);
    uint8_t name_w = (uint8_t) (cols > 26 ? cols - 26 : 1);
    int parent = amiga_ctl_browse_row_is_parent(gctl, idx);
    int dir = parent || (e && (e->is_dir & CONFIG_NIO_ENTRY_FLAG_DIR));

    /* A failed window lookup is not the parent row. */
    const char *name = e ? e->name : (parent ? ".." : "(unavailable)");
    amiga_clip_head(uri_text, sizeof(uri_text), name, name_w);
    if (!e && !parent)
      size_buf[0] = 0;
    else if (dir)
      strcpy(size_buf, "Drawer");
    else
      amiga_format_size(size_buf, e->size, s->prefs.size_format);
    if (e)
      (void) amiga_format_date(date_buf, e->mtime, s->prefs.date_format);
    else
      date_buf[0] = 0;
    strcpy(tmp_text, padded(uri_text, name_w));
    amiga_sprintf(tmp_text + strlen(tmp_text), " %13s %8s", size_buf, date_buf);
    break;
  }
  case AMIGA_PAGE_CATALOGUE:
    /* The address's tail holds the file name, so keep that end. */
    amiga_clip_tail(uri_text, sizeof(uri_text), gctl->cat_uri[idx],
                    (uint8_t) (cols - 10));
    amiga_sprintf(tmp_text, "%4u %s   %s", (unsigned) gctl->cat_slot[idx],
                  gctl->cat_ro[idx] ? "RO" : "RW", uri_text);
    break;
  default: {
    config_nio_mapping_t m;
    const char *label = amiga_drive_label((uint8_t) idx, gctl->kick13);
    char note[16];

    /* The mount picker says which drives are fixed to a media type and
     * which of those cannot take the image being mounted. */
    note[0] = 0;
    if (gctl->page == AMIGA_PAGE_MOUNT)
      amiga_ctl_drive_note(gctl, (uint8_t) idx, note, sizeof(note));

    if (config_nio_mapping_get(s, (uint8_t) idx, &m) && m.valid) {
      const config_nio_slot_t *ds = amiga_ctl_drive_slot(gctl, (uint8_t) idx);
      int saved = amiga_ctl_drive_state(gctl, (uint8_t) idx) ==
                  AMIGA_DRIVE_SAVED;
      const char *name;

      uri = !ds ? "?" : (ds->enabled ? ds->uri : "");
      name = strrchr(uri, '/');
      name = name && name[1] ? name + 1 : uri;
      amiga_clip_head(uri_text, sizeof(uri_text), name,
                      (uint8_t) (cols - (saved ? 32 : 17) -
                                 (note[0] ? 17 : 0)));
      amiga_sprintf(tmp_text, "%-5s %s %6u  %s%s%s%s", label,
                    m.readonly ? "RO" : "RW", (unsigned) m.slot, uri_text,
                    saved ? "  (not mounted)" : "", note[0] ? "  " : "",
                    note);
    } else {
      amiga_sprintf(tmp_text, "%-5s (empty)%s%s", label,
                    note[0] ? "  " : "", note);
    }
    break;
  }
  }
}

static void update_prop(void)
{
  uint16_t pot;
  uint16_t body;

  if (!attached[GID_PROP])
    return;
  amiga_list_prop(page_list(), &pot, &body);
  NewModifyProp(&gad[GID_PROP], win, NULL, prop_pi.Flags, 0, pot, MAXBODY,
                body, 1);
}

/* Pages whose rows lead with a 16x8 glyph; the text starts three columns in
 * (two for the glyph, one clear). */
#define GLYPH_COLS 3

static int page_has_glyphs(void)
{
  if (!glyph_chip)
    return 0;
  switch (gctl->page) {
  case AMIGA_PAGE_BROWSE:
  case AMIGA_PAGE_ADD:
  case AMIGA_PAGE_CATALOGUE:
  case AMIGA_PAGE_DRIVES:
  case AMIGA_PAGE_MOUNT:
    return 1;
  default:
    return 0;
  }
}

static int row_glyph(uint16_t idx)
{
  switch (gctl->page) {
  case AMIGA_PAGE_BROWSE: {
    config_nio_entry_t *e = amiga_ctl_browse_row_entry(gctl, idx);

    if (amiga_ctl_browse_row_is_parent(gctl, idx))
      return AMIGA_GLYPH_UP;
    if (e && (e->is_dir & CONFIG_NIO_ENTRY_FLAG_DIR))
      return AMIGA_GLYPH_DRAWER;
    return e ? amiga_glyph_for_name(e->name) : AMIGA_GLYPH_FILE;
  }
  case AMIGA_PAGE_ADD: {
    int c = amiga_ctl_catalogue_index(gctl, (uint8_t) idx);

    return c < 0 ? AMIGA_GLYPH_FLOPPY : amiga_glyph_for_name(gctl->cat_uri[c]);
  }
  case AMIGA_PAGE_CATALOGUE:
    return amiga_glyph_for_name(gctl->cat_uri[idx]);
  default:
    switch (amiga_ctl_drive_state(gctl, (uint8_t) idx)) {
    case AMIGA_DRIVE_MOUNTED: return AMIGA_GLYPH_FLOPPY_FULL;
    case AMIGA_DRIVE_SAVED: return AMIGA_GLYPH_FLOPPY_SAVED;
    default: return AMIGA_GLYPH_FLOPPY;
    }
  }
}

/* Outline in the text pen over a fill-pen body.  On a selected row the
 * background is the fill pen, so the body switches to the shine pen. */
static void paint_glyph(WORD x, WORD y, uint8_t g, int selected)
{
  struct RastPort *rp = win->RPort;
  UWORD *line = glyph_chip;
  UWORD *body = (UWORD *) ((UBYTE *) glyph_chip + AMIGA_GLYPH_STRIP_BYTES);
  /* One word per glyph per row, so each glyph is word aligned. */
  SetDrMd(rp, JAM1);
  SetAPen(rp, selected ? theme.shine : theme.fill);
  BltTemplate((PLANEPTR) (body + g), 0, AMIGA_GLYPH_WORDS * 2, rp, x, y,
              AMIGA_GLYPH_W, AMIGA_GLYPH_H);
  SetAPen(rp, selected ? theme.filltext : theme.text);
  BltTemplate((PLANEPTR) (line + g), 0, AMIGA_GLYPH_WORDS * 2, rp, x, y,
              AMIGA_GLYPH_W, AMIGA_GLYPH_H);
}

/* ---- Drive tiles ---------------------------------------------------- */

static void paint_icon(WORD x, WORD y, uint8_t icon, int selected)
{
  struct RastPort *rp = win->RPort;
  UWORD *line = tile_chip;
  UWORD *body = (UWORD *) ((UBYTE *) tile_chip + AMIGA_ICON_STRIP_BYTES);
  UWORD *paper = (UWORD *) ((UBYTE *) tile_chip + 2 * AMIGA_ICON_STRIP_BYTES);
  WORD word = (WORD) (icon * 2);

  /* A selected tile is filled, so its body falls back to the background
   * pen; the label paper is always the shine pen. */
  SetDrMd(rp, JAM1);
  SetAPen(rp, selected ? theme.background : theme.fill);
  BltTemplate((PLANEPTR) (body + word), 0, AMIGA_ICON_WORDS * 2, rp, x, y,
              AMIGA_ICON_W, AMIGA_ICON_H);
  SetAPen(rp, theme.shine);
  BltTemplate((PLANEPTR) (paper + word), 0, AMIGA_ICON_WORDS * 2, rp, x, y,
              AMIGA_ICON_W, AMIGA_ICON_H);
  SetAPen(rp, selected ? theme.filltext : theme.text);
  BltTemplate((PLANEPTR) (line + word), 0, AMIGA_ICON_WORDS * 2, rp, x, y,
              AMIGA_ICON_W, AMIGA_ICON_H);
}

/* A quieter text pen: the light shine pen on 2.0+, the shadow pen on 1.3,
 * where shine and text are both white. */
static uint8_t dim_pen(void)
{
  return theme.shine != theme.text ? theme.shine : theme.shadow;
}

static void tile_text(WORD x, WORD y, const char *s, uint8_t cols, uint8_t pen)
{
  amiga_clip_head(uri_text, sizeof(uri_text), s, cols);
  text_at(x, y, uri_text, (WORD) strlen(uri_text), pen);
}

static void paint_tile(uint8_t idx)
{
  const amiga_rect_t *r = &tiles.tile[idx];
  amiga_rect_t in = amiga_rect_inset(*r, 2, 2);
  config_nio_state_t *s = gctl->state;
  config_nio_mapping_t m;
  uint8_t state = amiga_ctl_drive_state(gctl, idx);
  int selected = idx == gctl->drives.selected;
  int empty = state == AMIGA_DRIVE_EMPTY;
  int saved = state == AMIGA_DRIVE_SAVED;
  int picker = gctl->page == AMIGA_PAGE_MOUNT;
  /* In the mount picker a drive that cannot take the image is quieter. */
  int unfit = picker && amiga_ctl_drive_fit(gctl, idx) != AMIGA_FIT_OK;
  uint8_t pen = selected ? theme.filltext : (unfit ? dim_pen() : theme.text);
  uint8_t cols = (uint8_t) ((r->width - 12) / FONT_W);
  char note[16];
  const char *name = "";
  char mode[24];
  char label[8];
  WORD x = (WORD) (r->left + 6);
  WORD y = (WORD) (r->top + 4);

  mode[0] = 0;
  if (!empty && config_nio_mapping_get(s, idx, &m) && m.valid) {
    const config_nio_slot_t *ds = amiga_ctl_drive_slot(gctl, idx);
    const char *uri = !ds ? "?" : (ds->enabled ? ds->uri : "");

    name = strrchr(uri, '/');
    name = name && name[1] ? name + 1 : uri;
    if (state == AMIGA_DRIVE_SAVED)
      strcpy(mode, "not mounted");
    else
      amiga_sprintf(mode, "%s slot %u", m.readonly ? "RO" : "RW",
                    (unsigned) m.slot);
  }
  strcpy(label, amiga_drive_label(idx, gctl->kick13));
  /* The picker names a fixed media type, or the one the drive cannot take. */
  note[0] = 0;
  if (picker) {
    amiga_ctl_drive_note(gctl, idx, note, sizeof(note));
    if (note[0])
      strcpy(mode, note);
  }

  if (idx == pending_tile) {
    /* The disk is going in or out: draw it half way, with the verb. */
    empty = 0;
    name = "";
    mode[0] = 0;
  }

  fill(&in, selected ? theme.fill : theme.background);
  /* Raised while it holds media, pressed in while empty; the fill colour,
   * not the bevel, marks the selection. */
  bevel(r, empty);

  if (tiles.big) {
    paint_icon(x, y,
               empty ? AMIGA_ICON_FLOPPY_EMPTY
                     : (saved && idx != pending_tile ? AMIGA_ICON_FLOPPY_SAVED
                                                     : AMIGA_ICON_FLOPPY_FULL),
               selected);
    text_at((WORD) (x + AMIGA_ICON_W + 8), (WORD) (y + 4), label,
            (WORD) strlen(label), pen);
    tile_text(x, (WORD) (y + AMIGA_ICON_H + 4),
              idx == pending_tile ? pending_text : (empty ? "(empty)" : name),
              cols, pen);
    if (mode[0])
      tile_text(x, (WORD) (y + AMIGA_ICON_H + 14), mode, cols, pen);
  } else {
    paint_glyph((WORD) (x - 2), y,
                (uint8_t) (empty ? AMIGA_GLYPH_FLOPPY
                           : (saved && idx != pending_tile
                                ? AMIGA_GLYPH_FLOPPY_SAVED
                                : AMIGA_GLYPH_FLOPPY_FULL)),
                selected);
    text_at((WORD) (x + AMIGA_GLYPH_W + 4), (WORD) (y + 1), label,
            (WORD) strlen(label), pen);
    tile_text(x, (WORD) (y + 11),
              idx == pending_tile ? pending_text
                                  : (empty ? (note[0] ? note : "(empty)")
                                           : name),
              cols, pen);
  }
}

/* Shows the action before it starts: mounts and ejects block this task
 * while AmigaDOS runs them, so this is all the feedback there is until
 * they finish.  The status line says what is happening; on the drive
 * tiles the affected tile shows its disk half in or out. */
static void gui_pending(uint8_t unit, const char *verb, const char *what)
{
  char line[ROW_TEXT_MAX];
  char label[8];

  strcpy(label, amiga_drive_label(unit, gctl->kick13));
  if (what && what[0]) {
    amiga_clip_tail(uri_text, sizeof(uri_text), what, 36);
    amiga_sprintf(line, "%s %s on %s ...", verb, uri_text, label);
  } else {
    amiga_sprintf(line, "%s %s ...", verb, label);
  }
  config_nio_set_status(gctl->state, line);
  gui_paint_status();
  if (tiles_on() && unit < AMIGA_TILE_COUNT) {
    pending_tile = (int8_t) unit;
    pending_text = !strcmp(verb, "Ejecting") ? "Ejecting..." : "Mounting...";
    paint_tile(unit);
  }
}

static void paint_tiles(void)
{
  amiga_rect_t in = amiga_rect_inset(tiles.panel, 2, 2);
  uint8_t i;

  fill(&in, theme.background);
  for (i = 0; i < AMIGA_TILE_COUNT; i++)
    paint_tile(i);
}

/* Browse files that are not disk images cannot be mounted: draw them in a
 * quieter pen.  Directories, the parent row and images stay normal; a
 * selected row keeps its highlight. */
static int row_dimmed(uint16_t idx)
{
  config_nio_entry_t *e;

  if (gctl->page != AMIGA_PAGE_BROWSE || amiga_ctl_browse_row_is_parent(gctl, idx))
    return 0;
  e = amiga_ctl_browse_row_entry(gctl, idx);
  return e && !(e->is_dir & CONFIG_NIO_ENTRY_FLAG_DIR) &&
         amiga_glyph_for_name(e->name) == AMIGA_GLYPH_FILE;
}

static void gui_paint_rows(void)
{
  amiga_list_t *l = page_list();
  amiga_rect_t in = list_interior();
  uint8_t cols = list_cols();
  int glyphs = page_has_glyphs();
  uint8_t r;

  if (tiles_on()) {
    paint_tiles();
    return;
  }

  if (glyphs)
    cols = (uint8_t) (cols - GLYPH_COLS);
  for (r = 0; r < layout.list_rows; r++) {
    amiga_rect_t row;
    uint16_t idx = (uint16_t) (l->top + r);
    int selected = idx == l->selected &&
                   (gctl->page != AMIGA_PAGE_HELP ||
                    gctl->help_topic == AMIGA_HELP_CONTENTS);

    row.left = in.left;
    row.top = (int16_t) (in.top + r * layout.row_h);
    row.width = in.width;
    row.height = layout.row_h;
    if (gctl->page == AMIGA_PAGE_BROWSE && !gctl->browse_open)
      idx = l->count;
    if (idx >= l->count) {
      fill(&row, theme.background);
      continue;
    }
    fill(&row, selected ? theme.fill : theme.background);
    if (glyphs)
      paint_glyph((WORD) (row.left + 2),
                  (WORD) (row.top + (layout.row_h - AMIGA_GLYPH_H) / 2),
                  (uint8_t) row_glyph(idx), selected);
    row_string(idx, cols);
    text_at((WORD) (row.left + 2 + (glyphs ? GLYPH_COLS * FONT_W : 0)),
            (WORD) (row.top + 1), padded(tmp_text, cols),
            cols, selected ? theme.filltext
                           : row_dimmed(idx)
                               ? dim_pen() : theme.text);
  }
}

static void gui_paint_info(void)
{
  config_nio_state_t *s = gctl->state;
  uint8_t cols = (uint8_t) (layout.info.width / FONT_W);
  char pending[32];
  uint8_t pending_len = 0;

  /* Hosts and Browse, where the destination is chosen, name the file. */
  if (gctl->copy_uri[0] && (gctl->page == AMIGA_PAGE_HOSTS ||
                            gctl->page == AMIGA_PAGE_BROWSE))
    pending_len = (uint8_t) amiga_sprintf(pending, "  [Copy: %.20s]",
                                          gctl->copy_name);
  fill(&layout.info, theme.background);
  switch (gctl->page) {
  case AMIGA_PAGE_HOSTS:
    amiga_sprintf(tmp_text, "FujiNet hosts (%u of %u)", (unsigned) s->host_count,
            (unsigned) CONFIG_NIO_MAX_HOSTS);
    if (pending_len)
      strcat(tmp_text, pending);
    break;
  case AMIGA_PAGE_BROWSE:
    if (!gctl->browse_open || gctl->browse_host >= s->host_count) {
      strcpy(tmp_text, "Choose a host and press Browse");
    } else {
      /* host (<=255) + '/' + path (<=127) fits tmp_text, not uri_text. */
      const char *host = s->hosts[gctl->browse_host];
      size_t hl = strlen(host);

      /* "sd0:/" + "GAMES/" -> "sd0:/GAMES/", not "sd0://GAMES/". */
      amiga_sprintf(tmp_text, "%s%s%s", host,
                    hl && host[hl - 1] == '/' ? "" : "/", s->browse_path);
      amiga_clip_tail(uri_text, sizeof(uri_text), tmp_text,
                      (uint8_t) (cols - pending_len));
      strcpy(tmp_text, uri_text);
    }
    if (pending_len)
      strcat(tmp_text, pending);
    break;
  case AMIGA_PAGE_CATALOGUE:
    amiga_sprintf(tmp_text, "%sSlot Mode Image   (%u of %u slots used)",
                  page_has_glyphs() ? "   " : "", (unsigned) gctl->cat_count,
                  (unsigned) AMIGA_CAT_SLOTS);
    break;
  case AMIGA_PAGE_HELP:
    amiga_sprintf(tmp_text, "Help: %s", amiga_help_title(gctl->help_topic));
    break;
  case AMIGA_PAGE_ADD:
    amiga_clip_head(uri_text, sizeof(uri_text), gctl->mount_name,
                    (uint8_t) (cols - 16));
    amiga_sprintf(tmp_text, "Add %s to slot:", uri_text);
    break;
  case AMIGA_PAGE_MOUNT:
    amiga_clip_head(uri_text, sizeof(uri_text), gctl->mount_name,
                    (uint8_t) (cols - 16));
    amiga_sprintf(tmp_text, "Mount %s on drive:", uri_text);
    break;
  default:
    if (tiles_on()) {
      uint8_t i, n = 0;

      for (i = 0; i < AMIGA_DRIVE_COUNT; i++)
        n = (uint8_t) (n + (amiga_ctl_drive_mounted(gctl, i) ? 1 : 0));
      amiga_sprintf(tmp_text, "FujiNet drives (%u of %u mounted)", (unsigned) n,
                    (unsigned) AMIGA_DRIVE_COUNT);
    } else {
      strcpy(tmp_text, page_has_glyphs() ? "   Drive Mode Slot  Image"
                                         : "Drive Mode Slot  Image");
    }
    break;
  }
  text_at(layout.info.left, (WORD) (layout.info.top + 1), tmp_text,
          (WORD) strlen(tmp_text), theme.highlight);
}

static void gui_paint_status(void)
{
  amiga_rect_t in = amiga_rect_inset(layout.status, 2, 1);
  /* Right-hand cell: a floppy and how many of the drives are mapped. */
  WORD cell_w = glyph_chip ? (WORD) (AMIGA_GLYPH_W + 4 + 3 * FONT_W + 12) : 0;
  /* Wi-Fi signal cell, only when the FujiNet reports a status. */
  WORD wifi_w = gctl->net.have_status ? (WORD) (AMIGA_NET_BARS * 6 + 12) : 0;
  uint8_t cols = (uint8_t) ((in.width - 8 - cell_w - wifi_w) / FONT_W);

  fill(&in, theme.background);
  bevel(&layout.status, 1);
  amiga_clip_head(tmp_text, sizeof(tmp_text), gctl->state->status, cols);
  text_at((WORD) (in.left + 4), (WORD) (in.top + 1), tmp_text,
          (WORD) strlen(tmp_text), theme.text);
  if (wifi_w) {
    WORD x = (WORD) (in.left + in.width - cell_w - wifi_w);
    uint8_t level = gctl->net.status.link_state == 2
                      ? amiga_net_signal_bars(gctl->net.status.rssi) : 0;

    SetAPen(win->RPort, theme.shadow);
    Move(win->RPort, x, in.top);
    Draw(win->RPort, x, (WORD) (in.top + in.height - 1));
    cfg_draw_bars((WORD) (x + 6), (WORD) (in.top + 1), level, 0);
  }
  if (cell_w) {
    struct RastPort *rp = win->RPort;
    WORD x = (WORD) (in.left + in.width - cell_w);
    config_nio_mapping_t m;
    uint8_t i, n = 0;

    /* Counts the saved mappings only.  Probing AmigaDOS for each drive
     * on every status repaint can stall right after a mount. */
    for (i = 0; i < AMIGA_DRIVE_COUNT; i++)
      n = (uint8_t) (n + (config_nio_mapping_get(gctl->state, i, &m) &&
                          m.valid ? 1 : 0));
    SetAPen(rp, theme.shadow);
    Move(rp, x, in.top);
    Draw(rp, x, (WORD) (in.top + in.height - 1));
    paint_glyph((WORD) (x + 6), (WORD) (in.top + (in.height - AMIGA_GLYPH_H) / 2),
                AMIGA_GLYPH_FLOPPY_FULL, 0);
    amiga_sprintf(tmp_text, "%u/%u", (unsigned) n, (unsigned) AMIGA_DRIVE_COUNT);
    text_at((WORD) (x + 6 + AMIGA_GLYPH_W + 4), (WORD) (in.top + 1), tmp_text,
            (WORD) strlen(tmp_text), theme.text);
  }
}

static void paint_checkbox(void)
{
  struct RastPort *rp = win->RPort;
  amiga_rect_t in = amiga_rect_inset(layout.ro, 2, 1);
  WORD cx;
  WORD cy;

  fill(&in, theme.background);
  bevel(&layout.ro, 1);
  if (!read_ro())
    return;
  cx = (WORD) (layout.ro.left + 4);
  cy = (WORD) (layout.ro.top + layout.ro.height / 2);
  SetAPen(rp, theme.text);
  Move(rp, cx, cy);
  Draw(rp, (WORD) (cx + 3), (WORD) (cy + 3));
  Draw(rp, (WORD) (cx + 9), (WORD) (cy - 4));
  Move(rp, (WORD) (cx + 1), cy);
  Draw(rp, (WORD) (cx + 4), (WORD) (cy + 3));
  Draw(rp, (WORD) (cx + 10), (WORD) (cy - 4));
}

static void gui_paint_buttons(void)
{
  uint8_t i;

  for (i = 0; i < AMIGA_BUTTON_COUNT; i++) {
    const gui_button_t *b = &page_buttons[gctl->page][i];
    amiga_rect_t in = amiga_rect_inset(layout.button[i], 2, 1);
    const char *label = b->label;

    if (copying)
      label = i == AMIGA_BUTTON_COUNT - 1 ? "Cancel" : NULL;
    else if (b->action == ACT_BROWSE_COPY && gctl->copy_uri[0])
      label = "Paste";
    else if (b->action == ACT_MOUNT_COMMIT &&
        gctl->drives.selected != AMIGA_LIST_NONE &&
        amiga_ctl_drive_mounted(gctl, (uint8_t) gctl->drives.selected))
      label = "Replace";
    /* A filled slot other than the image's own is replaced. */
    if (b->action == ACT_ADD_COMMIT &&
        gctl->slots.selected != AMIGA_LIST_NONE &&
        (int16_t) gctl->slots.selected != gctl->add_slot &&
        amiga_ctl_catalogue_index(gctl, (uint8_t) gctl->slots.selected) >= 0)
      label = "Replace";
    fill(&layout.button[i], theme.background);
    if (!label)
      continue;
    fill(&in, theme.background);
    bevel(&layout.button[i], 0);
    text_centred(&layout.button[i], label, theme.text);
  }
}

static uint8_t current_tab(void);
static void gui_paint_logo(void);

/* Folder tabs over a framed page.  Redrawing the frame first wipes the
 * ledge under the previous selection.  Inactive tabs are shorter and sit
 * on the ledge; the selected tab shares the page background, stands full
 * height with a fill-pen band across its top, and is open at the bottom
 * so it runs into the page. */
static void paint_tab_row(const amiga_rect_t *tabs, uint8_t count,
                          const char *const *labels, uint8_t selected_tab,
                          const amiga_rect_t *page)
{
  amiga_rect_t strip = *page;
  uint8_t i;

  strip.left = (int16_t) (strip.left + 2);
  strip.width = (int16_t) (strip.width - 4);
  strip.height = AMIGA_LAYOUT_GAP;
  fill(&strip, theme.background);
  bevel(page, 0);
  for (i = 0; i < count; i++) {
    int selected = i == selected_tab;
    amiga_rect_t r = tabs[i];
    amiga_rect_t in;
    amiga_rect_t band;

    if (selected) {
      r.height = (int16_t) (r.height + AMIGA_LAYOUT_GAP);
    } else {
      r.top = (int16_t) (r.top + 2);
      r.height = (int16_t) (r.height - 2);
    }
    in = amiga_rect_inset(r, 2, 1);
    fill(&in, theme.background);
    bevel(&r, 0);
    if (selected) {
      band = amiga_rect_inset(r, 2, 1);
      band.height = 2;
      fill(&band, theme.fill);
      band.top = (int16_t) (r.top + r.height - 1);
      band.height = 1;
      fill(&band, theme.background);   /* open into the page */
    }
    text_centred(&tabs[i], labels[i], theme.text);
  }
}

static void gui_paint_tabs(void)
{
  uint8_t tab = current_tab();

  if (gctl->page == AMIGA_PAGE_HELP) {
    amiga_rect_t row = layout.tab[0];

    row.width = (int16_t) (layout.tab[AMIGA_TAB_COUNT - 1].left +
                           layout.tab[AMIGA_TAB_COUNT - 1].width - row.left);
    fill(&row, theme.background);
    text_centred(&row, "FujiNet Config Help", theme.highlight);
    return;
  }

  paint_tab_row(layout.tab, AMIGA_TAB_COUNT, tab_labels, tab, &layout.page);

  /* The logo sits over the frame's top-right corner, so repaint it. */
  gui_paint_logo();
}

/* Emblem in the fill pen, lettering in the text pen: orange/white on a
 * 1.3 Workbench, the DrawInfo pens (e.g. blue/black) on 2.0 and later. */
static void gui_paint_logo(void)
{
  struct RastPort *rp = win->RPort;
  WORD x;
  WORD y;

  if (!logo_chip || layout.logo.width == 0)
    return;
  fill(&layout.logo, theme.background);
  x = layout.logo.left;
  y = (WORD) (layout.logo.top + (layout.logo.height - AMIGA_LOGO_H) / 2);
  SetDrMd(rp, JAM1);
  SetAPen(rp, theme.fill);
  BltTemplate((PLANEPTR) logo_chip, 0, AMIGA_LOGO_WORDS * 2, rp, x, y,
              AMIGA_LOGO_W, AMIGA_LOGO_H);
  SetAPen(rp, theme.text);
  BltTemplate((PLANEPTR) ((UBYTE *) logo_chip + LOGO_MASK_BYTES), 0,
              AMIGA_LOGO_WORDS * 2, rp, x, y, AMIGA_LOGO_W, AMIGA_LOGO_H);
}

static void gui_paint_editors(void)
{
  WORD label_top = (WORD) (layout.edit.top + (layout.edit.height - FONT_H) / 2);

  if (attached[GID_EDIT]) {
    bevel(&layout.edit, 1);
    text_at((WORD) (layout.edit.left - 4 * FONT_W - 4), label_top, "URI", 3,
            theme.text);
  }
  if (attached[GID_SLOT]) {
    bevel(&layout.slot, 1);
    text_at((WORD) (layout.slot.left - 4 * FONT_W - 4), label_top, "Slot", 4,
            theme.text);
  }
  if (attached[GID_RO]) {
    paint_checkbox();
    text_at((WORD) (layout.ro.left + layout.ro.width + 4), label_top, "RO", 2,
            theme.text);
  }
}

/* Full repaint: clears the window interior, then redraws everything. */
static void gui_paint(void)
{
  amiga_rect_t inner;

  inner.left = (int16_t) win->BorderLeft;
  inner.top = (int16_t) win->BorderTop;
  inner.width = (int16_t) (win->Width - win->BorderLeft - win->BorderRight);
  inner.height = (int16_t) (win->Height - win->BorderTop - win->BorderBottom);
  fill(&inner, theme.background);
  bevel(&layout.page, 0);
  gui_paint_tabs();
  gui_paint_info();
  bevel(tiles_on() ? &tiles.panel : &layout.list, 1);
  gui_paint_rows();
  gui_paint_editors();
  gui_paint_buttons();
  gui_paint_status();
  RefreshGadgets(win->FirstGadget, win, NULL);
  update_prop();
}

/* Copies the selected row's values into the editing gadgets. */
static void gui_sync_editors(void)
{
  config_nio_state_t *s = gctl->state;
  amiga_list_t *l = page_list();
  char num[8];

  if (l->selected == AMIGA_LIST_NONE)
    return;
  switch (gctl->page) {
  case AMIGA_PAGE_HOSTS:
    set_string(GID_EDIT, s->hosts[l->selected]);
    break;
  case AMIGA_PAGE_CATALOGUE: {
    uint8_t n = gctl->cat_slot[l->selected];
    const config_nio_slot_t *slot = amiga_ctl_slot(gctl, n);

    amiga_sprintf(num, "%u", (unsigned) n);
    set_string(GID_SLOT, num);
    set_string(GID_EDIT, slot && slot->enabled ? slot->uri : "");
    set_ro(gctl->cat_ro[l->selected]);
    break;
  }
  default:
    break;
  }
  if (attached[GID_RO])
    paint_checkbox();
}

/* Lays out the current help topic for the list width.  Contents lists the
 * other topics' titles; a topic lists its wrapped text lines. */
static void gui_help_sync(void)
{
  uint16_t count;

  if (gctl->page != AMIGA_PAGE_HELP)
    return;
  if (gctl->help_topic == AMIGA_HELP_CONTENTS) {
    count = AMIGA_HELP_TOPICS - 1;
    config_nio_set_status(gctl->state,
                          "Double-click a topic to read it");
  } else {
    count = amiga_help_layout(amiga_help_text(gctl->help_topic),
                              list_cols(), help_lines, HELP_LINES_MAX);
    amiga_sprintf(tmp_text, "Topic %u of %u", (unsigned) gctl->help_topic,
            (unsigned) (AMIGA_HELP_TOPICS - 1));
    config_nio_set_status(gctl->state, tmp_text);
  }
  gctl->help.top = 0;
  gctl->help.selected = 0;
  amiga_list_set_count(&gctl->help, count);
}

static void gui_set_page(uint8_t page)
{
  if (gctl->page == AMIGA_PAGE_MOUNT && page != AMIGA_PAGE_MOUNT)
    amiga_ctl_mount_cancel(gctl);
  if (gctl->page == AMIGA_PAGE_ADD && page != AMIGA_PAGE_ADD)
    amiga_ctl_add_cancel(gctl);
  if (gctl->page == AMIGA_PAGE_HELP && page != AMIGA_PAGE_HELP)
    amiga_ctl_help_close(gctl);
  amiga_ctl_set_page(gctl, page);
  if (gctl->page == AMIGA_PAGE_BROWSE && gctl->browse_resume &&
      !gctl->browse_open) {
    gctl->browse_resume = 0;
    busy_begin();
    (void) amiga_ctl_browse_refresh(gctl);
    busy_end();
  }
  if (gctl->page == AMIGA_PAGE_CATALOGUE)
    (void) amiga_ctl_catalogue_refresh(gctl);
  gui_sync_gadgets();
  gui_sync_editors();
  gui_paint();
}

/* Repaints after an action; a page change needs the full treatment. */
static void gui_after_action(uint8_t old_page)
{
  gui_help_sync();
  if (gctl->page != old_page) {
    gui_set_page(gctl->page);
    return;
  }
  gui_sync_editors();
  gui_paint_info();
  gui_paint_rows();
  gui_paint_buttons();
  gui_paint_status();
  update_prop();
}

/* After Set or Clear: re-read the catalogue and keep the cursor on that
 * slot, or the row that took its place. */
static void catalogue_reselect(uint8_t slot)
{
  int idx;

  if (!amiga_ctl_catalogue_refresh(gctl))
    return;
  idx = amiga_ctl_catalogue_index(gctl, slot);
  if (idx < 0 && gctl->catalogue.selected >= gctl->cat_count &&
      gctl->cat_count)
    idx = gctl->cat_count - 1;
  if (idx >= 0)
    amiga_list_select(&gctl->catalogue, (uint16_t) idx);
}

/* Digits typed on the slot list. */
static amiga_typeahead_t slot_typing;

/* ---- Join window -------------------------------------------------------- */

enum { PW_SSID = 1, PW_PASS, PW_JOIN, PW_CANCEL };

/* What the Join window returns; the passphrase is wiped once Join has
 * used it. */
static UBYTE join_ssid[FN_WIFI_MAX_SSID + 1];
static UBYTE join_ssid_undo[FN_WIFI_MAX_SSID + 1];
static UBYTE join_pass[AMIGA_NET_PASS_MAX + 1];
static UBYTE join_pass_undo[AMIGA_NET_PASS_MAX + 1];

/* Layout of the Join window's interior, from its real borders. */
typedef struct {
  amiga_rect_t ssid_label, ssid, pass_label, pass, note, join, cancel;
  int16_t width, height;
} join_layout_t;

static void join_layout(join_layout_t *l, uint8_t bl, uint8_t bt, uint8_t br,
                        uint8_t bb)
{
  int16_t cw = 46 * FONT_W;
  int16_t x0 = (int16_t) (bl + AMIGA_LAYOUT_PAD);
  int16_t y = (int16_t) (bt + AMIGA_LAYOUT_PAD);
  int16_t label_w = 11 * FONT_W;
  int16_t str_h = layout.edit.height;
  int16_t btn_w = 12 * FONT_W;
  int16_t btn_h = FONT_H + 6;
  int i;

  for (i = 0; i < 2; i++) {
    amiga_rect_t *field = i ? &l->pass : &l->ssid;
    amiga_rect_t *label = i ? &l->pass_label : &l->ssid_label;

    field->left = (int16_t) (x0 + label_w); field->top = y;
    field->width = (int16_t) (cw - label_w); field->height = str_h;
    label->left = x0; label->top = (int16_t) (y + (str_h - FONT_H) / 2);
    label->width = label_w; label->height = FONT_H;
    y = (int16_t) (y + str_h + AMIGA_LAYOUT_GAP);
  }
  l->note.left = x0; l->note.top = y; l->note.width = cw;
  l->note.height = FONT_H + 2;
  y = (int16_t) (y + l->note.height + AMIGA_LAYOUT_GAP);
  l->join.left = x0; l->join.top = y; l->join.width = btn_w;
  l->join.height = btn_h;
  l->cancel = l->join;
  l->cancel.left = (int16_t) (x0 + cw - btn_w);
  y = (int16_t) (y + btn_h + AMIGA_LAYOUT_PAD);
  l->width = (int16_t) (x0 + cw + AMIGA_LAYOUT_PAD + br);
  l->height = (int16_t) (y + bb);
}

/* The drawing helpers paint into `win`; point it at the Join window. */
static void join_paint_note(struct Window *jw, const join_layout_t *l,
                            const char *note, uint8_t pen)
{
  struct Window *main_win = win;

  win = jw;
  fill(&l->note, theme.background);
  text_at(l->note.left, (WORD) (l->note.top + 1), note, (WORD) strlen(note),
          pen);
  win = main_win;
}

static void join_paint(struct Window *jw, const join_layout_t *l,
                       const char *ssid, const char *note)
{
  struct Window *main_win = win;
  amiga_rect_t inner;
  const amiga_rect_t *btn[2];
  static const char *const labels[2] = { "Join", "Cancel" };
  int i;

  win = jw;
  inner.left = (int16_t) jw->BorderLeft;
  inner.top = (int16_t) jw->BorderTop;
  inner.width = (int16_t) (jw->Width - jw->BorderLeft - jw->BorderRight);
  inner.height = (int16_t) (jw->Height - jw->BorderTop - jw->BorderBottom);
  fill(&inner, theme.background);
  text_at(l->ssid_label.left, l->ssid_label.top, "Network", 7, theme.text);
  if (ssid)   /* a listed network: its name, not a field */
    text_at(l->ssid.left, l->ssid_label.top, ssid, (WORD) strlen(ssid),
            theme.highlight);
  else
    bevel(&l->ssid, 1);
  text_at(l->pass_label.left, l->pass_label.top, "Passphrase", 10,
          theme.text);
  bevel(&l->pass, 1);
  btn[0] = &l->join;
  btn[1] = &l->cancel;
  for (i = 0; i < 2; i++) {
    amiga_rect_t in = amiga_rect_inset(*btn[i], 2, 1);

    fill(&in, theme.background);
    bevel(btn[i], 0);
    text_centred(btn[i], labels[i], theme.text);
  }
  win = main_win;
  join_paint_note(jw, l, note, theme.text);
  RefreshGadgets(jw->FirstGadget, jw, NULL);
}

static void join_gadget(struct Gadget *g, amiga_rect_t r, UWORD type,
                        UWORD id, struct StringInfo *si)
{
  if (si)
    r = amiga_rect_inset(r, 4, 3);
  memset(g, 0, sizeof(*g));
  g->LeftEdge = r.left; g->TopEdge = r.top;
  g->Width = r.width; g->Height = r.height;
  g->Flags = GADGHCOMP;
  g->Activation = RELVERIFY;
  g->GadgetType = type;
  g->GadgetID = id;
  g->SpecialInfo = (APTR) si;
}

/* The saved network with a stored passphrase: Join may keep it. */
static int join_saved(const char *ssid)
{
  const amiga_net_t *n = &gctl->net;

  return n->have_config && n->config.password_present &&
         strcmp(n->config.ssid, ssid) == 0;
}

/* Whether the Join window's network is secured: a listed network says so;
 * one typed in (Other...) is secured when it has a passphrase, typed now
 * or stored. */
static uint8_t join_secured(int listed_auth)
{
  if (listed_auth >= 0)
    return (uint8_t) (listed_auth != 0);
  return (uint8_t) (join_pass[0] || join_saved((const char *) join_ssid));
}

/* Asks for a network's passphrase (and, for Other..., its name: ssid
 * NULL) in its own window, with the main window blocked.  Returns 1 with
 * join_ssid and join_pass filled when the user joins. */
static int gui_ask_join(const char *ssid)
{
  const char *note = !ssid ? "Leave the passphrase empty for an open network."
                     : join_saved(ssid)
                       ? "Leave it empty to keep the saved passphrase."
                       : "8 to 64 characters.";
  struct Window *jw;
  struct NewWindow nw;
  struct Gadget g[4];
  struct StringInfo ssid_si;
  struct StringInfo pass_si;
  struct Gadget *first;
  join_layout_t l;
  int result = -1;

  memset(join_ssid, 0, sizeof(join_ssid));
  memset(join_ssid_undo, 0, sizeof(join_ssid_undo));
  memset(join_pass, 0, sizeof(join_pass));
  memset(join_pass_undo, 0, sizeof(join_pass_undo));
  if (ssid)
    strncpy((char *) join_ssid, ssid, sizeof(join_ssid) - 1);
  /* Same screen and window flags as the main window, so same borders. */
  join_layout(&l, (uint8_t) win->BorderLeft, (uint8_t) win->BorderTop,
              (uint8_t) win->BorderRight, (uint8_t) win->BorderBottom);

  memset(&ssid_si, 0, sizeof(ssid_si));
  ssid_si.Buffer = join_ssid;
  ssid_si.UndoBuffer = join_ssid_undo;
  ssid_si.MaxChars = sizeof(join_ssid);
  memset(&pass_si, 0, sizeof(pass_si));
  pass_si.Buffer = join_pass;
  pass_si.UndoBuffer = join_pass_undo;
  pass_si.MaxChars = sizeof(join_pass);
  join_gadget(&g[0], l.ssid, STRGADGET, PW_SSID, &ssid_si);
  join_gadget(&g[1], l.pass, STRGADGET, PW_PASS, &pass_si);
  join_gadget(&g[2], l.join, BOOLGADGET, PW_JOIN, NULL);
  join_gadget(&g[3], l.cancel, BOOLGADGET, PW_CANCEL, NULL);
  g[0].NextGadget = &g[1];
  g[1].NextGadget = &g[2];
  g[2].NextGadget = &g[3];
  /* A listed network's name is fixed: no Network field. */
  first = ssid ? &g[1] : &g[0];

  memset(&nw, 0, sizeof(nw));
  nw.Width = l.width;
  nw.Height = l.height;
  nw.LeftEdge = (WORD) (win->LeftEdge + (win->Width - l.width) / 2);
  nw.TopEdge = (WORD) (win->TopEdge + (win->Height - l.height) / 2);
  if (nw.LeftEdge < 0)
    nw.LeftEdge = 0;
  if (nw.TopEdge < 0)
    nw.TopEdge = 0;
  nw.DetailPen = (UBYTE) -1;
  nw.BlockPen = (UBYTE) -1;
  nw.IDCMPFlags = CLOSEWINDOW | GADGETUP | RAWKEY;
  nw.Flags = WINDOWDRAG | WINDOWDEPTH | WINDOWCLOSE | ACTIVATE |
             SMART_REFRESH | NOCAREREFRESH;
  nw.FirstGadget = first;
  nw.Title = (UBYTE *) (ssid ? "Join Wi-Fi Network" : "Join Other Network");
  nw.Type = WBENCHSCREEN;

  busy_begin();
  jw = OpenWindow(&nw);
  if (!jw) {
    busy_end();
    config_nio_set_status(gctl->state, "Unable to open the Join window");
    return 0;
  }
  if (font)
    SetFont(jw->RPort, font);
  join_paint(jw, &l, ssid, note);
  (void) ActivateGadget(first, jw, NULL);

  while (result < 0) {
    struct IntuiMessage *msg;

    WaitPort(jw->UserPort);
    while ((msg = (struct IntuiMessage *) GetMsg(jw->UserPort)) != NULL) {
      ULONG cls = msg->Class;
      UWORD code = msg->Code;
      UWORD qual = msg->Qualifier;
      UWORD id = cls == GADGETUP ? ((struct Gadget *) msg->IAddress)->GadgetID
                                 : 0;
      int accept = 0;

      ReplyMsg((struct Message *) msg);
      if (result >= 0)
        continue;
      if (cls == CLOSEWINDOW || id == PW_CANCEL) {
        result = 0;
      } else if (id == PW_SSID) {
        (void) ActivateGadget(&g[1], jw, NULL);   /* Return: to Passphrase */
      } else if (id == PW_JOIN || id == PW_PASS) {
        accept = 1;   /* Return in Passphrase, or the Join button */
      } else if (cls == RAWKEY) {
        amiga_key_t key = amiga_key_from_raw(code, qual);

        if (key == AMIGA_KEY_CANCEL)
          result = 0;
        else if (key == AMIGA_KEY_ACTIVATE)
          accept = 1;
      }
      if (accept) {
        const char *problem = NULL;

        if (!join_ssid[0])
          problem = "Type the network's name.";
        else
          problem = amiga_net_pass_problem(
            join_secured(ssid ? 1 : -1),
            (uint16_t) strlen((const char *) join_pass),
            (uint8_t) join_saved((const char *) join_ssid));
        if (problem) {
          join_paint_note(jw, &l, problem, theme.highlight);
          (void) ActivateGadget(join_ssid[0] ? &g[1] : first, jw, NULL);
        } else {
          result = 1;
        }
      }
    }
  }
  CloseWindow(jw);
  busy_end();
  memset(join_ssid_undo, 0, sizeof(join_ssid_undo));
  memset(join_pass_undo, 0, sizeof(join_pass_undo));
  if (!result)
    memset(join_pass, 0, sizeof(join_pass));
  return result;
}

/* ---- Configuration window ------------------------------------------------ */

/* Settings > Configure opens this window over the main one, which stays
 * blocked until it closes.  While it is open `win` points at it, so the
 * drawing helpers, busy state, requesters and the Join window use it. */

enum {
  CFG_TAB0 = 0,
  CFG_LIST = CFG_TAB0 + AMIGA_CFG_TAB_COUNT,
  CFG_PROP,
  CFG_BTN0
};
#define CFG_GID_COUNT (CFG_BTN0 + AMIGA_CFG_BUTTON_COUNT)

enum {
  CA_NONE = 0,
  CA_REFRESH,
  CA_JOIN_BEGIN,
  CA_JOIN,
  CA_RESCAN,
  CA_OTHER,
  CA_CANCEL,
  CA_HELP_BACK,
  CA_RATE_BEGIN,
  CA_RATE_USE,
  CA_RATE_CANCEL,
  CA_CLOSE
};

static const char *const cfg_tab_labels[AMIGA_CFG_TAB_COUNT] = {
  "Device", "Network"
};

/* Per view (AMIGA_NET_VIEW_*), then the help shown over any of them;
 * Close is on every one but the rate wait, where only Cancel works.
 * "Rate..." is Change rate...: the longer label does not fit a button. */
#define CFG_HELP_BUTTONS (AMIGA_NET_VIEW_RATE_WAIT + 1)
static const gui_button_t cfg_buttons[CFG_HELP_BUTTONS + 1][AMIGA_CFG_BUTTON_COUNT] = {
  { { "Refresh", CA_REFRESH }, { "Rate...", CA_RATE_BEGIN }, { NULL, CA_NONE },
    { NULL, CA_NONE }, { "Close", CA_CLOSE } },
  { { "Refresh", CA_REFRESH }, { "Join...", CA_JOIN_BEGIN },
    { NULL, CA_NONE }, { NULL, CA_NONE }, { "Close", CA_CLOSE } },
  { { "Join", CA_JOIN }, { "Rescan", CA_RESCAN }, { "Other...", CA_OTHER },
    { "Cancel", CA_CANCEL }, { "Close", CA_CLOSE } },
  { { "Use", CA_RATE_USE }, { NULL, CA_NONE }, { NULL, CA_NONE },
    { "Cancel", CA_CANCEL }, { "Close", CA_CLOSE } },
  { { "Cancel", CA_RATE_CANCEL }, { NULL, CA_NONE }, { NULL, CA_NONE },
    { NULL, CA_NONE }, { NULL, CA_NONE } },
  { { "Back", CA_HELP_BACK }, { NULL, CA_NONE }, { NULL, CA_NONE },
    { NULL, CA_NONE }, { "Close", CA_CLOSE } }
};

static amiga_cfg_layout_t cfg;
static struct Gadget cfg_gad[CFG_GID_COUNT];
static struct PropInfo cfg_pi;
static struct Image cfg_knob;
static uint8_t cfg_prop_active;
static amiga_list_t cfg_device;   /* the Device tab's rows */
static ULONG cfg_last_secs;
static ULONG cfg_last_micros;
static uint16_t cfg_last_index = AMIGA_LIST_NONE;
/* Help pressed in this window shows the Configuration topic in its list,
 * over the current tab, until Back. */
static uint8_t cfg_help;
static uint8_t cfg_help_topic;
static amiga_list_t cfg_help_list;
/* Change rate...: the picker's rows (amiga_rate_choices), and the wait
 * view's rows with the flow's state. */
#define RATE_WAIT_ROWS 5
static amiga_list_t cfg_rates;
static amiga_list_t cfg_rate_wait;
static uint32_t rate_wait_baud;  /* the rate the wait view asks for */
static uint8_t rate_persist;     /* the wait view asks for uart.save */
static uint8_t rate_back;        /* the second wait: set the FujiNet back */
static uint8_t rate_cancelled;   /* Cancel pressed during the wait */
static uint8_t rate_abort_mode;  /* AMIGA_RATE_ABORT_*: when the hook aborts */
static ULONG rate_start;         /* CurrentTime() seconds at the switch, or at
                                    the start of the second wait */
static ULONG rate_shown = ~0UL;  /* seconds left as last drawn */

static const gui_button_t *cfg_button(uint8_t i)
{
  return &cfg_buttons[cfg_help ? CFG_HELP_BUTTONS : gctl->net.view][i];
}

static amiga_list_t *cfg_list(void)
{
  if (cfg_help)
    return &cfg_help_list;
  switch (gctl->net.view) {
  case AMIGA_NET_VIEW_DEVICE:
    return &cfg_device;
  case AMIGA_NET_VIEW_JOIN:
    return &gctl->networks;
  case AMIGA_NET_VIEW_RATE:
    return &cfg_rates;
  case AMIGA_NET_VIEW_RATE_WAIT:
    return &cfg_rate_wait;
  default:
    /* The controller counts every row; this tab shows the network ones. */
    amiga_list_set_count(&gctl->netinfo, AMIGA_NET_NETWORK_ROWS);
    return &gctl->netinfo;
  }
}

static amiga_rect_t cfg_list_interior(void)
{
  return amiga_rect_inset(cfg.list, 2, 2);
}

static uint8_t cfg_cols(void)
{
  int cols = (cfg_list_interior().width - 4) / FONT_W;

  return (uint8_t) (cols > ROW_TEXT_MAX ? ROW_TEXT_MAX : cols);
}

/* Join picker: the network name takes what the signal and security
 * columns leave (" [bars]  Excellent Secured" is 23 columns). */
static uint8_t cfg_ssid_cols(void)
{
  uint8_t cols = cfg_cols();
  uint8_t w = (uint8_t) (cols > 28 ? cols - 28 : 1);

  return w > FN_WIFI_MAX_SSID ? FN_WIFI_MAX_SSID : w;
}

/* The views that belong to the Network tab; the rest are the Device tab's. */
static int cfg_on_network(void)
{
  return gctl->net.view == AMIGA_NET_VIEW_NETWORK ||
         gctl->net.view == AMIGA_NET_VIEW_JOIN;
}

static void cfg_paint_tabs(void)
{
  paint_tab_row(cfg.tab, AMIGA_CFG_TAB_COUNT, cfg_tab_labels,
                cfg_on_network() ? 1 : 0, &cfg.page);
}

static void cfg_paint_info(void)
{
  fill(&cfg.info, theme.background);
  switch (cfg_help ? 0xFF : gctl->net.view) {
  case 0xFF:
    amiga_sprintf(tmp_text, "Help: %s", amiga_help_title(cfg_help_topic));
    break;
  case AMIGA_NET_VIEW_DEVICE:
    strcpy(tmp_text, "FujiNet device");
    break;
  case AMIGA_NET_VIEW_RATE:
    strcpy(tmp_text, "Serial rate (* in use now)");
    break;
  case AMIGA_NET_VIEW_RATE_WAIT:
    amiga_sprintf(tmp_text, rate_back ? "Setting the serial rate back to %lu"
                                      : "Changing the serial rate to %lu",
                  (unsigned long) rate_wait_baud);
    break;
  case AMIGA_NET_VIEW_JOIN: {
    /* Column heads over the rows' name, signal and security columns. */
    uint8_t w = cfg_ssid_cols();

    strcpy(tmp_text, padded("Network", w));
    strcat(tmp_text, padded(" Signal", 16));
    strcat(tmp_text, "Security");
    break;
  }
  default:
    strcpy(tmp_text, "Wi-Fi and network settings");
    break;
  }
  text_at(cfg.info.left, (WORD) (cfg.info.top + 1), tmp_text,
          (WORD) strlen(tmp_text), theme.highlight);
}

/* Signal icon: AMIGA_NET_BARS rising bars, `level` of them lit, bottom
 * aligned with the text drawn at `top`. */
static void cfg_draw_bars(WORD x, WORD top, uint8_t level, int selected)
{
  struct RastPort *rp = win->RPort;
  /* Unlit bars need a pen apart from the text: the light shine pen on
   * 2.0+, the shadow pen on 1.3, where shine and text are both white. */
  uint8_t lit = selected ? theme.filltext : theme.text;
  uint8_t dim = selected ? theme.background
                         : (theme.shine != theme.text ? theme.shine
                                                      : theme.shadow);
  WORD bottom = (WORD) (top + FONT_H - 1);
  uint8_t i;

  for (i = 0; i < AMIGA_NET_BARS; i++) {
    WORD left = (WORD) (x + i * 6);
    WORD height = (WORD) (2 * (i + 1));

    SetAPen(rp, i < level ? lit : dim);
    RectFill(rp, left, (WORD) (bottom - height + 1), (WORD) (left + 3), bottom);
  }
}

/* Seconds left in the rate wait. */
static ULONG rate_left(void)
{
  ULONG secs;
  ULONG micros;
  ULONG gone;

  CurrentTime(&secs, &micros);
  gone = secs - rate_start;
  return gone >= AMIGA_RATE_WAIT_SECS ? 0 : AMIGA_RATE_WAIT_SECS - gone;
}

/* Rate picker and wait rows. */
static void rate_row_text(uint16_t idx, char *out)
{
  if (gctl->net.view == AMIGA_NET_VIEW_RATE) {
    uint32_t r = amiga_rate_choices[idx];

    amiga_sprintf(out, "%s%lu",
                  gctl->net.have_baud && r == gctl->net.baud ? "* " : "  ",
                  (unsigned long) r);
    return;
  }
  switch (idx) {
  case 0:
    strcpy(out, "On the FujiNet's console type:");
    break;
  case 1:
    amiga_sprintf(out, "  uart.baud %lu", (unsigned long) rate_wait_baud);
    break;
  case 2:
    /* This session only: the FujiNet must not save the new rate.  Going
     * back always asks for uart.save, which undoes one typed anyway. */
    if (rate_persist || rate_back)
      strcpy(out, "  uart.save");
    else
      out[0] = 0;
    break;
  case 4:
    if (rate_cancelled)
      strcpy(out, "Cancelling...");
    else
      amiga_sprintf(out, "Waiting: %lu s left", (unsigned long) rate_shown);
    break;
  default:
    out[0] = 0;
    break;
  }
}

static void cfg_paint_rows(void)
{
  amiga_list_t *l = cfg_list();
  amiga_rect_t in = cfg_list_interior();
  uint8_t cols = cfg_cols();
  int join = !cfg_help && gctl->net.view == AMIGA_NET_VIEW_JOIN;
  int rate = !cfg_help && (gctl->net.view == AMIGA_NET_VIEW_RATE ||
                           gctl->net.view == AMIGA_NET_VIEW_RATE_WAIT);
  int bars;
  uint8_t bars_col = 0;
  uint8_t r;

  for (r = 0; r < cfg.list_rows; r++) {
    amiga_rect_t row;
    uint16_t idx = (uint16_t) (l->top + r);
    /* Only the pickers' rows and help Contents are chosen from. */
    int selected = (join || (!cfg_help &&
                             gctl->net.view == AMIGA_NET_VIEW_RATE) ||
                    (cfg_help && cfg_help_topic == AMIGA_HELP_CONTENTS)) &&
                   idx == l->selected;

    row.left = in.left;
    row.top = (int16_t) (in.top + r * cfg.row_h);
    row.width = in.width;
    row.height = cfg.row_h;
    if (idx >= l->count) {
      fill(&row, theme.background);
      continue;
    }
    fill(&row, selected ? theme.fill : theme.background);
    bars = -1;
    if (cfg_help && cfg_help_topic == AMIGA_HELP_CONTENTS) {
      amiga_sprintf(tmp_text, "  %s", amiga_help_title((uint8_t) (idx + 1)));
    } else if (cfg_help) {
      const amiga_help_line_t *hl = &help_lines[idx];

      memset(tmp_text, ' ', hl->indent);
      memcpy(tmp_text + hl->indent,
             amiga_help_text(cfg_help_topic) + hl->start, hl->len);
      tmp_text[hl->indent + hl->len] = 0;
    } else if (rate)
      rate_row_text(idx, tmp_text);
    else if (join)
      bars = amiga_net_scan_row_display(&gctl->net.scan[idx], cfg_ssid_cols(),
                                        tmp_text, &bars_col);
    else if (gctl->net.view == AMIGA_NET_VIEW_DEVICE)
      amiga_net_row_text(&gctl->net, (uint16_t) (AMIGA_NET_NETWORK_ROWS + idx),
                         tmp_text);
    else
      bars = amiga_net_row_display(&gctl->net, idx, tmp_text, &bars_col);
    text_at((WORD) (row.left + 2), (WORD) (row.top + 1), padded(tmp_text, cols),
            cols, selected ? theme.filltext : theme.text);
    /* The row text leaves blank columns where the icon goes. */
    if (bars >= 0 && bars_col + AMIGA_NET_BARS_COLS <= cols)
      cfg_draw_bars((WORD) (row.left + 2 + bars_col * FONT_W + 1),
                    (WORD) (row.top + 1), (uint8_t) bars, selected);
  }
}

static void cfg_paint_buttons(void)
{
  uint8_t i;

  for (i = 0; i < AMIGA_CFG_BUTTON_COUNT; i++) {
    const gui_button_t *b = cfg_button(i);
    amiga_rect_t in = amiga_rect_inset(cfg.button[i], 2, 1);

    fill(&cfg.button[i], theme.background);
    if (!b->label)
      continue;
    fill(&in, theme.background);
    bevel(&cfg.button[i], 0);
    text_centred(&cfg.button[i], b->label, theme.text);
  }
}

static void cfg_paint_status(void)
{
  amiga_rect_t in = amiga_rect_inset(cfg.status, 2, 1);
  uint8_t cols = (uint8_t) ((in.width - 8) / FONT_W);

  fill(&in, theme.background);
  bevel(&cfg.status, 1);
  amiga_clip_head(tmp_text, sizeof(tmp_text), gctl->state->status, cols);
  text_at((WORD) (in.left + 4), (WORD) (in.top + 1), tmp_text,
          (WORD) strlen(tmp_text), theme.text);
}

static void cfg_update_prop(void)
{
  uint16_t pot;
  uint16_t body;

  amiga_list_prop(cfg_list(), &pot, &body);
  NewModifyProp(&cfg_gad[CFG_PROP], win, NULL, cfg_pi.Flags, 0, pot, MAXBODY,
                body, 1);
}

static void cfg_paint(void)
{
  amiga_rect_t inner;

  inner.left = (int16_t) win->BorderLeft;
  inner.top = (int16_t) win->BorderTop;
  inner.width = (int16_t) (win->Width - win->BorderLeft - win->BorderRight);
  inner.height = (int16_t) (win->Height - win->BorderTop - win->BorderBottom);
  fill(&inner, theme.background);
  bevel(&cfg.page, 0);
  cfg_paint_tabs();
  cfg_paint_info();
  bevel(&cfg.list, 1);
  cfg_paint_rows();
  cfg_paint_buttons();
  cfg_paint_status();
  RefreshGadgets(win->FirstGadget, win, NULL);
  cfg_update_prop();
}

/* After a join: wait up to 10 seconds for the FujiNet to connect or give
 * up, then report which. */
static void cfg_wait_join(const char *ssid)
{
  int tries;

  cfg_paint_status();
  for (tries = 0; tries < 20; tries++) {
    uint8_t link;

    Delay(25);
    link = amiga_ctl_net_poll(gctl);
    if (link == 2 || link == 3 || link == 0xFF)
      break;
  }
  (void) amiga_ctl_net_join_result(gctl, ssid);
}

/* Asks first where an action needs it; 0 means the user backed out. */
static int cfg_confirm(uint8_t action)
{
  const amiga_net_t *n = &gctl->net;
  uint16_t sel = gctl->networks.selected;

  memset(join_pass, 0, sizeof(join_pass));
  if (action == CA_OTHER)
    return gui_ask_join(NULL);
  if (action != CA_JOIN || sel >= n->scan_count)
    return 1;
  /* A secured network asks for its passphrase; the window is also the
   * confirmation. */
  if (n->scan[sel].auth)
    return gui_ask_join(n->scan[sel].ssid);
  /* Joining another (open) network drops the current one meanwhile. */
  if (!n->have_config || !n->config.ssid[0] ||
      strcmp(n->scan[sel].ssid, n->config.ssid) == 0)
    return 1;
  amiga_sprintf(tmp_text, "Join %.32s?\nThe FujiNet leaves %.32s and\n"
                "reconnects; hosts pause until it does.",
                n->scan[sel].ssid, n->config.ssid);
  return confirm(tmp_text);
}

/* The Serial rate row, from fujinet-nio.device (no FujiNet exchange). */
static void cfg_read_baud(void)
{
  uint32_t baud = 0;

  gctl->net.have_baud = (uint8_t) (amiga_rate_get(&baud) == FN_OK);
  gctl->net.baud = gctl->net.have_baud ? baud : 0;
}

/* Refresh: the FujiNet's settings, and the serial rate. */
static void cfg_refresh(void)
{
  (void) amiga_ctl_net_refresh(gctl);
  cfg_read_baud();
}

/* ---- Change rate... --------------------------------------------------- */

/* Takes the window's pending messages during the rate wait.  Only Cancel
 * (the button, Esc or the close gadget) does anything; the countdown row
 * is redrawn when its second changes. */
static void rate_drain(void)
{
  struct IntuiMessage *msg;
  int changed = 0;
  ULONG left;

  while ((msg = (struct IntuiMessage *) GetMsg(win->UserPort)) != NULL) {
    ULONG cls = msg->Class;
    UWORD code = msg->Code;
    UWORD qual = msg->Qualifier;
    struct Gadget *g = (struct Gadget *) msg->IAddress;
    int cancel = 0;

    ReplyMsg((struct Message *) msg);
    if (cls == CLOSEWINDOW)
      cancel = 1;
    else if (cls == GADGETUP && g->GadgetID >= CFG_BTN0 &&
             g->GadgetID < CFG_GID_COUNT)
      cancel = cfg_button((uint8_t) (g->GadgetID - CFG_BTN0))->action ==
               CA_RATE_CANCEL;
    else if (cls == RAWKEY)
      cancel = amiga_key_from_raw(code, qual) == AMIGA_KEY_CANCEL;
    if (cancel && !rate_cancelled) {
      rate_cancelled = 1;
      changed = 1;
    }
  }
  left = rate_left();
  if (left != rate_shown) {
    rate_shown = left;
    changed = 1;
  }
  if (changed && gctl->net.view == AMIGA_NET_VIEW_RATE_WAIT)
    cfg_paint_rows();
}

static uint8_t rate_op_set(uint32_t baud, void *ctx)
{
  (void) ctx;
  return amiga_rate_set(baud);
}

static uint8_t rate_op_small(void *ctx)
{
  (void) ctx;
  return amiga_rate_probe_small();
}

static uint8_t rate_op_large(void *ctx)
{
  (void) ctx;
  return amiga_rate_probe_large();
}

static uint32_t rate_op_elapsed(void *ctx)
{
  (void) ctx;
  return (uint32_t) (AMIGA_RATE_WAIT_SECS - rate_left());
}

/* Between probes the flow asks here, so Cancel is seen there too. */
static int rate_op_cancelled(void *ctx)
{
  (void) ctx;
  rate_drain();
  return rate_cancelled;
}

static int rate_op_save(uint32_t baud, void *ctx)
{
  (void) ctx;
  return amiga_rate_save(baud);
}

static void rate_op_abortable(int mode, void *ctx)
{
  (void) ctx;
  rate_abort_mode = (uint8_t) mode;
}

/* The FujiNet answered at the new rate but the flow went back: ask the user
 * to set the FujiNet back, with a fresh 60 s and Cancel. */
static void rate_op_wait_back(uint32_t old_baud, void *ctx)
{
  ULONG micros;

  (void) ctx;
  rate_back = 1;
  rate_wait_baud = old_baud;
  rate_cancelled = 0;
  CurrentTime(&rate_start, &micros);
  rate_shown = rate_left();
  amiga_sprintf(tmp_text, "The Amiga is back at %lu; set the FujiNet to match",
                (unsigned long) old_baud);
  config_nio_set_status(gctl->state, tmp_text);
  cfg_paint();
}

static const amiga_rate_ops_t rate_ops = {
  rate_op_set, rate_op_small, rate_op_large, rate_op_elapsed,
  rate_op_cancelled, rate_op_save, rate_op_abortable, rate_op_wait_back
};

/* fujinet-nio-lib calls this when the window's signal arrives during an
 * exchange.  It aborts only as the flow's abortable() mode allows: never
 * during the revert's check or the save, on Cancel only once the FujiNet
 * has answered at the new rate. */
static int rate_hook(void *ctx)
{
  (void) ctx;
  rate_drain();
  return amiga_rate_should_abort(&rate_ops, NULL, rate_abort_mode);
}

/* Device > Change rate...: the picker, on the rate in use. */
static void rate_begin(void)
{
  uint16_t i;
  uint16_t sel = 0;

  if (!gctl->net.have_baud) {
    config_nio_set_status(gctl->state,
                          "The serial rate is unknown; press Refresh");
    return;
  }
  for (i = 0; i < AMIGA_RATE_COUNT; i++)
    if (amiga_rate_choices[i] == gctl->net.baud)
      sel = i;
  amiga_list_init(&cfg_rates, cfg.list_rows);
  amiga_list_set_count(&cfg_rates, AMIGA_RATE_COUNT);
  amiga_list_select(&cfg_rates, sel);
  gctl->net.view = AMIGA_NET_VIEW_RATE;
  config_nio_set_status(gctl->state, "Choose a rate and press Use");
}

/* Use: confirm, switch, wait for the FujiNet, then keep or revert. */
static void rate_use(void)
{
  static char text[96];
  uint16_t sel = cfg_rates.selected;
  uint32_t old_baud = gctl->net.baud;
  uint32_t new_baud;
  amiga_rate_result_t r;
  ULONG micros;
  ULONG idcmp;
  int persist = 1;
  int present;
  int writable;

  if (sel >= AMIGA_RATE_COUNT) {
    config_nio_set_status(gctl->state, "Choose a rate first");
    cfg_paint_status();
    return;
  }
  new_baud = amiga_rate_choices[sel];
  if (new_baud == old_baud) {
    amiga_rate_result_text(AMIGA_RATE_UNCHANGED, old_baud, new_baud, text);
    config_nio_set_status(gctl->state, text);
    gctl->net.view = AMIGA_NET_VIEW_DEVICE;
    cfg_paint();
    return;
  }
  busy_begin();
  present = amiga_rate_boot_line_present();
  /* A rate the boot cannot read back, or that cannot be saved, would leave
   * the next boot at the old rate with a FujiNet saved at the new one. */
  writable = present && amiga_rate_can_save();
  busy_end();
  if (!writable) {
    amiga_rate_ask_text(present ? AMIGA_RATE_ASK_NO_WRITE
                                : AMIGA_RATE_ASK_NO_BOOT_LINE,
                        old_baud, new_baud, tmp_text);
    if (!requester(win, tmp_text, "This session only", "Cancel"))
      return;
    persist = 0;
  }
  amiga_rate_ask_text(persist ? AMIGA_RATE_ASK_CONFIRM : AMIGA_RATE_ASK_SESSION,
                      old_baud, new_baud, tmp_text);
  if (!requester(win, tmp_text, "OK", "Cancel"))
    return;

  /* The wait view stays live (no busy requester), so Cancel can be
   * pressed; the hook and rate_drain take every message meanwhile. */
  rate_wait_baud = new_baud;
  rate_persist = (uint8_t) persist;
  rate_back = 0;
  rate_cancelled = 0;
  rate_abort_mode = AMIGA_RATE_ABORT_OFF;
  CurrentTime(&rate_start, &micros);
  rate_shown = rate_left();
  amiga_list_init(&cfg_rate_wait, cfg.list_rows);
  amiga_list_set_count(&cfg_rate_wait, RATE_WAIT_ROWS);
  gctl->net.view = AMIGA_NET_VIEW_RATE_WAIT;
  config_nio_set_status(gctl->state, "Press Cancel to keep the old rate");
  cfg_paint();
  idcmp = win->IDCMPFlags;
  (void) ModifyIDCMP(win, idcmp | INTUITICKS);
  amiga_rate_probe_reset();
  fn_amiga_set_wait_hook(1UL << win->UserPort->mp_SigBit, rate_hook, NULL);
  r = amiga_rate_change(&rate_ops, NULL, old_baud, new_baud, persist);
  fn_amiga_set_wait_hook(0, NULL, NULL);
  (void) ModifyIDCMP(win, idcmp);

  busy_begin();
  /* At the old rate again with no answer: the check key's delete and the
   * FujiNet refresh would only time out, so read just the Amiga's rate. */
  if (r == AMIGA_RATE_LOST || r == AMIGA_RATE_LOST_ANSWERED) {
    amiga_rate_probe_reset();
    cfg_read_baud();
  } else {
    amiga_rate_probe_cleanup();
    cfg_refresh();
  }
  /* Messages from the wait (a late Cancel or Esc) must not act on the
   * Device tab. */
  rate_drain();
  gctl->net.view = AMIGA_NET_VIEW_DEVICE;
  busy_end();
  amiga_rate_result_text(r, old_baud, new_baud, text);
  config_nio_set_status(gctl->state, text);
  cfg_paint();
}

static void cfg_do_action(uint8_t action)
{
  uint8_t old_view = gctl->net.view;
  char ssid[FN_WIFI_MAX_SSID + 1];

  if (action == CA_NONE || action == CA_RATE_CANCEL || !cfg_confirm(action))
    return;
  if (action == CA_RATE_USE) {   /* its own busy and paint */
    rate_use();
    return;
  }
  busy_begin();
  switch (action) {
  case CA_REFRESH:
    cfg_refresh();
    break;
  case CA_RATE_BEGIN:
    rate_begin();
    break;
  case CA_JOIN_BEGIN:
    if (amiga_ctl_wifi_begin(gctl) && gctl->net.scan_count)
      amiga_ctl_wifi_hint(gctl, gctl->networks.selected);
    break;
  case CA_RESCAN:
    if (amiga_ctl_wifi_rescan(gctl) && gctl->net.scan_count)
      amiga_ctl_wifi_hint(gctl, gctl->networks.selected);
    break;
  case CA_CANCEL:
    if (gctl->net.view == AMIGA_NET_VIEW_RATE) {
      gctl->net.view = AMIGA_NET_VIEW_DEVICE;
      config_nio_set_status(gctl->state, "");
    } else
      amiga_ctl_wifi_cancel(gctl);
    break;
  case CA_HELP_BACK:
    cfg_help = 0;
    config_nio_set_status(gctl->state, "");
    break;
  case CA_JOIN: {
    uint16_t sel = gctl->networks.selected;
    int joined;

    if (sel >= gctl->net.scan_count) {
      config_nio_set_status(gctl->state, "Choose a network first");
      break;
    }
    strcpy(ssid, gctl->net.scan[sel].ssid);
    joined = amiga_ctl_wifi_commit(gctl, sel, (const char *) join_pass);
    memset(join_pass, 0, sizeof(join_pass));
    if (joined) {
      cfg_paint();   /* back on the Network tab while it connects */
      cfg_wait_join(ssid);
    }
    break;
  }
  case CA_OTHER: {
    int joined;

    strcpy(ssid, (const char *) join_ssid);
    joined = amiga_ctl_wifi_join(gctl, ssid, (const char *) join_pass,
                                 join_secured(-1));
    memset(join_pass, 0, sizeof(join_pass));
    if (joined) {
      amiga_ctl_wifi_cancel(gctl);   /* back to the Network tab */
      cfg_paint();
      cfg_wait_join(ssid);
    }
    break;
  }
  default:
    break;
  }
  busy_end();
  if (gctl->net.view != old_view || action == CA_HELP_BACK) {
    cfg_paint();
  } else {
    cfg_paint_rows();
    cfg_paint_status();
    cfg_update_prop();
  }
}

/* Help in this window: a topic wrapped to its list, or Contents (the
 * other topics' titles, to choose from). */
static void cfg_open_help(uint8_t topic)
{
  cfg_help_topic = topic;
  amiga_list_init(&cfg_help_list, cfg.list_rows);
  if (topic == AMIGA_HELP_CONTENTS) {
    amiga_list_set_count(&cfg_help_list, AMIGA_HELP_TOPICS - 1);
    amiga_list_select(&cfg_help_list, 0);
    config_nio_set_status(gctl->state,
                          "Double-click a topic to read it; Back returns");
  } else {
    amiga_list_set_count(&cfg_help_list,
                         amiga_help_layout(amiga_help_text(topic), cfg_cols(),
                                           help_lines, HELP_LINES_MAX));
    config_nio_set_status(gctl->state, "Back or Esc returns to the settings");
  }
  cfg_help = 1;
  cfg_paint();
}

static void cfg_set_view(uint8_t view)
{
  if (cfg_help) {
    cfg_help = 0;
    config_nio_set_status(gctl->state, "");
    if (view == gctl->net.view) {
      cfg_paint();
      return;
    }
  }
  if (view == gctl->net.view)
    return;
  amiga_ctl_wifi_cancel(gctl);   /* leaving the picker */
  gctl->net.view = view;
  cfg_paint();
}

/* Return / double-click: Join or Use in a picker, else Refresh. */
static void cfg_activate(void)
{
  if (cfg_help) {
    if (cfg_help_topic == AMIGA_HELP_CONTENTS &&
        cfg_help_list.selected < cfg_help_list.count)
      cfg_open_help((uint8_t) (cfg_help_list.selected + 1));
    return;
  }
  cfg_do_action(gctl->net.view == AMIGA_NET_VIEW_JOIN ? CA_JOIN
                : gctl->net.view == AMIGA_NET_VIEW_RATE ? CA_RATE_USE
                                                         : CA_REFRESH);
}

static void cfg_select(uint16_t index)
{
  amiga_list_select(cfg_list(), index);
  cfg_paint_rows();
  if (!cfg_help && gctl->net.view == AMIGA_NET_VIEW_JOIN) {
    amiga_ctl_wifi_hint(gctl, gctl->networks.selected);
    cfg_paint_status();
  }
  cfg_update_prop();
}

static void cfg_list_click(struct IntuiMessage *msg)
{
  amiga_rect_t in = cfg_list_interior();
  uint16_t index;

  int choosing = cfg_help ? cfg_help_topic == AMIGA_HELP_CONTENTS
                         : gctl->net.view == AMIGA_NET_VIEW_JOIN ||
                           gctl->net.view == AMIGA_NET_VIEW_RATE;

  if (!choosing ||
      !amiga_list_hit(cfg_list(), (int16_t) (msg->MouseY - in.top), cfg.row_h,
                      &index))
    return;
  if (index == cfg_last_index &&
      DoubleClick(cfg_last_secs, cfg_last_micros, msg->Seconds, msg->Micros)) {
    cfg_last_index = AMIGA_LIST_NONE;
    cfg_select(index);
    cfg_activate();
    return;
  }
  cfg_last_index = index;
  cfg_last_secs = msg->Seconds;
  cfg_last_micros = msg->Micros;
  cfg_select(index);
}

/* Returns 1 when the window should close. */
static int cfg_handle_key(UWORD code, UWORD qualifier)
{
  amiga_list_t *l = cfg_list();
  amiga_key_t key = amiga_key_from_raw(code, qualifier);

  if (key == AMIGA_KEY_HELP) {
    if (!cfg_help)
      cfg_open_help(amiga_help_find("Configuration"));
    return 0;
  }
  if (cfg_help && key == AMIGA_KEY_CANCEL) {
    cfg_do_action(CA_HELP_BACK);
    return 0;
  }
  /* Help text has no selection: the movement keys scroll it. */
  if (cfg_help && cfg_help_topic != AMIGA_HELP_CONTENTS) {
    int32_t max_top = l->count > l->rows ? l->count - l->rows : 0;
    int32_t top = l->top;

    switch (key) {
    case AMIGA_KEY_UP: top -= 1; break;
    case AMIGA_KEY_DOWN: top += 1; break;
    case AMIGA_KEY_PAGE_UP: top -= l->rows; break;
    case AMIGA_KEY_PAGE_DOWN: top += l->rows; break;
    case AMIGA_KEY_TOP: top = 0; break;
    case AMIGA_KEY_BOTTOM: top = max_top; break;
    case AMIGA_KEY_CANCEL:
      cfg_do_action(CA_HELP_BACK);
      return 0;
    default:
      return 0;
    }
    l->top = (uint16_t) (top < 0 ? 0 : (top > max_top ? max_top : top));
    cfg_paint_rows();
    cfg_update_prop();
    return 0;
  }
  switch (key) {
  case AMIGA_KEY_UP:
    amiga_list_move(l, -1);
    break;
  case AMIGA_KEY_DOWN:
    amiga_list_move(l, 1);
    break;
  case AMIGA_KEY_PAGE_UP:
    amiga_list_move(l, (int16_t) -cfg.list_rows);
    break;
  case AMIGA_KEY_PAGE_DOWN:
    amiga_list_move(l, (int16_t) cfg.list_rows);
    break;
  case AMIGA_KEY_TOP:
    amiga_list_move(l, (int16_t) -l->count);
    break;
  case AMIGA_KEY_BOTTOM:
    amiga_list_move(l, (int16_t) l->count);
    break;
  case AMIGA_KEY_ACTIVATE:
    cfg_activate();
    return 0;
  case AMIGA_KEY_CANCEL:
    if (gctl->net.view == AMIGA_NET_VIEW_JOIN ||
        gctl->net.view == AMIGA_NET_VIEW_RATE) {
      cfg_do_action(CA_CANCEL);
      return 0;
    }
    return 1;
  case AMIGA_KEY_NEXT_PAGE:
  case AMIGA_KEY_PREV_PAGE:
    cfg_set_view(cfg_on_network() ? AMIGA_NET_VIEW_DEVICE
                                  : AMIGA_NET_VIEW_NETWORK);
    return 0;
  default:
    return 0;
  }
  cfg_select(l->selected == AMIGA_LIST_NONE ? 0 : l->selected);
  return 0;
}

static void cfg_make_gadget(uint8_t id, amiga_rect_t r, UWORD flags,
                            UWORD activation, UWORD type)
{
  struct Gadget *g = &cfg_gad[id];

  memset(g, 0, sizeof(*g));
  g->LeftEdge = r.left;
  g->TopEdge = r.top;
  g->Width = r.width;
  g->Height = r.height;
  g->Flags = flags;
  g->Activation = activation;
  g->GadgetType = type;
  g->GadgetID = id;
  if (id > 0)
    cfg_gad[id - 1].NextGadget = g;
}

static void cfg_make_gadgets(void)
{
  uint8_t i;

  for (i = 0; i < AMIGA_CFG_TAB_COUNT; i++)
    cfg_make_gadget((uint8_t) (CFG_TAB0 + i), cfg.tab[i], GADGHCOMP,
                    RELVERIFY, BOOLGADGET);
  cfg_make_gadget(CFG_LIST, cfg_list_interior(), GADGHNONE, GADGIMMEDIATE,
                  BOOLGADGET);
  memset(&cfg_pi, 0, sizeof(cfg_pi));
  cfg_pi.Flags = (UWORD) (AUTOKNOB | FREEVERT | (new_look ? PROPNEWLOOK : 0));
  cfg_pi.HorizBody = MAXBODY;
  cfg_pi.VertBody = MAXBODY;
  cfg_make_gadget(CFG_PROP, cfg.scroller, GADGHNONE,
                  GADGIMMEDIATE | RELVERIFY | FOLLOWMOUSE, PROPGADGET);
  cfg_gad[CFG_PROP].GadgetRender = (APTR) &cfg_knob;
  cfg_gad[CFG_PROP].SpecialInfo = (APTR) &cfg_pi;
  for (i = 0; i < AMIGA_CFG_BUTTON_COUNT; i++)
    cfg_make_gadget((uint8_t) (CFG_BTN0 + i), cfg.button[i], GADGHCOMP,
                    RELVERIFY, BOOLGADGET);
}

/* Returns 1 when the window should close. */
static int cfg_handle_gadget(struct Gadget *g, struct IntuiMessage *msg,
                             int down)
{
  UWORD id = g->GadgetID;

  if (id == CFG_PROP) {
    cfg_prop_active = (uint8_t) down;
    amiga_list_set_top_from_pot(cfg_list(), cfg_pi.VertPot);
    cfg_paint_rows();
    return 0;
  }
  if (id == CFG_LIST) {
    if (down)
      cfg_list_click(msg);
    return 0;
  }
  if (down)
    return 0;
  if (id < CFG_TAB0 + AMIGA_CFG_TAB_COUNT) {
    cfg_set_view(id == CFG_TAB0 ? AMIGA_NET_VIEW_DEVICE
                                : AMIGA_NET_VIEW_NETWORK);
  } else if (id >= CFG_BTN0 && id < CFG_GID_COUNT) {
    uint8_t action = cfg_button((uint8_t) (id - CFG_BTN0))->action;

    if (action == CA_CLOSE)
      return 1;
    cfg_do_action(action);
  }
  return 0;
}

/* The main window's menus, shared with this window.  Returns 1 to close
 * it; *quit is set for Project > Quit. */
static int cfg_handle_menu(UWORD code, int *quit)
{
  int settings = 0;

  while (code != MENUNULL) {
    struct MenuItem *item = ItemAddress(&menus[0], code);

    if (!item)
      break;
    /* The Edit menu has nothing to act on here. */
    if (MENUNUM(code) == MENU_PROJECT) {
      if (ITEMNUM(code) == 0)
        about();
      else
        *quit = 1;
    } else if (MENUNUM(code) == MENU_SETTINGS) {
      if (ITEMNUM(code) != SETTINGS_CONFIGURE)   /* already open */
        settings = 1;
    } else if (MENUNUM(code) == MENU_HELP) {
      cfg_open_help((uint8_t) ITEMNUM(code));
    }
    code = item->NextSelect;
  }
  if (settings) {
    uint8_t date = (settings_items[1].Flags & CHECKED)
                   ? CONFIG_NIO_PREF_DATE_YDM : CONFIG_NIO_PREF_DATE_YMD;
    uint8_t size = (settings_items[3].Flags & CHECKED)
                   ? CONFIG_NIO_PREF_SIZE_COMPACT : CONFIG_NIO_PREF_SIZE_FULL;

    busy_begin();
    (void) amiga_ctl_set_prefs(gctl, date, size);
    busy_end();
    cfg_paint_status();
  }
  return *quit;
}

/* Settings > Configure: the Configuration window, with the main window
 * blocked until it closes.  Returns 1 when Project > Quit was chosen. */
static int gui_open_config(void)
{
  int quit = 0;
  static struct Requester main_block;
  struct Window *main_win = win;
  struct Window *cw;
  struct NewWindow nw;
  amiga_layout_in_t in;
  struct Screen *scr = main_win->WScreen;
  int done = 0;

  in.screen_w = (uint16_t) scr->Width;
  in.screen_h = (uint16_t) scr->Height;
  /* Same screen and window flags as the main window, so same borders. */
  in.border_l = (uint8_t) main_win->BorderLeft;
  in.border_t = (uint8_t) main_win->BorderTop;
  in.border_r = (uint8_t) main_win->BorderRight;
  in.border_b = (uint8_t) main_win->BorderBottom;
  in.font_w = FONT_W;
  in.font_h = FONT_H;
  in.gadget_font_h = FONT_H;
  in.logo_w = 0;
  in.logo_h = 0;
  if (!amiga_cfg_layout_compute(&in, &cfg)) {
    config_nio_set_status(gctl->state, "The screen is too small for Configure");
    gui_paint_status();
    return 0;
  }
  cfg_make_gadgets();
  amiga_list_init(&cfg_device, cfg.list_rows);
  amiga_list_set_count(&cfg_device, AMIGA_NET_DEVICE_ROWS);
  amiga_list_set_rows(&gctl->netinfo, cfg.list_rows);
  amiga_list_set_rows(&gctl->networks, cfg.list_rows);
  gctl->net.view = AMIGA_NET_VIEW_DEVICE;
  cfg_help = 0;
  cfg_prop_active = 0;
  cfg_last_index = AMIGA_LIST_NONE;

  memset(&nw, 0, sizeof(nw));
  nw.Width = (WORD) cfg.win_w;
  nw.Height = (WORD) cfg.win_h;
  nw.LeftEdge = (WORD) (main_win->LeftEdge + (main_win->Width - nw.Width) / 2);
  nw.TopEdge = (WORD) (main_win->TopEdge + (main_win->Height - nw.Height) / 2);
  if (nw.LeftEdge + nw.Width > scr->Width)
    nw.LeftEdge = (WORD) (scr->Width - nw.Width);
  if (nw.TopEdge + nw.Height > scr->Height)
    nw.TopEdge = (WORD) (scr->Height - nw.Height);
  if (nw.LeftEdge < 0)
    nw.LeftEdge = 0;
  if (nw.TopEdge < 0)
    nw.TopEdge = 0;
  nw.DetailPen = (UBYTE) -1;
  nw.BlockPen = (UBYTE) -1;
  nw.IDCMPFlags = CLOSEWINDOW | GADGETUP | GADGETDOWN | MOUSEMOVE | RAWKEY |
                  MENUPICK;
  nw.Flags = WINDOWDRAG | WINDOWDEPTH | WINDOWCLOSE | ACTIVATE |
             SMART_REFRESH | NOCAREREFRESH;
  nw.FirstGadget = &cfg_gad[0];
  nw.Title = (UBYTE *) "Configuration";
  nw.Type = WBENCHSCREEN;

  InitRequester(&main_block);
  (void) Request(&main_block, main_win);
  cw = OpenWindow(&nw);
  if (!cw) {
    EndRequest(&main_block, main_win);
    config_nio_set_status(gctl->state, "Unable to open the Configuration window");
    gui_paint_status();
    return 0;
  }
  if (font)
    SetFont(cw->RPort, font);
  /* The same menus as the main window (Intuition lets windows share a
   * strip). */
  if (menus_attached)
    (void) SetMenuStrip(cw, &menus[0]);
  win = cw;
  config_nio_set_status(gctl->state, "Reading the FujiNet's settings...");
  cfg_paint();
  busy_begin();
  cfg_refresh();
  busy_end();
  cfg_paint();

  while (!done) {
    struct IntuiMessage *msg;

    WaitPort(cw->UserPort);
    while ((msg = (struct IntuiMessage *) GetMsg(cw->UserPort)) != NULL) {
      ULONG cls = msg->Class;
      UWORD code = msg->Code;
      UWORD qual = msg->Qualifier;
      struct Gadget *g = (struct Gadget *) msg->IAddress;
      struct IntuiMessage copy = *msg;

      ReplyMsg((struct Message *) msg);
      if (done)
        continue;
      if (cls == CLOSEWINDOW)
        done = 1;
      else if (cls == GADGETDOWN)
        done = cfg_handle_gadget(g, &copy, 1);
      else if (cls == GADGETUP)
        done = cfg_handle_gadget(g, &copy, 0);
      else if (cls == MOUSEMOVE && cfg_prop_active) {
        amiga_list_set_top_from_pot(cfg_list(), cfg_pi.VertPot);
        cfg_paint_rows();
      } else if (cls == RAWKEY)
        done = cfg_handle_key(code, qual);
      else if (cls == MENUPICK)
        done = cfg_handle_menu(code, &quit);
    }
  }
  amiga_ctl_wifi_cancel(gctl);
  win = main_win;
  if (menus_attached)
    ClearMenuStrip(cw);
  CloseWindow(cw);
  EndRequest(&main_block, main_win);
  amiga_ctl_set_rows(gctl, layout.list_rows);
  gui_paint_rows();   /* Settings may have changed the date or size format */
  gui_paint_status();
  return quit;
}


static int gui_touch_drive(const char *name);

/* ---- Launch window --------------------------------------------------------- */

/* Drives > Launch: lists the drawers and programs on a mounted drive; Run
 * starts the chosen program (with the Arguments typed) from its own drawer.
 * Same arrangement as the Configuration window: its own window with the
 * main one blocked, `win` pointed at it while it is open. */

enum { LG_LIST = 0, LG_PROP, LG_ARGS, LG_RUN, LG_CLOSE, LG_COUNT };
#define LAUNCH_BUTTONS 2
#define LAUNCH_COLS 56
#define LAUNCH_ROWS 10

typedef struct {
  amiga_rect_t path, list, scroller, args_label, args, button[LAUNCH_BUTTONS], status;
  int16_t width, height, row_h;
  uint8_t rows;
} launch_layout_t;

static amiga_launch_t launch;
static launch_layout_t ll;
static struct Gadget launch_gad[LG_COUNT];
static struct PropInfo launch_pi;
static struct Image launch_knob;
static struct StringInfo launch_si;
static UBYTE launch_args[AMIGA_LAUNCH_ARGS_MAX + 1];
static UBYTE launch_undo[AMIGA_LAUNCH_ARGS_MAX + 1];
static uint8_t launch_prop_active;
static const char *launch_note;
static const char *const launch_labels[LAUNCH_BUTTONS] = { "Run", "Close" };

static void launch_do_layout(struct Window *w)
{
  int16_t cw = LAUNCH_COLS * FONT_W;
  int16_t x0 = (int16_t) (w->BorderLeft + AMIGA_LAYOUT_PAD);
  int16_t y = (int16_t) (w->BorderTop + AMIGA_LAYOUT_PAD);
  int16_t btn_h = FONT_H + 6;
  int16_t str_h = layout.edit.height;
  int16_t label_w = 10 * FONT_W;
  int16_t bw;
  struct Screen *scr = w->WScreen;
  int i;

  ll.row_h = FONT_H + 1;
  ll.rows = LAUNCH_ROWS;
  /* Shrink the list on a short screen. */
  while (ll.rows > 4 &&
         y + (FONT_H + 2) + AMIGA_LAYOUT_GAP + ll.rows * ll.row_h + 4 +
           AMIGA_LAYOUT_GAP + str_h + AMIGA_LAYOUT_GAP + btn_h +
           AMIGA_LAYOUT_GAP + FONT_H + 4 + AMIGA_LAYOUT_PAD + w->BorderBottom >
           scr->Height)
    ll.rows--;
  ll.path.left = x0; ll.path.top = y; ll.path.width = cw; ll.path.height = FONT_H + 2;
  y = (int16_t) (y + ll.path.height + AMIGA_LAYOUT_GAP);
  ll.list.left = x0; ll.list.top = y;
  ll.list.width = (int16_t) (cw - AMIGA_SCROLLER_W);
  ll.list.height = (int16_t) (ll.rows * ll.row_h + 4);
  ll.scroller.left = (int16_t) (x0 + cw - AMIGA_SCROLLER_W);
  ll.scroller.top = y; ll.scroller.width = AMIGA_SCROLLER_W;
  ll.scroller.height = ll.list.height;
  y = (int16_t) (y + ll.list.height + AMIGA_LAYOUT_GAP);
  ll.args_label.left = x0;
  ll.args_label.top = (int16_t) (y + (str_h - FONT_H) / 2);
  ll.args_label.width = label_w; ll.args_label.height = FONT_H;
  ll.args.left = (int16_t) (x0 + label_w); ll.args.top = y;
  ll.args.width = (int16_t) (cw - label_w); ll.args.height = str_h;
  y = (int16_t) (y + str_h + AMIGA_LAYOUT_GAP);
  bw = (int16_t) ((cw - (LAUNCH_BUTTONS - 1) * AMIGA_LAYOUT_GAP) /
                  LAUNCH_BUTTONS);
  for (i = 0; i < LAUNCH_BUTTONS; i++) {
    ll.button[i].left = (int16_t) (x0 + i * (bw + AMIGA_LAYOUT_GAP));
    ll.button[i].top = y; ll.button[i].width = bw; ll.button[i].height = btn_h;
  }
  ll.button[LAUNCH_BUTTONS - 1].width =
    (int16_t) (x0 + cw - ll.button[LAUNCH_BUTTONS - 1].left);
  y = (int16_t) (y + btn_h + AMIGA_LAYOUT_GAP);
  ll.status.left = x0; ll.status.top = y; ll.status.width = cw;
  ll.status.height = FONT_H + 4;
  y = (int16_t) (y + ll.status.height + AMIGA_LAYOUT_PAD);
  ll.width = (int16_t) (x0 + cw + AMIGA_LAYOUT_PAD + w->BorderRight);
  ll.height = (int16_t) (y + w->BorderBottom);
}

static amiga_rect_t launch_interior(void)
{
  return amiga_rect_inset(ll.list, 2, 2);
}

static uint8_t launch_cols(void)
{
  return (uint8_t) ((launch_interior().width - 4) / FONT_W);
}

static void launch_paint_rows(void)
{
  amiga_rect_t in = launch_interior();
  uint8_t cols = launch_cols();
  uint8_t r;

  for (r = 0; r < ll.rows; r++) {
    amiga_rect_t row;
    uint16_t idx = (uint16_t) (launch.list.top + r);
    int selected = idx == launch.list.selected;

    row.left = in.left; row.top = (int16_t) (in.top + r * ll.row_h);
    row.width = in.width; row.height = ll.row_h;
    if (idx >= launch.list.count) {
      fill(&row, theme.background);
      continue;
    }
    fill(&row, selected ? theme.fill : theme.background);
    if (amiga_launch_row_is_parent(&launch, idx)) {
      strcpy(tmp_text, " ../  (parent)");
    } else {
      const amiga_launch_entry_t *e = amiga_launch_row_entry(&launch, idx);

      amiga_sprintf(tmp_text, e->is_dir ? " %s/" : " %s", e->name);
    }
    text_at((WORD) (row.left + 2), (WORD) (row.top + 1), padded(tmp_text, cols),
            cols, selected ? theme.filltext : theme.text);
  }
}

static void launch_update_prop(void)
{
  uint16_t pot;
  uint16_t body;

  amiga_list_prop(&launch.list, &pot, &body);
  NewModifyProp(&launch_gad[LG_PROP], win, NULL, launch_pi.Flags, 0, pot,
                MAXBODY, body, 1);
}

static void launch_paint_head(void)
{
  uint8_t cols = (uint8_t) (ll.path.width / FONT_W);

  fill(&ll.path, theme.background);
  amiga_clip_head(tmp_text, sizeof(tmp_text), launch.path, cols);
  text_at(ll.path.left, (WORD) (ll.path.top + 1), tmp_text,
          (WORD) strlen(tmp_text), theme.highlight);
}

static void launch_paint_status(void)
{
  amiga_rect_t in = amiga_rect_inset(ll.status, 2, 1);
  uint8_t cols = (uint8_t) ((in.width - 8) / FONT_W);

  fill(&in, theme.background);
  bevel(&ll.status, 1);
  amiga_clip_head(tmp_text, sizeof(tmp_text), launch_note ? launch_note : "",
                  cols);
  text_at((WORD) (in.left + 4), (WORD) (in.top + 1), tmp_text,
          (WORD) strlen(tmp_text), theme.text);
}

static void launch_set_note(const char *note)
{
  launch_note = note;
  launch_paint_status();
}

/* What to tell the user about the folder just read. */
static const char *launch_summary(void)
{
  if (launch.truncated)
    return "Only the first entries are shown";
  if (!amiga_launch_rows(&launch))
    return "No programs on this disk";
  if (launch.count == 0 || launch.entries[launch.count - 1].is_dir)
    return "No programs here; open a drawer";
  return "Select a program and press Run";
}

static void launch_paint(void)
{
  amiga_rect_t inner;
  int i;

  inner.left = (int16_t) win->BorderLeft;
  inner.top = (int16_t) win->BorderTop;
  inner.width = (int16_t) (win->Width - win->BorderLeft - win->BorderRight);
  inner.height = (int16_t) (win->Height - win->BorderTop - win->BorderBottom);
  fill(&inner, theme.background);
  launch_paint_head();
  bevel(&ll.list, 1);
  launch_paint_rows();
  text_at(ll.args_label.left, ll.args_label.top, "Arguments", 9, theme.text);
  bevel(&ll.args, 1);
  for (i = 0; i < LAUNCH_BUTTONS; i++) {
    amiga_rect_t in = amiga_rect_inset(ll.button[i], 2, 1);

    fill(&in, theme.background);
    bevel(&ll.button[i], 0);
    text_centred(&ll.button[i], launch_labels[i], theme.text);
  }
  launch_paint_status();
  RefreshGadgets(win->FirstGadget, win, NULL);
  launch_update_prop();
}

static void launch_make_gadget(uint8_t id, amiga_rect_t r, UWORD flags,
                               UWORD activation, UWORD type)
{
  struct Gadget *g = &launch_gad[id];

  memset(g, 0, sizeof(*g));
  g->LeftEdge = r.left; g->TopEdge = r.top;
  g->Width = r.width; g->Height = r.height;
  g->Flags = flags; g->Activation = activation;
  g->GadgetType = type; g->GadgetID = id;
  if (id > 0)
    launch_gad[id - 1].NextGadget = g;
}

static void launch_make_gadgets(void)
{
  int i;

  launch_make_gadget(LG_LIST, launch_interior(), GADGHNONE, GADGIMMEDIATE,
                     BOOLGADGET);
  memset(&launch_pi, 0, sizeof(launch_pi));
  launch_pi.Flags = (UWORD) (AUTOKNOB | FREEVERT | (new_look ? PROPNEWLOOK : 0));
  launch_pi.HorizBody = MAXBODY;
  launch_pi.VertBody = MAXBODY;
  launch_make_gadget(LG_PROP, ll.scroller, GADGHNONE,
                     GADGIMMEDIATE | RELVERIFY | FOLLOWMOUSE, PROPGADGET);
  launch_gad[LG_PROP].GadgetRender = (APTR) &launch_knob;
  launch_gad[LG_PROP].SpecialInfo = (APTR) &launch_pi;
  memset(&launch_si, 0, sizeof(launch_si));
  launch_si.Buffer = launch_args;
  launch_si.UndoBuffer = launch_undo;
  launch_si.MaxChars = sizeof(launch_args);
  launch_make_gadget(LG_ARGS, amiga_rect_inset(ll.args, 4, 3), GADGHCOMP,
                     RELVERIFY, STRGADGET);
  launch_gad[LG_ARGS].SpecialInfo = (APTR) &launch_si;
  for (i = 0; i < LAUNCH_BUTTONS; i++)
    launch_make_gadget((uint8_t) (LG_RUN + i), ll.button[i], GADGHCOMP,
                       RELVERIFY, BOOLGADGET);
}

static void launch_select(uint16_t index)
{
  amiga_list_select(&launch.list, index);
  launch_paint_rows();
  launch_update_prop();
}

/* The list changed folder. */
static void launch_refresh(void)
{
  launch_paint_head();
  launch_paint_rows();
  launch_update_prop();
  launch_set_note(launch.error ? launch.error : launch_summary());
}

/* The console Config leaves behind: clear it and say plainly what is
 * happening, so the wait does not look like a hang.  "\f" clears an
 * AmigaDOS console; CSI 1m / 0m switch bold on and off.  Written in pieces,
 * with no formatting buffer: the notice once overflowed a 200-byte buffer
 * into launch_run's command, so Run started the notice's last line. */
static void con_write(BPTR con, const char *s)
{
  (void) Write(con, (APTR) s, (LONG) strlen(s));
}

static void launch_console_notice(const char *name)
{
  BPTR con = Output();

  if (!con)
    return;
  con_write(con, "\f\n  \x9b" "1mFujiNet: loading ");
  con_write(con, name);
  con_write(con, "\x9b" "0m\n\n"
                 "  Reading the program from the disk image over the\n"
                 "  FujiNet. This can take a few minutes, and nothing else\n"
                 "  will appear until it starts. Please wait...\n\n"
                 "  (Run Tools/config-nio to come back to Config.)\n");
}

/* Runs the selected program and quits Config, freeing its memory for the
 * program (Kickstart 1.3 runs it first, then quits).  Returns 1 when
 * Config should quit. */
static int launch_run(void)
{
  static char cmd[AMIGA_LAUNCH_CMD_MAX];
  uint16_t row = launch.list.selected;
  const amiga_launch_entry_t *e = row == AMIGA_LIST_NONE
    ? NULL : amiga_launch_row_entry(&launch, row);
  int rc;

  if (!e || e->is_dir) {
    launch_set_note("Select a program first");
    return 0;
  }
  if (!amiga_launch_command(&launch, row, (const char *) launch_args, cmd,
                            sizeof(cmd))) {
    launch_set_note("That command is too long");
    return 0;
  }
  amiga_sprintf(tmp_text, "Loading %s... this can take a while", e->name);
  launch_set_note(tmp_text);
  launch_console_notice(e->name);
  busy_begin();
  rc = amiga_exec_run(launch.path, cmd, 1);
  busy_end();
  if (rc == 0)
    return 1;
  launch_set_note("Could not start the program");
  return 0;
}

/* Return / double-click on a row: open drawers, run programs.
 * Returns 1 when Config should quit. */
static int launch_activate(uint16_t row)
{
  int what = amiga_launch_activate(&launch, row);

  if (what == AMIGA_LAUNCH_PROGRAM)
    return launch_run();
  if (what == AMIGA_LAUNCH_ENTERED || launch.error)
    launch_refresh();
  return 0;
}

/* Run started its program from Return/double-click: quit Config. */
static uint8_t launch_quit_req;
static ULONG launch_last_secs, launch_last_micros;
static uint16_t launch_last_index = AMIGA_LIST_NONE;

static int launch_list_click(struct IntuiMessage *msg)
{
  amiga_rect_t in = launch_interior();
  uint16_t index;

  if (!amiga_list_hit(&launch.list, (int16_t) (msg->MouseY - in.top), ll.row_h,
                      &index))
    return 0;
  if (index == launch_last_index &&
      DoubleClick(launch_last_secs, launch_last_micros, msg->Seconds,
                  msg->Micros)) {
    launch_last_index = AMIGA_LIST_NONE;
    launch_select(index);
    return launch_activate(index);
  }
  launch_last_index = index;
  launch_last_secs = msg->Seconds;
  launch_last_micros = msg->Micros;
  launch_select(index);
  return 0;
}

/* Returns 1 to close the window; *quit is set to quit Config too. */
static int launch_handle_key(UWORD code, UWORD qualifier, int *quit)
{
  amiga_list_t *l = &launch.list;
  amiga_key_t key = amiga_key_from_raw(code, qualifier);

  switch (key) {
  case AMIGA_KEY_UP: amiga_list_move(l, -1); break;
  case AMIGA_KEY_DOWN: amiga_list_move(l, 1); break;
  case AMIGA_KEY_PAGE_UP: amiga_list_move(l, (int16_t) -ll.rows); break;
  case AMIGA_KEY_PAGE_DOWN: amiga_list_move(l, (int16_t) ll.rows); break;
  case AMIGA_KEY_TOP: amiga_list_move(l, (int16_t) -l->count); break;
  case AMIGA_KEY_BOTTOM: amiga_list_move(l, (int16_t) l->count); break;
  case AMIGA_KEY_PARENT:
    if (amiga_launch_parent(&launch))
      launch_refresh();
    return 0;
  case AMIGA_KEY_ACTIVATE:
    if (l->selected == AMIGA_LIST_NONE)
      return 0;
    *quit = launch_activate(l->selected);
    return *quit;
  case AMIGA_KEY_CANCEL:
    return 1;
  default:
    return 0;
  }
  launch_select(l->selected == AMIGA_LIST_NONE ? 0 : l->selected);
  return 0;
}

/* Returns 1 to close the window; *quit is set to quit Config too. */
static int launch_handle_gadget(struct Gadget *g, struct IntuiMessage *msg,
                                int down, int *quit)
{
  UWORD id = g->GadgetID;

  if (id == LG_PROP) {
    launch_prop_active = (uint8_t) down;
    amiga_list_set_top_from_pot(&launch.list, launch_pi.VertPot);
    launch_paint_rows();
    return 0;
  }
  if (id == LG_LIST) {
    if (down)
      *quit = launch_list_click(msg);
    return *quit;
  }
  if (down)
    return 0;
  switch (id) {
  case LG_ARGS:   /* Return in Arguments runs the selected program */
  case LG_RUN:
    *quit = launch_run();
    return *quit;
  case LG_CLOSE:
    return 1;
  default:
    return 0;
  }
}

/* Opens the Launch window for the selected drive.  Returns 1 when Config
 * should quit (Run started its program). */
static int gui_open_launch(void)
{
  static struct Requester main_block;
  struct Window *main_win = win;
  struct Window *lw;
  struct NewWindow nw;
  struct Screen *scr = main_win->WScreen;
  char name[8];
  int quit = 0;
  int done = 0;

  if (gctl->drives.selected == AMIGA_LIST_NONE ||
      !amiga_ctl_drive_window_name(gctl, (uint8_t) gctl->drives.selected, name,
                                   sizeof(name))) {
    gui_paint_status();
    return 0;
  }
  amiga_launch_init(&launch, LAUNCH_ROWS, amiga_launch_dos_scan, NULL);
  busy_begin();
  (void) gui_touch_drive(name);   /* starts the drive's filesystem */
  if (!amiga_launch_open(&launch, name)) {
    busy_end();
    amiga_sprintf(tmp_text, "%s cannot be read (DOS error %ld)", name,
                  amiga_launch_dos_error());
    config_nio_set_status(gctl->state, tmp_text);
    gui_paint_status();
    return 0;
  }
  busy_end();

  launch_do_layout(main_win);
  amiga_list_set_rows(&launch.list, ll.rows);
  launch_make_gadgets();
  memset(launch_args, 0, sizeof(launch_args));
  memset(launch_undo, 0, sizeof(launch_undo));
  launch_prop_active = 0;
  launch_last_index = AMIGA_LIST_NONE;
  launch_note = launch.error ? launch.error : launch_summary();

  memset(&nw, 0, sizeof(nw));
  nw.Width = ll.width;
  nw.Height = ll.height;
  nw.LeftEdge = (WORD) (main_win->LeftEdge + (main_win->Width - nw.Width) / 2);
  nw.TopEdge = (WORD) (main_win->TopEdge + (main_win->Height - nw.Height) / 2);
  if (nw.LeftEdge + nw.Width > scr->Width)
    nw.LeftEdge = (WORD) (scr->Width - nw.Width);
  if (nw.TopEdge + nw.Height > scr->Height)
    nw.TopEdge = (WORD) (scr->Height - nw.Height);
  if (nw.LeftEdge < 0)
    nw.LeftEdge = 0;
  if (nw.TopEdge < 0)
    nw.TopEdge = 0;
  nw.DetailPen = (UBYTE) -1;
  nw.BlockPen = (UBYTE) -1;
  nw.IDCMPFlags = CLOSEWINDOW | GADGETUP | GADGETDOWN | MOUSEMOVE | RAWKEY;
  nw.Flags = WINDOWDRAG | WINDOWDEPTH | WINDOWCLOSE | ACTIVATE |
             SMART_REFRESH | NOCAREREFRESH;
  nw.FirstGadget = &launch_gad[0];
  amiga_sprintf(tmp_text, "Launch from %s", name);
  nw.Title = (UBYTE *) tmp_text;
  nw.Type = WBENCHSCREEN;

  InitRequester(&main_block);
  (void) Request(&main_block, main_win);
  lw = OpenWindow(&nw);
  if (!lw) {
    EndRequest(&main_block, main_win);
    config_nio_set_status(gctl->state, "Unable to open the Launch window");
    gui_paint_status();
    return 0;
  }
  if (font)
    SetFont(lw->RPort, font);
  win = lw;
  launch_paint();

  while (!done) {
    struct IntuiMessage *msg;

    WaitPort(lw->UserPort);
    while ((msg = (struct IntuiMessage *) GetMsg(lw->UserPort)) != NULL) {
      ULONG cls = msg->Class;
      UWORD code = msg->Code;
      UWORD qual = msg->Qualifier;
      struct Gadget *g = (struct Gadget *) msg->IAddress;
      struct IntuiMessage copy = *msg;

      ReplyMsg((struct Message *) msg);
      if (done)
        continue;
      if (cls == CLOSEWINDOW)
        done = 1;
      else if (cls == GADGETDOWN)
        done = launch_handle_gadget(g, &copy, 1, &quit);
      else if (cls == GADGETUP)
        done = launch_handle_gadget(g, &copy, 0, &quit);
      else if (cls == MOUSEMOVE && launch_prop_active) {
        amiga_list_set_top_from_pot(&launch.list, launch_pi.VertPot);
        launch_paint_rows();
      } else if (cls == RAWKEY)
        done = launch_handle_key(code, qual, &quit);
    }
  }
  win = main_win;
  CloseWindow(lw);
  EndRequest(&main_block, main_win);
  gui_paint_status();
  return quit;
}

/* ---- Actions ------------------------------------------------------------- */

/* Destructive actions ask first, before the window is marked busy. */
static int gui_confirm_action(uint8_t action)
{
  switch (action) {
  case ACT_HOST_REMOVE:
    return confirm("Remove this host?");
  case ACT_SLOT_CLEAR:
    return confirm("Clear this catalogue slot?");
  case ACT_DRIVE_EJECT:
    if (gctl->drives.selected == AMIGA_LIST_NONE)
      return 1;
    amiga_sprintf(tmp_text, "Eject %s?",
            amiga_drive_label((uint8_t) gctl->drives.selected, gctl->kick13));
    return confirm(tmp_text);
  case ACT_ADD_COMMIT: {
    uint8_t slot = (uint8_t) gctl->slots.selected;
    const config_nio_slot_t *old;

    if (gctl->slots.selected == AMIGA_LIST_NONE ||
        !amiga_ctl_add_replaces(gctl, slot))
      return 1;
    old = amiga_ctl_slot(gctl, slot);
    amiga_sprintf(tmp_text, "Slot %u holds %.40s.\nReplace it with %.40s?",
                  (unsigned) slot, old ? old->uri : "?", gctl->mount_name);
    return confirm(tmp_text);
  }
  case ACT_MOUNT_COMMIT:
    if (gctl->drives.selected == AMIGA_LIST_NONE ||
        !amiga_ctl_drive_mounted(gctl, (uint8_t) gctl->drives.selected))
      return 1;
    amiga_sprintf(tmp_text, "Replace the disk in %s\nwith %.40s?",
            amiga_drive_label((uint8_t) gctl->drives.selected, gctl->kick13),
            gctl->mount_name);
    return confirm(tmp_text);
  default:
    return 1;
  }
}

static int gui_touch_drive(const char *name);

/* ---- Copy a file ------------------------------------------------------- */

/* Takes the window's pending messages during a copy.  Only Cancel (the
 * button, Esc or the close gadget) does anything. */
static void copy_drain(void)
{
  struct IntuiMessage *msg;

  while ((msg = (struct IntuiMessage *) GetMsg(win->UserPort)) != NULL) {
    ULONG cls = msg->Class;
    UWORD code = msg->Code;
    UWORD qual = msg->Qualifier;
    struct Gadget *g = (struct Gadget *) msg->IAddress;

    ReplyMsg((struct Message *) msg);
    if (cls == CLOSEWINDOW ||
        (cls == GADGETUP &&
         g->GadgetID == GID_BTN0 + AMIGA_BUTTON_COUNT - 1) ||
        (cls == RAWKEY && amiga_key_from_raw(code, qual) == AMIGA_KEY_CANCEL))
      copy_cancelled = 1;
  }
}

static int copy_poll(void *ctx)
{
  (void) ctx;
  copy_drain();
  gui_paint_status();
  return copy_cancelled;
}

/* The window stays unblocked, so no busy requester: copy_drain ignores
 * everything but Cancel, and the menus are off meanwhile. */
static uint8_t gui_copy_run(uint8_t overwrite)
{
  uint8_t rc;

  copying = 1;
  copy_cancelled = 0;
  if (menus_attached)
    ClearMenuStrip(win);
  amiga_sprintf(tmp_text, "Copying %.24s... (Esc cancels)", gctl->copy_name);
  config_nio_set_status(gctl->state, tmp_text);
  gui_paint_buttons();
  gui_paint_status();
  rc = amiga_ctl_copy_paste(gctl, overwrite, copy_poll, NULL);
  /* A Cancel that came too late must not reach the main loop, where Esc
   * would quit. */
  copy_drain();
  if (menus_attached)
    (void) SetMenuStrip(win, &menus[0]);
  copying = 0;
  return rc;
}

static void gui_paste(void)
{
  /* Without a mark or a Browse listing the controller only says why. */
  if (!gctl->copy_uri[0] || gctl->page != AMIGA_PAGE_BROWSE ||
      !gctl->browse_open) {
    (void) amiga_ctl_copy_paste(gctl, 0, NULL, NULL);
    return;
  }
  if (gui_copy_run(0) != CONFIG_NIO_COPY_EXISTS)
    return;
  amiga_sprintf(tmp_text, "%.39s is already here.\nReplace it?",
                gctl->copy_name);
  if (confirm(tmp_text))
    (void) gui_copy_run(1);
}

static void gui_do_action(uint8_t action)
{
  uint8_t old_page = gctl->page;
  uint8_t slot;

  if (!gui_confirm_action(action))
    return;
  if (action == ACT_BROWSE_PASTE) {
    gui_paste();
    gui_after_action(old_page);
    return;
  }
  busy_begin();
  switch (action) {
  case ACT_HOST_BROWSE:
    (void) amiga_ctl_browse_open(gctl);
    break;
  case ACT_HOST_ADD:
    (void) amiga_ctl_host_add(gctl, (const char *) edit_buf);
    break;
  case ACT_HOST_REPLACE:
    (void) amiga_ctl_host_replace(gctl, (const char *) edit_buf);
    break;
  case ACT_HOST_REMOVE:
    (void) amiga_ctl_host_remove(gctl);
    break;
  case ACT_HOST_UP:
    (void) amiga_ctl_host_move(gctl, -1);
    break;
  case ACT_HOST_DOWN:
    (void) amiga_ctl_host_move(gctl, 1);
    break;
  case ACT_BROWSE_OPEN:
    (void) amiga_ctl_browse_activate(gctl);
    break;
  case ACT_BROWSE_PARENT:
    (void) amiga_ctl_browse_parent(gctl);
    break;
  case ACT_BROWSE_REFRESH:
    if (gctl->browse_open)
      (void) amiga_ctl_browse_reread(gctl);
    else
      (void) amiga_ctl_browse_open(gctl);
    break;
  case ACT_BROWSE_MOUNT:
    if (amiga_ctl_mount_begin_browse(gctl))
      set_ro(1);
    break;
  case ACT_BROWSE_ADD:
    /* All 256 slots, the cursor on the image's slot, else the first
     * empty one; RO is ticked as for Mount. */
    if (amiga_ctl_add_begin(gctl)) {
      set_ro(1);
      amiga_typeahead_reset(&slot_typing);
    }
    break;
  case ACT_BROWSE_COPY:
    (void) amiga_ctl_copy_mark(gctl);
    break;
  case ACT_ADD_COMMIT:
    if (gctl->slots.selected != AMIGA_LIST_NONE)
      (void) amiga_ctl_add_commit(gctl, (uint8_t) gctl->slots.selected,
                                  (uint8_t) read_ro());
    break;
  case ACT_ADD_CANCEL:
    amiga_ctl_add_cancel(gctl);
    break;
  case ACT_SLOT_SET:
    if (read_slot(&slot) &&
        amiga_ctl_slot_set(gctl, slot, (const char *) edit_buf,
                           (uint8_t) read_ro()))
      catalogue_reselect(slot);
    break;
  case ACT_SLOT_CLEAR:
    if (read_slot(&slot) && amiga_ctl_slot_clear(gctl, slot))
      catalogue_reselect(slot);
    break;
  case ACT_SLOT_MOUNT:
    if (read_slot(&slot) && amiga_ctl_mount_begin_slot(gctl, slot))
      set_ro(1);
    break;
  case ACT_MOUNT_COMMIT:
    if (gctl->drives.selected != AMIGA_LIST_NONE) {
      uint8_t unit = (uint8_t) gctl->drives.selected;

      gui_pending(unit, "Mounting", gctl->mount_name);
      /* Touch the drive so its disk icon appears, like a floppy. */
      if (amiga_ctl_mount_commit(gctl, unit, (uint8_t) read_ro()))
        (void) gui_touch_drive(amiga_drive_label(unit, gctl->kick13));
    }
    break;
  case ACT_MOUNT_CANCEL:
    amiga_ctl_mount_cancel(gctl);
    break;
  case ACT_HELP_CONTENTS:
    amiga_ctl_help_open(gctl, AMIGA_HELP_CONTENTS);
    break;
  case ACT_HELP_PREV:
    amiga_ctl_help_step(gctl, -1);
    break;
  case ACT_HELP_NEXT:
    amiga_ctl_help_step(gctl, 1);
    break;
  case ACT_HELP_CLOSE:
    amiga_ctl_help_close(gctl);
    break;
  case ACT_DRIVE_EJECT:
    if (gctl->drives.selected != AMIGA_LIST_NONE) {
      gui_pending((uint8_t) gctl->drives.selected, "Ejecting", NULL);
      (void) amiga_ctl_drive_eject(gctl, (uint8_t) gctl->drives.selected);
    }
    break;
  case ACT_DRIVE_REMOUNT:
    if (gctl->drives.selected != AMIGA_LIST_NONE) {
      uint8_t unit = (uint8_t) gctl->drives.selected;

      gui_pending(unit, "Mounting", NULL);
      if (amiga_ctl_drive_remount(gctl, unit))
        (void) gui_touch_drive(amiga_drive_label(unit, gctl->kick13));
    }
    break;
  default:
    break;
  }
  pending_tile = -1;
  busy_end();
  gui_after_action(old_page);
}

/* A freshly mounted drive's filesystem only starts when something uses
 * the drive; until then Workbench has no volume or disk icon for it.
 * Locking the root starts it, as inserting a floppy would. */
static int gui_touch_drive(const char *name)
{
  struct Process *me = (struct Process *) FindTask(NULL);
  APTR old_window = me->pr_WindowPtr;
  BPTR lock;

  /* A volume DOS has not validated yet would raise a "Please insert
   * volume" requester that nothing else answers; fail quietly instead. */
  me->pr_WindowPtr = (APTR) -1;
  lock = Lock((CONST_STRPTR) name, SHARED_LOCK);
  me->pr_WindowPtr = old_window;
  if (!lock)
    return 0;
  UnLock(lock);
  return 1;
}

/* Only workbench.library V44 (Workbench 3.5) and later can open a drive's
 * window; without it Return on a drive opens the Launch window instead. */
static int gui_have_drive_windows(void)
{
  struct Library *wb = OpenLibrary((CONST_STRPTR) "workbench.library", 44);

  if (!wb)
    return 0;
  CloseLibrary(wb);
  return 1;
}

/* Opens a mounted drive the way double-clicking its disk icon does.  Only
 * workbench.library V44 (Workbench 3.5) and later can be asked to. */
static void gui_open_drive_window(void)
{
  char name[8];

  if (gctl->drives.selected == AMIGA_LIST_NONE ||
      !amiga_ctl_drive_window_name(gctl, (uint8_t) gctl->drives.selected,
                                   name, sizeof(name))) {
    gui_paint_status();
    return;
  }
  strcpy(tmp_text, "Opening drive windows needs Workbench 3.5 or later");
  WorkbenchBase = OpenLibrary((CONST_STRPTR) "workbench.library", 44);
  if (WorkbenchBase) {
    int tries;
    int opened = 0;

    busy_begin();
    if (gui_touch_drive(name)) {
      /* Workbench notices a newly started volume on its own schedule
       * (measured at over 2 seconds on WB3.2); wait up to 10 seconds. */
      for (tries = 0; tries < 50 && !opened; tries++) {
        opened = OpenWorkbenchObjectA((CONST_STRPTR) name, NULL) != 0;
        if (!opened)
          Delay(10);
      }
    }
    busy_end();
    if (opened)
      amiga_sprintf(tmp_text, "Opened %s on Workbench", name);
    else
      amiga_sprintf(tmp_text, "Workbench could not open %s", name);
    CloseLibrary(WorkbenchBase);
    WorkbenchBase = NULL;
  }
  config_nio_set_status(gctl->state, tmp_text);
  gui_paint_status();
}

static void gui_open_help(uint8_t topic)
{
  uint8_t old_page = gctl->page;

  amiga_ctl_help_open(gctl, topic);
  gui_after_action(old_page);
}

/* Return / double-click: the page's primary action. */
static void gui_activate(void)
{
  switch (gctl->page) {
  case AMIGA_PAGE_HELP:
    if (gctl->help_topic == AMIGA_HELP_CONTENTS &&
        gctl->help.selected != AMIGA_LIST_NONE)
      gui_open_help((uint8_t) (gctl->help.selected + 1));
    break;
  case AMIGA_PAGE_HOSTS:
    gui_do_action(ACT_HOST_BROWSE);
    break;
  case AMIGA_PAGE_BROWSE: {
    amiga_list_t *l = &gctl->entries;
    config_nio_entry_t *e = l->selected == AMIGA_LIST_NONE
                              ? NULL
                              : amiga_ctl_browse_row_entry(gctl, l->selected);

    /* Drawers and ".." open; image files go straight to the mount
     * picker. */
    if (e && !(e->is_dir & CONFIG_NIO_ENTRY_FLAG_DIR))
      gui_do_action(ACT_BROWSE_MOUNT);
    else
      gui_do_action(ACT_BROWSE_OPEN);
    break;
  }
  case AMIGA_PAGE_CATALOGUE:
    gui_do_action(ACT_SLOT_MOUNT);
    break;
  case AMIGA_PAGE_MOUNT:
    gui_do_action(ACT_MOUNT_COMMIT);
    break;
  case AMIGA_PAGE_ADD:
    gui_do_action(ACT_ADD_COMMIT);
    break;
  case AMIGA_PAGE_DRIVES:
    /* A saved drive that is not mounted yet is mounted again first. */
    if (gctl->drives.selected != AMIGA_LIST_NONE &&
        amiga_ctl_drive_state(gctl, (uint8_t) gctl->drives.selected) ==
          AMIGA_DRIVE_SAVED)
      gui_do_action(ACT_DRIVE_REMOUNT);
    else if (gui_have_drive_windows())
      gui_open_drive_window();
    else if (gui_open_launch())
      launch_quit_req = 1;
    break;
  default:
    break;
  }
}

static void gui_select(uint16_t index)
{
  amiga_list_select(page_list(), index);
  gui_sync_editors();
  gui_paint_rows();
  if (gctl->page == AMIGA_PAGE_MOUNT || gctl->page == AMIGA_PAGE_ADD)
    gui_paint_buttons();
  update_prop();
}

static void gui_list_click(struct IntuiMessage *msg)
{
  amiga_rect_t in = list_interior();
  uint16_t index;

  if (tiles_on()) {
    uint8_t t;

    if (!amiga_tiles_hit(&tiles, msg->MouseX, msg->MouseY, &t))
      return;
    index = t;
  } else if (!amiga_list_hit(page_list(), (int16_t) (msg->MouseY - in.top),
                             layout.row_h, &index)) {
    return;
  }
  if (index == last_index &&
      DoubleClick(last_secs, last_micros, msg->Seconds, msg->Micros)) {
    last_index = AMIGA_LIST_NONE;
    gui_select(index);
    gui_activate();
    return;
  }
  last_index = index;
  last_secs = msg->Seconds;
  last_micros = msg->Micros;
  gui_select(index);
}

/* The page button for the current page. */
static uint8_t current_tab(void)
{
  uint8_t page = gctl->page == AMIGA_PAGE_HELP ? gctl->help_return
                                               : gctl->page;
  uint8_t i;

  if (page == AMIGA_PAGE_MOUNT || page == AMIGA_PAGE_ADD)
    page = gctl->mount_return;

  for (i = 0; i < AMIGA_TAB_COUNT; i++) {
    if (tab_pages[i] == page)
      return i;
  }
  return 0;
}

/* Returns 1 when the user asked to quit. */
static int gui_handle_key(UWORD code, UWORD qualifier, ULONG secs,
                          ULONG micros)
{
  amiga_list_t *l = page_list();
  amiga_key_t key = amiga_key_from_raw(code, qualifier);
  int digit = amiga_digit_from_raw(code);

  /* On the slot list, typing a number jumps to that slot. */
  if (gctl->page == AMIGA_PAGE_ADD && digit >= 0) {
    gui_select(amiga_typeahead_feed(&slot_typing, (uint8_t) digit,
                                    (uint32_t) (secs * 1000UL + micros / 1000UL),
                                    AMIGA_CAT_SLOTS - 1));
    return 0;
  }

  /* On the drive tiles the cursor keys move across the grid. */
  if (tiles_on() && (key == AMIGA_KEY_UP || key == AMIGA_KEY_DOWN ||
                     key == AMIGA_KEY_LEFT || key == AMIGA_KEY_RIGHT)) {
    gui_select(amiga_tiles_step(l->selected,
                                key == AMIGA_KEY_RIGHT ? 1 :
                                key == AMIGA_KEY_LEFT ? -1 : 0,
                                key == AMIGA_KEY_DOWN ? 1 :
                                key == AMIGA_KEY_UP ? -1 : 0));
    return 0;
  }

  /* A help topic has no selection: the movement keys scroll the text. */
  if (gctl->page == AMIGA_PAGE_HELP &&
      gctl->help_topic != AMIGA_HELP_CONTENTS) {
    int32_t max_top = l->count > l->rows ? l->count - l->rows : 0;
    int32_t top = l->top;

    switch (key) {
    case AMIGA_KEY_UP: top -= 1; break;
    case AMIGA_KEY_DOWN: top += 1; break;
    case AMIGA_KEY_PAGE_UP: top -= l->rows; break;
    case AMIGA_KEY_PAGE_DOWN: top += l->rows; break;
    case AMIGA_KEY_TOP: top = 0; break;
    case AMIGA_KEY_BOTTOM: top = max_top; break;
    default: goto not_scroll;
    }
    l->top = (uint16_t) (top < 0 ? 0 : (top > max_top ? max_top : top));
    gui_paint_rows();
    update_prop();
    return 0;
  }
not_scroll:
  switch (key) {
  case AMIGA_KEY_UP:
    amiga_list_move(l, -1);
    break;
  case AMIGA_KEY_DOWN:
    amiga_list_move(l, 1);
    break;
  case AMIGA_KEY_PAGE_UP:
    amiga_list_move(l, (int16_t) -layout.list_rows);
    break;
  case AMIGA_KEY_PAGE_DOWN:
    amiga_list_move(l, (int16_t) layout.list_rows);
    break;
  case AMIGA_KEY_TOP:
    amiga_list_move(l, (int16_t) -l->count);
    break;
  case AMIGA_KEY_BOTTOM:
    amiga_list_move(l, (int16_t) l->count);
    break;
  case AMIGA_KEY_ACTIVATE:
    gui_activate();
    return 0;
  case AMIGA_KEY_PARENT:
    if (gctl->page == AMIGA_PAGE_BROWSE)
      gui_do_action(ACT_BROWSE_PARENT);
    return 0;
  case AMIGA_KEY_COPY:
    if (gctl->page == AMIGA_PAGE_BROWSE)
      gui_do_action(ACT_BROWSE_COPY);
    return 0;
  case AMIGA_KEY_PASTE:
    if (gctl->page == AMIGA_PAGE_BROWSE)
      gui_do_action(ACT_BROWSE_PASTE);
    return 0;
  case AMIGA_KEY_CANCEL:
    if (gctl->page == AMIGA_PAGE_MOUNT) {
      gui_do_action(ACT_MOUNT_CANCEL);
      return 0;
    }
    if (gctl->page == AMIGA_PAGE_ADD) {
      gui_do_action(ACT_ADD_CANCEL);
      return 0;
    }
    if (gctl->page == AMIGA_PAGE_HELP) {
      gui_do_action(ACT_HELP_CLOSE);
      return 0;
    }
    return 1;
  case AMIGA_KEY_HELP:
    gui_open_help(AMIGA_HELP_CONTENTS);
    return 0;
  case AMIGA_KEY_NEXT_PAGE:
    gui_set_page(tab_pages[(current_tab() + 1) % AMIGA_TAB_COUNT]);
    return 0;
  case AMIGA_KEY_PREV_PAGE:
    gui_set_page(tab_pages[(current_tab() + AMIGA_TAB_COUNT - 1) %
                           AMIGA_TAB_COUNT]);
    return 0;
  default:
    return 0;
  }
  gui_sync_editors();
  gui_paint_rows();
  if (gctl->page == AMIGA_PAGE_MOUNT || gctl->page == AMIGA_PAGE_ADD)
    gui_paint_buttons();
  update_prop();
  return 0;
}

/* Returns 1 when the user asked to quit. */
static int gui_handle_gadget(struct Gadget *g, struct IntuiMessage *msg,
                             int down)
{
  UWORD id = g->GadgetID;

  if (id == GID_PROP) {
    prop_active = (uint8_t) down;
    amiga_list_set_top_from_pot(page_list(), prop_pi.VertPot);
    gui_paint_rows();
    return 0;
  }
  if (id == GID_LIST) {
    if (down)
      gui_list_click(msg);
    return 0;
  }
  if (down)
    return 0;
  if (id < GID_TAB0 + AMIGA_TAB_COUNT) {
    gui_set_page(tab_pages[id - GID_TAB0]);
  } else if (id >= GID_BTN0 && id < GID_COUNT) {
    uint8_t action = page_buttons[gctl->page][id - GID_BTN0].action;

    if (action == ACT_BROWSE_COPY && gctl->copy_uri[0])
      action = ACT_BROWSE_PASTE;
    if (action == ACT_DRIVE_LAUNCH)
      return gui_open_launch();
    if (action != ACT_NONE)
      gui_do_action(action);
  } else if (id == GID_RO) {
    paint_checkbox();
  } else if (id == GID_SLOT && gctl->page == AMIGA_PAGE_CATALOGUE) {
    uint8_t slot;
    int idx;

    /* Return in Slot selects that slot when it holds an image; an empty
     * one stays typed in for Set. */
    if (read_slot(&slot) && (idx = amiga_ctl_catalogue_index(gctl, slot)) >= 0)
      gui_select((uint16_t) idx);
    else
      gui_paint_status();
  }
  return 0;
}

/* ---- Menus ------------------------------------------------------------- */

static void make_item(struct MenuItem *item, struct IntuiText *text,
                      const char *label, WORD top, WORD width, UWORD flags,
                      LONG exclude, BYTE key)
{
  make_itext(text, (WORD) ((flags & CHECKIT) ? CHECKWIDTH : 2), 1, label,
             NULL);
  text->FrontPen = 0;
  memset(item, 0, sizeof(*item));
  item->TopEdge = top;
  item->Width = width;
  item->Height = 10;
  item->Flags = (UWORD) (ITEMTEXT | ITEMENABLED | HIGHCOMP | flags);
  item->MutualExclude = exclude;
  item->ItemFill = (APTR) text;
  item->Command = key;
}

static void gui_make_menus(void)
{
  WORD w;
  uint8_t i;
  const config_nio_prefs_t *p = &gctl->state->prefs;

  w = (WORD) (12 * FONT_W + COMMWIDTH + 8);
  for (i = 0; i < 2; i++) {
    make_item(&project_items[i], &menu_text[i], project_labels[i],
              (WORD) (i * 10), w, COMMSEQ, 0, project_keys[i]);
    project_items[i].NextItem = i + 1 < 2 ? &project_items[i + 1] : NULL;
  }
  w = (WORD) (11 * FONT_W + COMMWIDTH + 8);
  for (i = 0; i < EDIT_COUNT; i++) {
    make_item(&edit_items[i], &menu_text[7 + i], edit_labels[i],
              (WORD) (i * 10), w, (UWORD) (edit_keys[i] ? COMMSEQ : 0), 0,
              edit_keys[i]);
    edit_items[i].NextItem = i + 1 < EDIT_COUNT ? &edit_items[i + 1] : NULL;
  }
  w = (WORD) (14 * FONT_W + CHECKWIDTH + 8);
  for (i = 0; i < 4; i++) {
    UWORD checked = 0;

    if ((i == 0 && p->date_format != CONFIG_NIO_PREF_DATE_YDM) ||
        (i == 1 && p->date_format == CONFIG_NIO_PREF_DATE_YDM) ||
        (i == 2 && p->size_format != CONFIG_NIO_PREF_SIZE_COMPACT) ||
        (i == 3 && p->size_format == CONFIG_NIO_PREF_SIZE_COMPACT))
      checked = CHECKED;
    make_item(&settings_items[i], &menu_text[2 + i], settings_labels[i],
              (WORD) (i * 10), w, (UWORD) (CHECKIT | checked),
              (LONG) (1L << (i ^ 1)), 0);
    settings_items[i].NextItem = &settings_items[i + 1];
  }
  make_item(&settings_items[SETTINGS_CONFIGURE], &menu_text[6],
            settings_labels[SETTINGS_CONFIGURE], (WORD) (4 * 10), w, 0, 0, 0);
  /* Help menu: Contents (Right-Amiga-H), then every topic. */
  w = (WORD) (22 * FONT_W + COMMWIDTH + 8);
  for (i = 0; i < AMIGA_HELP_TOPICS; i++) {
    make_item(&help_items[i], &menu_text[7 + EDIT_COUNT + i],
              amiga_help_title(i),
              (WORD) (i * 10), w, (UWORD) (i == 0 ? COMMSEQ : 0), 0,
              (BYTE) (i == 0 ? 'H' : 0));
    help_items[i].NextItem = i + 1 < AMIGA_HELP_TOPICS ? &help_items[i + 1]
                                                       : NULL;
  }
  memset(menus, 0, sizeof(menus));
  menus[MENU_PROJECT].NextMenu = &menus[MENU_EDIT];
  menus[MENU_PROJECT].LeftEdge = 0;
  menus[MENU_PROJECT].Width = 8 * FONT_W;
  menus[MENU_PROJECT].Height = 10;
  menus[MENU_PROJECT].Flags = MENUENABLED;
  menus[MENU_PROJECT].MenuName = (APTR) "Project";
  menus[MENU_PROJECT].FirstItem = &project_items[0];
  menus[MENU_EDIT].NextMenu = &menus[MENU_SETTINGS];
  menus[MENU_EDIT].LeftEdge = 9 * FONT_W;
  menus[MENU_EDIT].Width = 5 * FONT_W;
  menus[MENU_EDIT].Height = 10;
  menus[MENU_EDIT].Flags = MENUENABLED;
  menus[MENU_EDIT].MenuName = (APTR) "Edit";
  menus[MENU_EDIT].FirstItem = &edit_items[0];
  menus[MENU_SETTINGS].NextMenu = &menus[MENU_HELP];
  menus[MENU_SETTINGS].LeftEdge = 15 * FONT_W;
  menus[MENU_SETTINGS].Width = 9 * FONT_W;
  menus[MENU_SETTINGS].Height = 10;
  menus[MENU_SETTINGS].Flags = MENUENABLED;
  menus[MENU_SETTINGS].MenuName = (APTR) "Settings";
  menus[MENU_SETTINGS].FirstItem = &settings_items[0];
  menus[MENU_HELP].LeftEdge = 25 * FONT_W;
  menus[MENU_HELP].Width = 5 * FONT_W;
  menus[MENU_HELP].Height = 10;
  menus[MENU_HELP].Flags = MENUENABLED;
  menus[MENU_HELP].MenuName = (APTR) "Help";
  menus[MENU_HELP].FirstItem = &help_items[0];
  menus_attached = SetMenuStrip(win, &menus[0]) ? 1 : 0;
}

/* Returns 1 when the user asked to quit. */
static int gui_handle_menu(UWORD code)
{
  int quit = 0;
  int settings = 0;
  int configure = 0;
  uint8_t edit = ACT_NONE;

  while (code != MENUNULL) {
    struct MenuItem *item = ItemAddress(&menus[0], code);

    if (!item)
      break;
    if (MENUNUM(code) == MENU_PROJECT) {
      if (ITEMNUM(code) == 0)
        about();
      else
        quit = 1;
    } else if (MENUNUM(code) == MENU_EDIT) {
      if (ITEMNUM(code) == EDIT_FORGET) {
        amiga_ctl_copy_drop(gctl);
        gui_after_action(gctl->page);
      } else {
        edit = ITEMNUM(code) == EDIT_COPY ? ACT_BROWSE_COPY : ACT_BROWSE_PASTE;
      }
    } else if (MENUNUM(code) == MENU_SETTINGS) {
      if (ITEMNUM(code) == SETTINGS_CONFIGURE)
        configure = 1;
      else
        settings = 1;
    } else if (MENUNUM(code) == MENU_HELP) {
      gui_open_help((uint8_t) ITEMNUM(code));
    }
    code = item->NextSelect;
  }
  /* After the walk: a paste takes the menus down while it runs. */
  if (edit != ACT_NONE && !quit)
    gui_do_action(edit);
  if (settings) {
    uint8_t date = (settings_items[1].Flags & CHECKED)
                   ? CONFIG_NIO_PREF_DATE_YDM : CONFIG_NIO_PREF_DATE_YMD;
    uint8_t size = (settings_items[3].Flags & CHECKED)
                   ? CONFIG_NIO_PREF_SIZE_COMPACT : CONFIG_NIO_PREF_SIZE_FULL;

    busy_begin();
    (void) amiga_ctl_set_prefs(gctl, date, size);
    busy_end();
    gui_paint_rows();
    gui_paint_status();
  }
  if (configure && !quit)
    quit = gui_open_config();
  return quit;
}

/* ---- Script mode ----------------------------------------------------------- */

static void script_out(const char *line, void *ctx)
{
  fputs(line, (FILE *) ctx);
  fputc('\n', (FILE *) ctx);
}

static int gui_run_script(const amiga_options_t *opts)
{
  static char line[CONFIG_NIO_URI_MAX + 64];
  FILE *in;
  FILE *out;
  unsigned ok = 0;
  unsigned err = 0;

  in = fopen(opts->script, "r");
  out = fopen(opts->result, "w");
  if (!in || !out) {
    if (in)
      fclose(in);
    if (out)
      fclose(out);
    amiga_gui_fatal("Unable to open the SCRIPT or RESULT file.");
    return 20;
  }
  while (fgets(line, sizeof(line), in)) {
    uint16_t ticks = 0;
    char *nl = strchr(line, '\n');
    int rc;

    if (nl)
      *nl = 0;
    fputs("> ", out);
    fputs(line, out);
    fputc('\n', out);
    busy_begin();
    rc = amiga_script_line(gctl, line, script_out, out, &ticks);
    busy_end();
    gui_set_page(gctl->page);
    if (rc == AMIGA_SCRIPT_QUIT)
      break;
    if (rc == AMIGA_SCRIPT_WAIT)
      Delay(ticks);
    else if (rc == AMIGA_SCRIPT_ERR)
      err++;
    else if (line[0] && line[0] != ';')
      ok++;
  }
  amiga_sprintf(tmp_text, "SCRIPT DONE ok=%u err=%u\n", ok, err);
  fputs(tmp_text, out);
  fclose(out);
  fclose(in);
  return err ? 5 : 0;
}

/* ---- Window lifecycle ------------------------------------------------------ */

static void compute_layout(const struct Screen *scr, uint8_t bl, uint8_t bt,
                           uint8_t br, uint8_t bb, int *ok)
{
  amiga_layout_in_t in;

  in.screen_w = (uint16_t) scr->Width;
  in.screen_h = (uint16_t) scr->Height;
  in.border_l = bl;
  in.border_t = bt;
  in.border_r = br;
  in.border_b = bb;
  in.font_w = FONT_W;
  in.font_h = FONT_H;
  in.gadget_font_h = (uint8_t) (scr->Font ? scr->Font->ta_YSize : FONT_H);
  in.logo_w = AMIGA_LOGO_W;
  in.logo_h = AMIGA_LOGO_H;
  *ok = amiga_layout_compute(&in, &layout);
}

static void load_theme(void)
{
  /* Kickstart 1.x has no DrawInfo and different pens from 2.0+; pick them
   * by the running Intuition. */
  amiga_theme_for_version(&theme,
                          (uint16_t) IntuitionBase->LibNode.lib_Version);
  new_look = 0;
  if (IntuitionBase->LibNode.lib_Version >= 36) {
    struct DrawInfo *dri = GetScreenDrawInfo(win->WScreen);

    new_look = 1;
    if (dri) {
      amiga_theme_from_pens(&theme, dri->dri_Pens, dri->dri_NumPens);
      FreeScreenDrawInfo(win->WScreen, dri);
    }
  }
}

static void wait_newsize(void)
{
  struct IntuiMessage *msg;
  int done = 0;

  while (!done) {
    WaitPort(win->UserPort);
    while ((msg = (struct IntuiMessage *) GetMsg(win->UserPort)) != NULL) {
      if (msg->Class == NEWSIZE)
        done = 1;
      ReplyMsg((struct Message *) msg);
    }
  }
}

static int gui_open(void)
{
  struct Screen wb;
  struct NewWindow nw;
  int ok;

  if (!GetScreenData((APTR) &wb, sizeof(wb), WBENCHSCREEN, NULL))
    return 0;
  compute_layout(&wb, (uint8_t) wb.WBorLeft,
                 (uint8_t) (wb.WBorTop + (wb.Font ? wb.Font->ta_YSize : 8) + 1),
                 (uint8_t) wb.WBorRight, (uint8_t) wb.WBorBottom, &ok);
  if (!ok) {
    amiga_gui_fatal("The Workbench screen is too small.\n"
                    "FujiNet Config needs 640x200.");
    return 0;
  }

  memset(&nw, 0, sizeof(nw));
  nw.LeftEdge = (WORD) ((wb.Width - layout.win_w) / 2);
  nw.TopEdge = (WORD) ((wb.Height - layout.win_h) / 2);
  nw.Width = (WORD) layout.win_w;
  nw.Height = (WORD) layout.win_h;
  nw.DetailPen = (UBYTE) -1;
  nw.BlockPen = (UBYTE) -1;
  nw.IDCMPFlags = CLOSEWINDOW | GADGETUP | GADGETDOWN | MOUSEMOVE |
                  RAWKEY | MENUPICK | NEWSIZE;
  nw.Flags = WINDOWDRAG | WINDOWDEPTH | WINDOWCLOSE | ACTIVATE |
             SMART_REFRESH | NOCAREREFRESH;
  nw.Title = (UBYTE *) "FujiNet Config";
  nw.Type = WBENCHSCREEN;
  win = OpenWindow(&nw);
  if (!win) {
    amiga_gui_fatal("Unable to open the FujiNet Config window.");
    return 0;
  }

  /* Lay out from the borders the OS actually drew; Kickstarts differ. */
  compute_layout(win->WScreen, (uint8_t) win->BorderLeft,
                 (uint8_t) win->BorderTop, (uint8_t) win->BorderRight,
                 (uint8_t) win->BorderBottom, &ok);
  if (!ok) {
    amiga_gui_fatal("The Workbench screen is too small.\n"
                    "FujiNet Config needs 640x200.");
    return 0;
  }
  if (win->Width != layout.win_w || win->Height != layout.win_h) {
    WORD dx = (WORD) (layout.win_w - win->Width);
    WORD dy = (WORD) (layout.win_h - win->Height);

    if (win->TopEdge + win->Height + dy > win->WScreen->Height)
      MoveWindow(win, 0, (WORD) -(win->TopEdge + win->Height + dy -
                                  win->WScreen->Height));
    SizeWindow(win, dx, dy);
    wait_newsize();
  }

  font = OpenFont(&topaz8);
  if (font)
    SetFont(win->RPort, font);
  load_theme();
  logo_chip = (UWORD *) AllocMem(2 * LOGO_MASK_BYTES, MEMF_CHIP);
  if (logo_chip) {
    CopyMem((APTR) amiga_logo_emblem, logo_chip, LOGO_MASK_BYTES);
    CopyMem((APTR) amiga_logo_text, (UBYTE *) logo_chip + LOGO_MASK_BYTES,
            LOGO_MASK_BYTES);
  }
  glyph_chip = (UWORD *) AllocMem(2 * AMIGA_GLYPH_STRIP_BYTES, MEMF_CHIP);
  if (glyph_chip)
    amiga_glyph_build(glyph_chip,
                      (UWORD *) ((UBYTE *) glyph_chip +
                                 AMIGA_GLYPH_STRIP_BYTES));
  tile_chip = (UWORD *) AllocMem(3 * AMIGA_ICON_STRIP_BYTES, MEMF_CHIP);
  if (tile_chip)
    amiga_icon_build(tile_chip,
                     (UWORD *) ((UBYTE *) tile_chip + AMIGA_ICON_STRIP_BYTES),
                     (UWORD *) ((UBYTE *) tile_chip +
                                2 * AMIGA_ICON_STRIP_BYTES));
  {
    amiga_rect_t panel = layout.list;

    panel.width = (int16_t) (panel.width + layout.scroller.width);
    tiles_ok = (uint8_t) (amiga_tiles_compute(panel, &tiles) && glyph_chip &&
                          (!tiles.big || tile_chip));
  }
  busy_sprite = (UWORD *) AllocMem(sizeof(busy_image), MEMF_CHIP);
  if (busy_sprite)
    CopyMem((APTR) busy_image, busy_sprite, sizeof(busy_image));
  amiga_ctl_set_rows(gctl, layout.list_rows);
  gui_make_gadgets();
  gui_make_menus();
  gui_sync_gadgets();
  return 1;
}

static void gui_close(void)
{
  uint8_t id;

  if (win) {
    if (menus_attached)
      ClearMenuStrip(win);
    menus_attached = 0;
    for (id = 0; id < GID_COUNT; id++)
      detach(id);
    CloseWindow(win);
    win = NULL;
  }
  if (busy_sprite) {
    FreeMem(busy_sprite, sizeof(busy_image));
    busy_sprite = NULL;
  }
  if (logo_chip) {
    FreeMem(logo_chip, 2 * LOGO_MASK_BYTES);
    logo_chip = NULL;
  }
  if (glyph_chip) {
    FreeMem(glyph_chip, 2 * AMIGA_GLYPH_STRIP_BYTES);
    glyph_chip = NULL;
  }
  if (tile_chip) {
    FreeMem(tile_chip, 3 * AMIGA_ICON_STRIP_BYTES);
    tile_chip = NULL;
  }
  tiles_ok = 0;
  if (font) {
    CloseFont(font);
    font = NULL;
  }
}

int amiga_gui_run(amiga_ctl_t *ctl, const amiga_options_t *opts)
{
  struct IntuiMessage *msg;
  int done = 0;
  int rc = 0;

  gctl = ctl;
  if (!gui_open()) {
    amiga_splash_close();
    gui_close();
    return 20;
  }
  gui_sync_editors();
  gui_paint();
  /* The main window now covers the splash, so it can go. */
  amiga_splash_close();

  if (opts->script[0]) {
    rc = gui_run_script(opts);
    gui_close();
    return rc;
  }

  while (!done) {
    WaitPort(win->UserPort);
    while ((msg = (struct IntuiMessage *) GetMsg(win->UserPort)) != NULL) {
      ULONG cls = msg->Class;
      UWORD code = msg->Code;
      UWORD qual = msg->Qualifier;
      struct Gadget *g = (struct Gadget *) msg->IAddress;
      struct IntuiMessage copy = *msg;

      ReplyMsg((struct Message *) msg);
      if (cls == CLOSEWINDOW)
        done = 1;
      else if (cls == GADGETDOWN)
        done |= gui_handle_gadget(g, &copy, 1);
      else if (cls == GADGETUP)
        done |= gui_handle_gadget(g, &copy, 0);
      else if (cls == MOUSEMOVE && prop_active) {
        amiga_list_set_top_from_pot(page_list(), prop_pi.VertPot);
        gui_paint_rows();
      } else if (cls == RAWKEY)
        done |= gui_handle_key(code, qual, copy.Seconds, copy.Micros);
      else if (cls == MENUPICK)
        done |= gui_handle_menu(code);
      if (launch_quit_req)
        done = 1;
    }
  }
  gui_close();
  return rc;
}
