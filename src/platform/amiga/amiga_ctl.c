#include "amiga_ctl.h"
#include "amiga_fmt.h"
#include "amiga_drives.h"
#include "amiga_help.h"
#include "fujinet-nio.h"

static uint8_t cat_io_buf[1024];
static fn_slot_catalog_io_t cat_io = { cat_io_buf, sizeof(cat_io_buf) };

#include <stdio.h>
#include <string.h>

static void status(amiga_ctl_t *ctl, const char *msg)
{
  config_nio_set_status(ctl->state, msg);
}

static void cat_invalidate(amiga_ctl_t *ctl)
{
  ctl->cat_base[0] = AMIGA_CAT_SLOTS;
  ctl->cat_base[1] = AMIGA_CAT_SLOTS;
  ctl->drive_cached = 0;
}

void amiga_ctl_init(amiga_ctl_t *ctl, config_nio_state_t *state,
                    uint8_t kick13, uint8_t rows, amiga_exec_fn exec,
                    void *exec_ctx)
{
  memset(ctl, 0, sizeof(*ctl));
  ctl->state = state;
  ctl->kick13 = kick13;
  ctl->exec = exec;
  ctl->exec_ctx = exec_ctx;
  ctl->fmount = AMIGA_DEFAULT_FMOUNT;
  ctl->fumount = AMIGA_DEFAULT_FUMOUNT;
  cat_invalidate(ctl);
  amiga_list_init(&ctl->hosts, rows);
  amiga_list_init(&ctl->entries, rows);
  amiga_list_init(&ctl->catalogue, rows);
  amiga_list_init(&ctl->slots, rows);
  amiga_list_set_count(&ctl->slots, AMIGA_CAT_SLOTS);
  amiga_list_init(&ctl->drives, rows);
  amiga_list_init(&ctl->help, rows);
  amiga_list_init(&ctl->netinfo, rows);
  amiga_list_set_count(&ctl->netinfo, AMIGA_NET_ROWS);
  amiga_list_init(&ctl->networks, rows);
  amiga_list_set_count(&ctl->hosts, state->host_count);
  amiga_list_set_count(&ctl->drives, AMIGA_DRIVE_COUNT);
}

void amiga_ctl_set_tools(amiga_ctl_t *ctl, const char *fmount,
                         const char *fumount)
{
  ctl->fmount = fmount;
  ctl->fumount = fumount;
}

void amiga_ctl_set_rows(amiga_ctl_t *ctl, uint8_t rows)
{
  amiga_list_set_rows(&ctl->hosts, rows);
  amiga_list_set_rows(&ctl->entries, rows);
  amiga_list_set_rows(&ctl->catalogue, rows);
  amiga_list_set_rows(&ctl->slots, rows);
  amiga_list_set_rows(&ctl->drives, rows);
  amiga_list_set_rows(&ctl->help, rows);
  amiga_list_set_rows(&ctl->netinfo, rows);
  amiga_list_set_rows(&ctl->networks, rows);
}

void amiga_ctl_set_page(amiga_ctl_t *ctl, uint8_t page)
{
  if (page < AMIGA_PAGE_COUNT && page != AMIGA_PAGE_MOUNT &&
      page != AMIGA_PAGE_HELP && page != AMIGA_PAGE_ADD &&
      ctl->page != AMIGA_PAGE_ADD)
    ctl->page = page;
}

static int selected_host(amiga_ctl_t *ctl, uint8_t *index)
{
  if (ctl->hosts.selected == AMIGA_LIST_NONE ||
      ctl->hosts.selected >= ctl->state->host_count) {
    status(ctl, "No host selected");
    return 0;
  }
  *index = (uint8_t) ctl->hosts.selected;
  return 1;
}

static int save_hosts(amiga_ctl_t *ctl, const char *ok)
{
  amiga_list_set_count(&ctl->hosts, ctl->state->host_count);
  if (!config_nio_save_hosts(ctl->state)) {
    status(ctl, "Unable to save hosts");
    return 0;
  }
  status(ctl, ok);
  return 1;
}

int amiga_ctl_host_add(amiga_ctl_t *ctl, const char *uri)
{
  config_nio_state_t *s = ctl->state;

  if (!uri || !uri[0]) {
    status(ctl, "Host is empty");
    return 0;
  }
  if (s->host_count >= CONFIG_NIO_MAX_HOSTS) {
    status(ctl, "Host list is full");
    return 0;
  }
  (void) config_nio_host_set(s, s->host_count, uri);
  s->host_count++;
  amiga_list_set_count(&ctl->hosts, s->host_count);
  amiga_list_select(&ctl->hosts, (uint16_t) (s->host_count - 1));
  return save_hosts(ctl, "Host added");
}

int amiga_ctl_host_replace(amiga_ctl_t *ctl, const char *uri)
{
  uint8_t idx;

  if (!selected_host(ctl, &idx))
    return 0;
  if (!uri || !uri[0]) {
    status(ctl, "Host is empty");
    return 0;
  }
  (void) config_nio_host_set(ctl->state, idx, uri);
  return save_hosts(ctl, "Host updated");
}

int amiga_ctl_host_remove(amiga_ctl_t *ctl)
{
  config_nio_state_t *s = ctl->state;
  uint8_t idx;
  uint8_t i;

  if (!selected_host(ctl, &idx))
    return 0;
  for (i = idx; (uint8_t) (i + 1) < s->host_count; i++)
    strcpy(s->hosts[i], s->hosts[i + 1]);
  s->host_count--;
  s->hosts[s->host_count][0] = 0;
  return save_hosts(ctl, "Host removed");
}

int amiga_ctl_host_move(amiga_ctl_t *ctl, int8_t delta)
{
  static char tmp[CONFIG_NIO_URI_MAX + 1];
  config_nio_state_t *s = ctl->state;
  uint8_t idx;
  uint8_t to;

  if (!selected_host(ctl, &idx))
    return 0;
  if ((delta < 0 && idx == 0) ||
      (delta > 0 && (uint8_t) (idx + 1) >= s->host_count))
    return 0;
  to = (uint8_t) (delta < 0 ? idx - 1 : idx + 1);
  strcpy(tmp, s->hosts[idx]);
  strcpy(s->hosts[idx], s->hosts[to]);
  strcpy(s->hosts[to], tmp);
  amiga_list_select(&ctl->hosts, to);
  return save_hosts(ctl, "Host moved");
}

int amiga_ctl_set_prefs(amiga_ctl_t *ctl, uint8_t date_format,
                        uint8_t size_format)
{
  ctl->state->prefs.date_format = date_format;
  ctl->state->prefs.size_format = size_format;
  if (!config_nio_save_prefs(ctl->state)) {
    status(ctl, "Unable to save settings");
    return 0;
  }
  status(ctl, "Settings saved");
  return 1;
}

static void list_cb(uint8_t is_dir, const char *name, uint32_t size,
                    uint32_t mtime, void *ctx)
{
  config_nio_state_t *s = (config_nio_state_t *) ctx;
  config_nio_entry_t *entry;
  uint16_t n;

  s->entry_total++;
  if (s->entry_count >= CONFIG_NIO_MAX_ENTRIES) {
    s->entries_truncated = 1;
    return;
  }
  entry = &s->entries[s->entry_count++];
  entry->is_dir = is_dir;
  entry->size = size;
  entry->mtime = mtime;
  n = (uint16_t) strlen(name);
  if (n > CONFIG_NIO_NAME_MAX) {
    entry->is_dir |= CONFIG_NIO_ENTRY_FLAG_NAME_TRUNCATED;
    n = CONFIG_NIO_NAME_MAX;
  }
  memcpy(entry->name, name, n);
  entry->name[n] = 0;
}

/* Inside a drawer the first Browse row is "..", the parent drawer. */
static uint16_t parent_rows(amiga_ctl_t *ctl)
{
  return ctl->state->browse_path[0] ? 1 : 0;
}

int amiga_ctl_browse_row_is_parent(amiga_ctl_t *ctl, uint16_t row)
{
  return row == 0 && parent_rows(ctl);
}

/* Entries per ListPages window: a whole number of protocol pages. */
#define BROWSE_WINDOW (CONFIG_NIO_MAX_ENTRIES - (CONFIG_NIO_MAX_ENTRIES % FNSVC_PAGE_SIZE))

static uint8_t page_full;

static void page_cb(uint8_t is_dir, const char *name, uint32_t size,
                    uint32_t mtime, void *ctx)
{
  config_nio_state_t *s = (config_nio_state_t *) ctx;
  config_nio_entry_t *entry;
  uint16_t n;

  if (s->entry_count >= BROWSE_WINDOW) {
    page_full = 1;
    return;
  }
  entry = &s->entries[s->entry_count++];
  entry->is_dir = is_dir;
  entry->size = size;
  entry->mtime = mtime;
  n = (uint16_t) strlen(name);
  if (n > CONFIG_NIO_NAME_MAX) {
    entry->is_dir |= CONFIG_NIO_ENTRY_FLAG_NAME_TRUNCATED;
    n = CONFIG_NIO_NAME_MAX;
  }
  memcpy(entry->name, name, n);
  entry->name[n] = 0;
}

static int browse_uri(amiga_ctl_t *ctl, char *uri, uint16_t cap)
{
  return ctl->browse_host < ctl->state->host_count &&
         config_nio_compose_uri(ctl->state->hosts[ctl->browse_host],
                                ctl->state->browse_path, "", uri, cap);
}

/* Load the window that starts at sorted entry `first` (a multiple of the page
 * size).  Sets entry_total from the device. */
static int browse_load_window(amiga_ctl_t *ctl, uint16_t first, uint8_t reread)
{
  static char uri[FNSVC_MAX_URI + 1];
  config_nio_state_t *s = ctl->state;
  uint32_t total = 0;
  uint32_t pos = first;

  if (!browse_uri(ctl, uri, sizeof(uri))) {
    s->entry_count = 0;
    ctl->browse_fault = 1;
    status(ctl, "Path is too long");
    return 0;
  }
  page_full = 0;
  s->entry_count = 0;
  while (!page_full) {
    uint16_t got = 0;

    if (!fnsvc_list_pages(uri, pos, reread, page_cb, s, &total, &got)) {
      /* A partially filled new window must never be indexed with the old
       * base. Invalidate it so a later access retries the request. */
      s->entry_count = 0;
      ctl->browse_fault = 1;
      amiga_sprintf(ctl->msg, "Browse failed: error %u status %u",
                    (unsigned) fnsvc_last_error(), (unsigned) fnsvc_last_status());
      status(ctl, ctl->msg);
      return 0;
    }
    reread = 0;
    pos += got;
    if (got == 0 || pos >= total)
      break;
  }
  {
    uint32_t limit = 0xFFFFUL - parent_rows(ctl);
    s->entries_truncated = total > limit;
    s->entry_total = (uint16_t) (total > limit ? limit : total);
  }
  ctl->browse_base = first;
  return 1;
}

config_nio_entry_t *amiga_ctl_browse_row_entry(amiga_ctl_t *ctl, uint16_t row)
{
  config_nio_state_t *s = ctl->state;
  uint16_t up = parent_rows(ctl);
  uint16_t e;

  if (row < up)
    return NULL;
  e = (uint16_t) (row - up);
  if (!ctl->browse_paged) {
    if (e >= s->entry_count)
      return NULL;
    return &s->entries[e];
  }
  if (ctl->browse_fault || e >= s->entry_total)
    return NULL;
  if (e < ctl->browse_base || e - ctl->browse_base >= s->entry_count) {
    /* Centre the new window on the row so scrolling either way is smooth. */
    uint16_t first = e > BROWSE_WINDOW / 2
        ? (uint16_t) ((e - BROWSE_WINDOW / 2) & ~(FNSVC_PAGE_SIZE - 1)) : 0;

    if (!browse_load_window(ctl, first, 0))
      return NULL;
    if (e < ctl->browse_base || e - ctl->browse_base >= s->entry_count)
      return NULL;
  }
  return &s->entries[e - ctl->browse_base];
}

int amiga_ctl_browse_refresh(amiga_ctl_t *ctl)
{
  static char uri[FNSVC_MAX_URI + 1];
  config_nio_state_t *s = ctl->state;
  uint8_t reread = ctl->browse_reread;
  int ok;

  ctl->browse_reread = 0;
  ctl->browse_fault = 0;
  s->entry_count = 0;
  s->entry_total = 0;
  s->entries_truncated = 0;
  ctl->browse_base = 0;
  ctl->browse_open = 1;
  amiga_list_set_count(&ctl->entries, 0);
  if (!browse_uri(ctl, uri, sizeof(uri))) {
    status(ctl, "Path is too long");
    return 0;
  }
  /* ListPages first; firmware without it answers Unsupported, and the whole
   * folder is read with the older listing command instead. */
  ctl->browse_paged = 1;
  ok = browse_load_window(ctl, 0, reread);
  if (!ok && fnsvc_last_error() == FNSVC_ERR_UNSUPPORTED) {
    ctl->browse_paged = 0;
    ctl->browse_fault = 0;
    s->entry_count = 0;
    s->entry_total = 0;
    ok = fnsvc_list_directory_flags(uri, list_cb, s);
  }
  if (!ok) {
    s->entry_count = 0;
    s->entry_total = 0;
    /* ".." still leads out of a drawer that cannot be read. */
    amiga_list_set_count(&ctl->entries, parent_rows(ctl));
    amiga_sprintf(ctl->msg, "Browse failed: error %u status %u",
            (unsigned) fnsvc_last_error(), (unsigned) fnsvc_last_status());
    status(ctl, ctl->msg);
    return 0;
  }
  if (ctl->browse_paged) {
    amiga_list_set_count(&ctl->entries,
                         (uint16_t) (s->entry_total + parent_rows(ctl)));
    if (s->entries_truncated) {
      amiga_sprintf(ctl->msg, "Showing the first %u entries", (unsigned) s->entry_total);
      status(ctl, ctl->msg);
    } else
      status(ctl, "Entries loaded");
  } else {
    amiga_list_set_count(&ctl->entries,
                         (uint16_t) (s->entry_count + parent_rows(ctl)));
    if (s->entries_truncated) {
      amiga_sprintf(ctl->msg, "Showing %u of %u entries",
              (unsigned) s->entry_count, (unsigned) s->entry_total);
      status(ctl, ctl->msg);
    } else {
      status(ctl, "Entries loaded");
    }
  }
  amiga_list_select(&ctl->entries, 0);
  return 1;
}

int amiga_ctl_browse_reread(amiga_ctl_t *ctl)
{
  ctl->browse_reread = 1;
  return amiga_ctl_browse_refresh(ctl);
}

int amiga_ctl_browse_open(amiga_ctl_t *ctl)
{
  uint8_t idx;

  if (!selected_host(ctl, &idx))
    return 0;
  ctl->browse_host = idx;
  ctl->state->browse_path[0] = 0;
  ctl->page = AMIGA_PAGE_BROWSE;
  return amiga_ctl_browse_refresh(ctl);
}

static config_nio_entry_t *selected_entry(amiga_ctl_t *ctl)
{
  config_nio_entry_t *e;

  if (ctl->entries.selected != AMIGA_LIST_NONE &&
      amiga_ctl_browse_row_is_parent(ctl, ctl->entries.selected)) {
    status(ctl, "Pick a file, not a drawer");
    return NULL;
  }
  e = ctl->entries.selected == AMIGA_LIST_NONE
        ? NULL : amiga_ctl_browse_row_entry(ctl, ctl->entries.selected);
  if (!e)
    status(ctl, "Nothing selected");
  return e;
}

int amiga_ctl_browse_activate(amiga_ctl_t *ctl)
{
  config_nio_state_t *s = ctl->state;
  config_nio_entry_t *e;
  uint16_t len;
  uint16_t nlen;

  if (ctl->entries.selected != AMIGA_LIST_NONE &&
      amiga_ctl_browse_row_is_parent(ctl, ctl->entries.selected))
    return amiga_ctl_browse_parent(ctl);
  e = selected_entry(ctl);
  if (!e)
    return 0;
  if (e->is_dir & CONFIG_NIO_ENTRY_FLAG_NAME_TRUNCATED) {
    status(ctl, "Name too long for this client");
    return 0;
  }
  if (!(e->is_dir & CONFIG_NIO_ENTRY_FLAG_DIR)) {
    status(ctl, "Press Mount... to mount this image");
    return 0;
  }
  len = (uint16_t) strlen(s->browse_path);
  nlen = (uint16_t) strlen(e->name);
  if ((uint16_t) (len + nlen + 2) > CONFIG_NIO_PATH_MAX) {
    status(ctl, "Path is too long");
    return 0;
  }
  memcpy(&s->browse_path[len], e->name, nlen);
  s->browse_path[len + nlen] = '/';
  s->browse_path[len + nlen + 1] = 0;
  return amiga_ctl_browse_refresh(ctl);
}

int amiga_ctl_browse_parent(amiga_ctl_t *ctl)
{
  char *path = ctl->state->browse_path;
  uint16_t len;

  len = (uint16_t) strlen(path);
  if (len == 0) {
    status(ctl, "Already at the top");
    return 0;
  }
  while (len > 0 && path[len - 1] == '/')
    path[--len] = 0;
  while (len > 0 && path[len - 1] != '/')
    path[--len] = 0;
  return amiga_ctl_browse_refresh(ctl);
}

static int select_in_window(amiga_ctl_t *ctl, const char *name)
{
  config_nio_state_t *s = ctl->state;
  uint16_t i;

  for (i = 0; i < s->entry_count; i++) {
    /* The last window may contain entries beyond the representable list. */
    if ((uint32_t) ctl->browse_base + i >= s->entry_total)
      break;
    if (!strcmp(s->entries[i].name, name)) {
      amiga_list_select(&ctl->entries,
                        (uint16_t) (ctl->browse_base + i + parent_rows(ctl)));
      return 1;
    }
  }
  return 0;
}

int amiga_ctl_browse_select_name(amiga_ctl_t *ctl, const char *name)
{
  uint32_t first;

  if (parent_rows(ctl) && !strcmp(name, "..")) {
    amiga_list_select(&ctl->entries, 0);
    return 1;
  }
  if (ctl->browse_fault)
    return 0;
  if (select_in_window(ctl, name))
    return 1;
  /* Then every other window of the folder; the device caches the listing. */
  if (ctl->browse_paged) {
    for (first = 0; first < ctl->state->entry_total; first += BROWSE_WINDOW) {
      if (first == ctl->browse_base)
        continue;
      if (!browse_load_window(ctl, (uint16_t) first, 0))
        return 0;
      if (select_in_window(ctl, name))
        return 1;
    }
  }
  status(ctl, "No such entry");
  return 0;
}

int amiga_ctl_browse_uri(amiga_ctl_t *ctl, char *out, uint16_t cap)
{
  config_nio_entry_t *e = selected_entry(ctl);

  if (!e)
    return 0;
  if (e->is_dir & CONFIG_NIO_ENTRY_FLAG_NAME_TRUNCATED) {
    status(ctl, "Name too long for this client");
    return 0;
  }
  if (e->is_dir & CONFIG_NIO_ENTRY_FLAG_DIR) {
    status(ctl, "Pick a file, not a drawer");
    return 0;
  }
  if (!config_nio_compose_uri(ctl->state->hosts[ctl->browse_host],
                              ctl->state->browse_path, e->name, out, cap)) {
    status(ctl, "URI is too long");
    return 0;
  }
  return 1;
}

int amiga_ctl_browse_assign(amiga_ctl_t *ctl, uint8_t slot, uint8_t readonly)
{
  static char uri[FNSVC_MAX_URI + 1];

  if (!amiga_ctl_browse_uri(ctl, uri, sizeof(uri)))
    return 0;
  if (!config_nio_write_slot(ctl->state, slot, uri, readonly ? "r" : "rw")) {
    status(ctl, "Unable to save slot");
    return 0;
  }
  cat_invalidate(ctl);
  amiga_sprintf(ctl->msg, "Assigned to slot %u", (unsigned) slot);
  status(ctl, ctl->msg);
  return 1;
}

static int find_slot(amiga_ctl_t *ctl, const char *uri, uint8_t *slot);

/* Writes `uri` to `slot` for the Catalogue button, or reports it is already there. */
static int add_write(amiga_ctl_t *ctl, const char *uri, uint8_t slot,
                     uint8_t readonly)
{
  const config_nio_slot_t *s = amiga_ctl_slot(ctl, slot);
  const char *name = strrchr(uri, '/');
  const char *mode = readonly ? "RO" : "RW";

  name = name && name[1] ? name + 1 : uri;
  if (s && s->enabled && strcmp(s->uri, uri) == 0 &&
      (strcmp(s->mode, "r") == 0) == (readonly != 0)) {
    amiga_sprintf(ctl->msg, "%.40s is already in slot %u (%s)", name,
                  (unsigned) slot, mode);
    status(ctl, ctl->msg);
    return 1;
  }
  cat_invalidate(ctl);
  if (!config_nio_write_slot(ctl->state, slot, uri, readonly ? "r" : "rw")) {
    status(ctl, "Unable to save slot");
    return 0;
  }
  amiga_sprintf(ctl->msg, "%.40s added to slot %u (%s)", name, (unsigned) slot,
                mode);
  status(ctl, ctl->msg);
  return 1;
}

/* FIN without a slot number: the slot already holding the image, else the
 * first empty one. */
int amiga_ctl_browse_add(amiga_ctl_t *ctl, uint8_t readonly)
{
  static char uri[FNSVC_MAX_URI + 1];
  uint8_t slot;

  if (!amiga_ctl_browse_uri(ctl, uri, sizeof(uri)) ||
      !find_slot(ctl, uri, &slot))
    return 0;
  return add_write(ctl, uri, slot, readonly);
}

static void set_mount_name(amiga_ctl_t *ctl, const char *uri);

int amiga_ctl_add_begin(amiga_ctl_t *ctl)
{
  uint8_t slot;

  if (!amiga_ctl_browse_uri(ctl, ctl->mount_uri, sizeof(ctl->mount_uri)))
    return 0;
  set_mount_name(ctl, ctl->mount_uri);
  /* The rows show what each slot holds. */
  if (!amiga_ctl_catalogue_refresh(ctl))
    return 0;
  ctl->mount_return = ctl->page;
  ctl->page = AMIGA_PAGE_ADD;
  if (find_slot(ctl, ctl->mount_uri, &slot)) {
    ctl->add_slot = slot;
    amiga_sprintf(ctl->msg, "Choose a slot for %s", ctl->mount_name);
    status(ctl, ctl->msg);
  } else {
    ctl->add_slot = -1;
    slot = 0;
    status(ctl, "Catalogue is full: choose a slot to replace");
  }
  amiga_list_select(&ctl->slots, slot);
  return 1;
}

int amiga_ctl_add_replaces(amiga_ctl_t *ctl, uint8_t slot)
{
  const config_nio_slot_t *s = amiga_ctl_slot(ctl, slot);

  return s && s->enabled && s->uri[0] && strcmp(s->uri, ctl->mount_uri) != 0;
}

int amiga_ctl_add_commit(amiga_ctl_t *ctl, uint8_t slot, uint8_t readonly)
{
  if (!add_write(ctl, ctl->mount_uri, slot, readonly))
    return 0;
  ctl->page = ctl->mount_return;
  return 1;
}

void amiga_ctl_add_cancel(amiga_ctl_t *ctl)
{
  if (ctl->page == AMIGA_PAGE_ADD)
    ctl->page = ctl->mount_return;
  status(ctl, "Add cancelled");
}

const config_nio_slot_t *amiga_ctl_slot(amiga_ctl_t *ctl, uint8_t slot)
{
  uint16_t base;
  uint8_t w;
  uint8_t i;

  base = (uint16_t) (slot & ~(AMIGA_CAT_WINDOW - 1));
  for (w = 0; w < 2; w++) {
    if (ctl->cat_base[w] == base)
      return &ctl->cat[w][slot - base];
  }
  w = ctl->cat_victim;
  ctl->cat_victim = (uint8_t) (w ^ 1);
  for (i = 0; i < AMIGA_CAT_WINDOW; i++) {
    /* config_nio_read_slot: 1 = entry present, or missing (zeroed);
     * 0 = transport/format error. */
    if (!config_nio_read_slot((uint8_t) (base + i), &ctl->cat[w][i])) {
      ctl->cat_base[w] = AMIGA_CAT_SLOTS;
      status(ctl, "Unable to read catalogue");
      return NULL;
    }
  }
  ctl->cat_base[w] = base;
  return &ctl->cat[w][slot - base];
}

int amiga_ctl_slot_set(amiga_ctl_t *ctl, uint8_t slot, const char *uri,
                       uint8_t readonly)
{
  if (!uri || !uri[0]) {
    status(ctl, "URI is empty");
    return 0;
  }
  cat_invalidate(ctl);
  if (!config_nio_write_slot(ctl->state, slot, uri, readonly ? "r" : "rw")) {
    status(ctl, "Unable to save slot");
    return 0;
  }
  amiga_sprintf(ctl->msg, "Slot %u saved", (unsigned) slot);
  status(ctl, ctl->msg);
  return 1;
}

int amiga_ctl_slot_clear(amiga_ctl_t *ctl, uint8_t slot)
{
  cat_invalidate(ctl);
  if (!config_nio_delete_slot(ctl->state, slot)) {
    status(ctl, "Unable to clear slot");
    return 0;
  }
  amiga_sprintf(ctl->msg, "Slot %u cleared", (unsigned) slot);
  status(ctl, ctl->msg);
  return 1;
}

int amiga_ctl_reload(amiga_ctl_t *ctl)
{
  static char path[CONFIG_NIO_PATH_MAX + 1];
  config_nio_state_t *s = ctl->state;

  strcpy(path, s->browse_path);
  if (!config_nio_load(s)) {
    status(ctl, "Unable to reload FujiNet state");
    return 0;
  }
  strcpy(s->browse_path, path);
  /* config_nio_load() clears the directory listing; Browse re-reads it
   * (same host and path) when next shown. */
  if (ctl->browse_open)
    ctl->browse_resume = 1;
  ctl->browse_open = 0;
  amiga_list_set_count(&ctl->entries, 0);
  amiga_list_set_count(&ctl->hosts, s->host_count);
  cat_invalidate(ctl);
  return 1;
}

/* Reports a failed FMOUNT/FUMOUNT with the command's own last message. */
static void command_failed(amiga_ctl_t *ctl, const char *tool,
                           const char *label, int rc)
{
  if (ctl->cmd_out[0])
    amiga_sprintf(ctl->msg, "%s failed for %s %.50s (rc %d)", tool, label,
            ctl->cmd_out, rc);
  else
    amiga_sprintf(ctl->msg, "%s failed for %s (rc %d)", tool, label, rc);
  status(ctl, ctl->msg);
}

int amiga_ctl_drive_insert(amiga_ctl_t *ctl, uint8_t unit, uint8_t slot,
                           uint8_t readonly)
{
  const config_nio_slot_t *entry;
  const char *label;
  config_nio_mapping_t m;
  int rc;

  label = amiga_drive_label(unit, ctl->kick13);
  if (!label) {
    status(ctl, "No such drive");
    return 0;
  }
  entry = amiga_ctl_slot(ctl, slot);
  if (!entry)
    return 0;
  if (!entry->enabled || !entry->uri[0]) {
    amiga_sprintf(ctl->msg, "Catalogue slot %u is empty", (unsigned) slot);
    status(ctl, ctl->msg);
    return 0;
  }
  if (!amiga_fmount_command(ctl->cmd, sizeof(ctl->cmd), ctl->fmount, slot,
                            unit, ctl->kick13, readonly)) {
    status(ctl, "FMOUNT path is invalid");
    return 0;
  }
  ctl->cmd_out[0] = 0;
  rc = ctl->exec(ctl->cmd, ctl->cmd_out, sizeof(ctl->cmd_out), ctl->exec_ctx);
  if (!amiga_ctl_reload(ctl))
    return 0;
  if (rc != 0 || !config_nio_mapping_get(ctl->state, unit, &m) ||
      !m.valid || m.slot != slot) {
    command_failed(ctl, "FMOUNT", label, rc);
    return 0;
  }
  amiga_sprintf(ctl->msg, "Slot %u inserted in %s", (unsigned) slot, label);
  status(ctl, ctl->msg);
  return 1;
}

int amiga_ctl_drive_eject(amiga_ctl_t *ctl, uint8_t unit)
{
  const char *label;
  config_nio_mapping_t m;
  int rc;

  label = amiga_drive_label(unit, ctl->kick13);
  if (!label) {
    status(ctl, "No such drive");
    return 0;
  }
  if (!config_nio_mapping_get(ctl->state, unit, &m) || !m.valid) {
    amiga_sprintf(ctl->msg, "%s is empty", label);
    status(ctl, ctl->msg);
    return 0;
  }
  if (!amiga_fumount_command(ctl->cmd, sizeof(ctl->cmd), ctl->fumount, unit,
                             ctl->kick13)) {
    status(ctl, "FUMOUNT path is invalid");
    return 0;
  }
  ctl->cmd_out[0] = 0;
  rc = ctl->exec(ctl->cmd, ctl->cmd_out, sizeof(ctl->cmd_out), ctl->exec_ctx);
  if (!amiga_ctl_reload(ctl))
    return 0;
  if (rc != 0 || !config_nio_mapping_get(ctl->state, unit, &m) || m.valid) {
    command_failed(ctl, "FUMOUNT", label, rc);
    return 0;
  }
  amiga_sprintf(ctl->msg, "%s ejected", label);
  status(ctl, ctl->msg);
  return 1;
}

const config_nio_slot_t *amiga_ctl_drive_slot(amiga_ctl_t *ctl, uint8_t unit)
{
  config_nio_mapping_t m;

  if (unit >= AMIGA_DRIVE_COUNT ||
      !config_nio_mapping_get(ctl->state, unit, &m) || !m.valid)
    return NULL;
  if (!(ctl->drive_cached & (1u << unit))) {
    if (!config_nio_read_slot(m.slot, &ctl->drive_cat[unit])) {
      status(ctl, "Unable to read catalogue");
      return NULL;
    }
    ctl->drive_cached = (uint8_t) (ctl->drive_cached | (1u << unit));
  }
  return &ctl->drive_cat[unit];
}

uint8_t amiga_ctl_catalogue_readonly(amiga_ctl_t *ctl, uint8_t slot)
{
  const config_nio_slot_t *s = amiga_ctl_slot(ctl, slot);

  if (!s || !s->enabled || !s->uri[0])
    return 1;
  return (uint8_t) (strcmp(s->mode, "r") == 0);
}

void amiga_ctl_set_probe(amiga_ctl_t *ctl, amiga_probe_fn probe, void *ctx)
{
  ctl->probe = probe;
  ctl->probe_ctx = ctx;
}

uint8_t amiga_ctl_drive_state(amiga_ctl_t *ctl, uint8_t unit)
{
  config_nio_mapping_t m;

  if (unit >= AMIGA_DRIVE_COUNT ||
      !config_nio_mapping_get(ctl->state, unit, &m) || !m.valid)
    return AMIGA_DRIVE_EMPTY;
  if (ctl->probe && !ctl->probe(unit, ctl->probe_ctx))
    return AMIGA_DRIVE_SAVED;
  return AMIGA_DRIVE_MOUNTED;
}

int amiga_ctl_drive_mounted(amiga_ctl_t *ctl, uint8_t unit)
{
  return amiga_ctl_drive_state(ctl, unit) == AMIGA_DRIVE_MOUNTED;
}

uint8_t amiga_ctl_first_empty_drive(amiga_ctl_t *ctl)
{
  uint8_t unit;

  for (unit = 0; unit < AMIGA_DRIVE_COUNT; unit++) {
    if (amiga_ctl_drive_state(ctl, unit) == AMIGA_DRIVE_EMPTY)
      return unit;
  }
  for (unit = 0; unit < AMIGA_DRIVE_COUNT; unit++) {
    if (amiga_ctl_drive_state(ctl, unit) == AMIGA_DRIVE_SAVED)
      return unit;
  }
  return 0;
}

void amiga_ctl_set_media_probes(amiga_ctl_t *ctl, amiga_inspect_fn inspect,
                                void *inspect_ctx, amiga_pin_fn pin,
                                void *pin_ctx)
{
  ctl->inspect = inspect;
  ctl->inspect_ctx = inspect_ctx;
  ctl->pin = pin;
  ctl->pin_ctx = pin_ctx;
}

/* The media `unit` is fixed to, or 0 when it can take anything. */
static int drive_fixed(amiga_ctl_t *ctl, uint8_t unit, amiga_media_t *out)
{
  out->known = 0;
  if (ctl->kick13) {
    *out = amiga_drive_kick13_media(unit);
    return 1;
  }
  return ctl->pin && ctl->pin(unit, out, ctl->pin_ctx) && out->known;
}

uint8_t amiga_ctl_drive_fit(amiga_ctl_t *ctl, uint8_t unit)
{
  amiga_media_t pinned;

  (void) drive_fixed(ctl, unit, &pinned);
  return amiga_drive_fit(unit, ctl->kick13, &ctl->mount_media,
                         pinned.known ? &pinned : NULL);
}

void amiga_ctl_drive_note(amiga_ctl_t *ctl, uint8_t unit, char *out,
                          uint16_t cap)
{
  amiga_media_t fixed;
  const char *name;

  out[0] = 0;
  if (!drive_fixed(ctl, unit, &fixed))
    return;
  name = amiga_media_name(&fixed);
  if (amiga_ctl_drive_fit(ctl, unit) != AMIGA_FIT_OK)
    amiga_sprintf(out, "(%s only)", name);
  else
    amiga_sprintf(out, "[%s]", name);
  if (strlen(out) >= cap)
    out[cap - 1] = 0;
}

uint8_t amiga_ctl_best_drive(amiga_ctl_t *ctl)
{
  static const uint8_t order[3] = { AMIGA_DRIVE_EMPTY, AMIGA_DRIVE_SAVED,
                                    AMIGA_DRIVE_MOUNTED };
  uint8_t pass;
  uint8_t unit;

  for (pass = 0; pass < 3; pass++) {
    for (unit = 0; unit < AMIGA_DRIVE_COUNT; unit++) {
      if (amiga_ctl_drive_state(ctl, unit) == order[pass] &&
          amiga_ctl_drive_fit(ctl, unit) == AMIGA_FIT_OK)
        return unit;
    }
  }
  return amiga_ctl_first_empty_drive(ctl);
}

int amiga_ctl_drive_remount(amiga_ctl_t *ctl, uint8_t unit)
{
  const char *label = amiga_drive_label(unit, ctl->kick13);
  config_nio_mapping_t m;

  if (amiga_ctl_drive_state(ctl, unit) != AMIGA_DRIVE_SAVED ||
      !config_nio_mapping_get(ctl->state, unit, &m)) {
    amiga_sprintf(ctl->msg, "%s has nothing to remount", label ? label : "Drive");
    status(ctl, ctl->msg);
    return 0;
  }
  if (!amiga_ctl_drive_insert(ctl, unit, m.slot, m.readonly))
    return 0;
  {
    const config_nio_slot_t *slot = amiga_ctl_drive_slot(ctl, unit);
    const char *name = slot && slot->enabled ? strrchr(slot->uri, '/') : NULL;

    name = name && name[1] ? name + 1 : (slot && slot->enabled ? slot->uri
                                                               : "Image");
    amiga_sprintf(ctl->msg, "%.40s mounted on %s (%s, slot %u)", name, label,
                  m.readonly ? "RO" : "RW", (unsigned) m.slot);
    status(ctl, ctl->msg);
  }
  return 1;
}

/* The last part of `uri`, clipped to fit `out`. */
static void leaf_name(const char *uri, char *out, uint16_t cap)
{
  const char *name = strrchr(uri, '/');
  size_t len;

  name = name && name[1] ? name + 1 : uri;
  len = strlen(name);
  if (len >= cap)
    len = cap - 1;
  memcpy(out, name, len);
  out[len] = 0;
}

static void set_mount_name(amiga_ctl_t *ctl, const char *uri)
{
  leaf_name(uri, ctl->mount_name, sizeof(ctl->mount_name));
}

int amiga_ctl_copy_mark(amiga_ctl_t *ctl)
{
  static char uri[CONFIG_NIO_URI_MAX + 1];

  if (ctl->page != AMIGA_PAGE_BROWSE || !ctl->browse_open) {
    status(ctl, "Select a file on Browse to copy");
    return 0;
  }
  if (!amiga_ctl_browse_uri(ctl, uri, sizeof(uri)))
    return 0;
  strcpy(ctl->copy_uri, uri);
  leaf_name(uri, ctl->copy_name, sizeof(ctl->copy_name));
  amiga_sprintf(ctl->msg, "Copy %.40s: open a drawer, then Paste",
                ctl->copy_name);
  status(ctl, ctl->msg);
  return 1;
}

void amiga_ctl_copy_drop(amiga_ctl_t *ctl)
{
  status(ctl, ctl->copy_uri[0] ? "Copy forgotten" : "No copy pending");
  ctl->copy_uri[0] = 0;
}

typedef struct {
  amiga_ctl_t *ctl;
  amiga_copy_poll_fn poll;
  void *poll_ctx;
} copy_run_t;

static int copy_progress(uint32_t copied, uint32_t total, void *ctx)
{
  copy_run_t *run = (copy_run_t *) ctx;
  amiga_ctl_t *ctl = run->ctl;
  unsigned long done = (unsigned long) ((copied + 1023UL) / 1024UL);

  if (total)
    amiga_sprintf(ctl->msg, "Copying %.24s: %luK of %luK", ctl->copy_name,
                  done, (unsigned long) ((total + 1023UL) / 1024UL));
  else
    amiga_sprintf(ctl->msg, "Copying %.24s: %luK", ctl->copy_name, done);
  status(ctl, ctl->msg);
  return run->poll ? run->poll(run->poll_ctx) : 0;
}

uint8_t amiga_ctl_copy_paste(amiga_ctl_t *ctl, uint8_t overwrite,
                             amiga_copy_poll_fn poll, void *poll_ctx)
{
  static char dest[FNSVC_MAX_URI + 1];
  copy_run_t run;
  uint16_t len;
  uint8_t rc;

  if (!ctl->copy_uri[0]) {
    status(ctl, "Use Copy on a file first");
    return CONFIG_NIO_COPY_FAILED;
  }
  if (ctl->page != AMIGA_PAGE_BROWSE || !ctl->browse_open) {
    status(ctl, "Open the destination drawer on Browse");
    return CONFIG_NIO_COPY_FAILED;
  }
  if (!browse_uri(ctl, dest, sizeof(dest) - 1)) {
    status(ctl, "Path is too long");
    return CONFIG_NIO_COPY_FAILED;
  }
  /* A trailing '/' names a folder, whatever the host looks like. */
  len = (uint16_t) strlen(dest);
  if (dest[len - 1] != '/') {
    dest[len] = '/';
    dest[len + 1] = 0;
  }
  run.ctl = ctl;
  run.poll = poll;
  run.poll_ctx = poll_ctx;
  rc = config_nio_copy_file(ctl->copy_uri, dest, overwrite, copy_progress,
                            &run);
  switch (rc) {
  case CONFIG_NIO_COPY_OK:
    ctl->copy_uri[0] = 0;
    (void) amiga_ctl_browse_reread(ctl);
    status(ctl, "File copied");
    break;
  case CONFIG_NIO_COPY_EXISTS:
    amiga_sprintf(ctl->msg, "%.40s exists here: not replaced", ctl->copy_name);
    status(ctl, ctl->msg);
    break;
  case CONFIG_NIO_COPY_CANCELLED:
    status(ctl, "Copy cancelled");
    break;
  case CONFIG_NIO_COPY_REFUSED:
    status(ctl, "Cannot copy a file onto itself");
    break;
  case CONFIG_NIO_COPY_BUSY:
    status(ctl, "File is mounted: unmount it first");
    break;
  case CONFIG_NIO_COPY_UNSUPPORTED:
    status(ctl, "Update FujiNet firmware to copy");
    break;
  default:
    amiga_sprintf(ctl->msg, "Copy failed: error %u status %u",
                  (unsigned) fnsvc_last_error(),
                  (unsigned) fnsvc_last_status());
    status(ctl, ctl->msg);
    break;
  }
  return rc;
}

static void enter_mount(amiga_ctl_t *ctl)
{
  uint8_t best;

  ctl->mount_return = ctl->page;
  ctl->page = AMIGA_PAGE_MOUNT;
  ctl->mount_media.known = 0;
  if (ctl->inspect && !ctl->inspect(ctl->mount_uri, &ctl->mount_media,
                                    ctl->inspect_ctx))
    ctl->mount_media.known = 0;
  best = amiga_ctl_best_drive(ctl);
  amiga_list_select(&ctl->drives, best);
  if (!ctl->mount_media.known) {
    amiga_sprintf(ctl->msg, "Choose a drive for %s", ctl->mount_name);
  } else if (amiga_ctl_drive_fit(ctl, best) != AMIGA_FIT_OK) {
    amiga_sprintf(ctl->msg, "%s is %s: no drive can take it",
                  ctl->mount_name, amiga_media_name(&ctl->mount_media));
  } else {
    amiga_sprintf(ctl->msg, "%s is %s: suggested %s", ctl->mount_name,
                  amiga_media_name(&ctl->mount_media),
                  amiga_drive_label(best, ctl->kick13));
  }
  status(ctl, ctl->msg);
}

int amiga_ctl_mount_begin_browse(amiga_ctl_t *ctl)
{
  if (!amiga_ctl_browse_uri(ctl, ctl->mount_uri, sizeof(ctl->mount_uri)))
    return 0;
  ctl->mount_slot = -1;
  set_mount_name(ctl, ctl->mount_uri);
  enter_mount(ctl);
  return 1;
}

int amiga_ctl_mount_begin_slot(amiga_ctl_t *ctl, uint8_t slot)
{
  const config_nio_slot_t *s = amiga_ctl_slot(ctl, slot);

  if (!s)
    return 0;
  if (!s->enabled || !s->uri[0]) {
    amiga_sprintf(ctl->msg, "Catalogue slot %u is empty", (unsigned) slot);
    status(ctl, ctl->msg);
    return 0;
  }
  strcpy(ctl->mount_uri, s->uri);
  ctl->mount_slot = slot;
  set_mount_name(ctl, ctl->mount_uri);
  enter_mount(ctl);
  return 1;
}

void amiga_ctl_mount_cancel(amiga_ctl_t *ctl)
{
  if (ctl->page == AMIGA_PAGE_MOUNT)
    ctl->page = ctl->mount_return;
  status(ctl, "Mount cancelled");
}

/* The slot already holding `uri`, else the first empty one.  Range reads
 * page through the occupied slots instead of reading all 256. */
static int find_slot(amiga_ctl_t *ctl, const char *uri, uint8_t *slot)
{
  static uint8_t used[AMIGA_CAT_SLOTS / 8];
  fn_slot_catalog_page_t page;
  uint16_t want = (uint16_t) strlen(uri);
  uint8_t cursor = 0;
  uint16_t i;

  memset(used, 0, sizeof(used));
  for (;;) {
    uint16_t off = 0;

    if (fn_slot_catalog_range(&cat_io, 0, 255, cursor, 0,
                              (uint8_t) CONFIG_NIO_URI_MAX,
                              (uint16_t) (sizeof(cat_io_buf) - 7),
                              &page) != FN_OK) {
      status(ctl, "Unable to read catalogue");
      return 0;
    }
    for (i = 0; i < page.entry_count; i++) {
      fn_slot_catalog_entry_t e;

      if (fn_slot_catalog_next_entry(&page, &off, &e) != FN_OK)
        break;
      if (!(e.flags & FN_SLOT_CATALOG_ENTRY_VALID))
        continue;
      used[e.index / 8] = (uint8_t) (used[e.index / 8] | (1u << (e.index % 8)));
      if (e.uri_len == want && memcmp(e.uri, uri, want) == 0 &&
          !(e.flags & FN_SLOT_CATALOG_ENTRY_URI_TRUNCATED)) {
        *slot = e.index;
        return 1;
      }
    }
    if (!(page.flags & FN_SLOT_CATALOG_MORE) || page.next_index <= cursor)
      break;
    cursor = page.next_index;
  }
  for (i = 0; i < AMIGA_CAT_SLOTS; i++) {
    if (!(used[i / 8] & (1u << (i % 8)))) {
      *slot = (uint8_t) i;
      return 1;
    }
  }
  status(ctl, "Catalogue is full");
  return 0;
}

int amiga_ctl_catalogue_refresh(amiga_ctl_t *ctl)
{
  fn_slot_catalog_page_t page;
  uint8_t cursor = 0;
  uint16_t i;

  ctl->cat_count = 0;
  for (;;) {
    uint16_t off = 0;

    if (fn_slot_catalog_range(&cat_io, 0, 255, cursor,
                              FN_SLOT_CATALOG_TAIL_URI,
                              (uint8_t) AMIGA_CAT_URI_MAX,
                              (uint16_t) (sizeof(cat_io_buf) - 7),
                              &page) != FN_OK) {
      amiga_list_set_count(&ctl->catalogue, ctl->cat_count);
      status(ctl, "Unable to read catalogue");
      return 0;
    }
    for (i = 0; i < page.entry_count; i++) {
      fn_slot_catalog_entry_t e;
      char *dst;
      uint16_t len;

      if (fn_slot_catalog_next_entry(&page, &off, &e) != FN_OK)
        break;
      if (!(e.flags & FN_SLOT_CATALOG_ENTRY_VALID) ||
          ctl->cat_count >= AMIGA_CAT_SLOTS)
        continue;
      ctl->cat_slot[ctl->cat_count] = e.index;
      ctl->cat_ro[ctl->cat_count] =
        (uint8_t) ((e.flags & FN_SLOT_CATALOG_ENTRY_READ_ONLY) != 0);
      dst = ctl->cat_uri[ctl->cat_count];
      len = e.uri_len;
      if (e.flags & FN_SLOT_CATALOG_ENTRY_URI_TRUNCATED) {
        /* Only the tail came back: mark the cut. */
        if (len > AMIGA_CAT_URI_MAX - 3)
          len = AMIGA_CAT_URI_MAX - 3;
        strcpy(dst, "...");
        memcpy(dst + 3, e.uri + e.uri_len - len, len);
        dst[3 + len] = 0;
      } else {
        if (len > AMIGA_CAT_URI_MAX)
          len = AMIGA_CAT_URI_MAX;
        memcpy(dst, e.uri, len);
        dst[len] = 0;
      }
      ctl->cat_count++;
    }
    if (!(page.flags & FN_SLOT_CATALOG_MORE) || page.next_index <= cursor)
      break;
    cursor = page.next_index;
  }
  amiga_list_set_count(&ctl->catalogue, ctl->cat_count);
  return 1;
}

int amiga_ctl_catalogue_index(amiga_ctl_t *ctl, uint8_t slot)
{
  uint16_t i;

  for (i = 0; i < ctl->cat_count; i++) {
    if (ctl->cat_slot[i] == slot)
      return (int) i;
  }
  return -1;
}

int amiga_ctl_mount_commit(amiga_ctl_t *ctl, uint8_t unit, uint8_t readonly)
{
  const config_nio_slot_t *s;
  const char *label;
  uint8_t slot;

  if (ctl->mount_slot >= 0)
    slot = (uint8_t) ctl->mount_slot;
  else if (!find_slot(ctl, ctl->mount_uri, &slot))
    return 0;
  /* Refuse before touching the saved slot: a drive that cannot take the image
   * must not leave a changed slot behind. */
  if (amiga_ctl_drive_fit(ctl, unit) != AMIGA_FIT_OK) {
    amiga_sprintf(ctl->msg, "%s is %s; %s cannot take it",
                  ctl->mount_name, amiga_media_name(&ctl->mount_media),
                  amiga_drive_label(unit, ctl->kick13));
    status(ctl, ctl->msg);
    return 0;
  }
  s = amiga_ctl_slot(ctl, slot);
  if (!s)
    return 0;
  if (!s->enabled || strcmp(s->uri, ctl->mount_uri) != 0 ||
      (strcmp(s->mode, "r") == 0) != (readonly != 0)) {
    if (!amiga_ctl_slot_set(ctl, slot, ctl->mount_uri, readonly))
      return 0;
  }
  if (!amiga_ctl_drive_insert(ctl, unit, slot, readonly))
    return 0;
  label = amiga_drive_label(unit, ctl->kick13);
  /* Stay on the drives: the user decides what to do next, and Browse
   * comes back to the same host and path. */
  ctl->page = AMIGA_PAGE_DRIVES;
  amiga_list_select(&ctl->drives, unit);
  amiga_sprintf(ctl->msg, "%s mounted on %s (%s, slot %u)", ctl->mount_name,
                label, readonly ? "RO" : "RW", (unsigned) slot);
  status(ctl, ctl->msg);
  return 1;
}

void amiga_ctl_help_open(amiga_ctl_t *ctl, uint8_t topic)
{
  if (ctl->page != AMIGA_PAGE_HELP)
    ctl->help_return = ctl->page;
  ctl->page = AMIGA_PAGE_HELP;
  ctl->help_topic = topic < AMIGA_HELP_TOPICS ? topic : AMIGA_HELP_CONTENTS;
}

void amiga_ctl_help_step(amiga_ctl_t *ctl, int8_t delta)
{
  int16_t topic = (int16_t) ctl->help_topic + delta;

  if (topic < 1)
    topic = 1;
  if (topic >= AMIGA_HELP_TOPICS)
    topic = AMIGA_HELP_TOPICS - 1;
  amiga_ctl_help_open(ctl, (uint8_t) topic);
}

void amiga_ctl_help_close(amiga_ctl_t *ctl)
{
  if (ctl->page == AMIGA_PAGE_HELP) {
    ctl->page = ctl->help_return;
    status(ctl, "Ready");
  }
}

int amiga_ctl_drive_window_name(amiga_ctl_t *ctl, uint8_t unit, char *out,
                                uint16_t cap)
{
  const char *label = amiga_drive_label(unit, ctl->kick13);

  if (!label || cap <= strlen(label)) {
    status(ctl, "No such drive");
    return 0;
  }
  switch (amiga_ctl_drive_state(ctl, unit)) {
  case AMIGA_DRIVE_MOUNTED:
    break;
  case AMIGA_DRIVE_SAVED:
    amiga_sprintf(ctl->msg, "%s is not mounted; press Remount", label);
    status(ctl, ctl->msg);
    return 0;
  default:
    amiga_sprintf(ctl->msg, "%s is empty", label);
    status(ctl, ctl->msg);
    return 0;
  }
  strcpy(out, label);
  return 1;
}

