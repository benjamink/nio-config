#ifndef AMIGA_CTL_H
#define AMIGA_CTL_H

#include "config_nio.h"
#include "amiga_drives.h"
#include "amiga_list.h"
#include "fujinet-nio.h"

typedef enum {
  AMIGA_PAGE_HOSTS = 0,
  AMIGA_PAGE_BROWSE,
  AMIGA_PAGE_CATALOGUE,
  AMIGA_PAGE_DRIVES,
  AMIGA_PAGE_MOUNT,   /* drive picker; entered only via mount_begin_* */
  AMIGA_PAGE_HELP,    /* built-in help; entered only via help_open */
  AMIGA_PAGE_ADD,     /* Browse > Catalogue prompt; via add_begin */
  AMIGA_PAGE_COUNT
} amiga_page_t;

#define AMIGA_CAT_WINDOW 16
#define AMIGA_CAT_SLOTS 256
#define AMIGA_CMD_MAX 128
#define AMIGA_CAT_URI_MAX 63   /* tail of each address kept for the list */

#define AMIGA_CMD_OUT_MAX 80

#define AMIGA_NET_SCAN_MAX FN_WIFI_MAX_SCAN_RECORDS
#define AMIGA_NET_ROWS 13

/* What the Configuration window shows: its Device and Network tabs, and
 * the Join picker that Network > Join... opens in place of its rows, and
 * the rate picker and wait that Device > Change rate... opens. */
enum {
  AMIGA_NET_VIEW_DEVICE = 0,
  AMIGA_NET_VIEW_NETWORK,
  AMIGA_NET_VIEW_JOIN,
  AMIGA_NET_VIEW_RATE,       /* Device > Change rate...: the rate picker */
  AMIGA_NET_VIEW_RATE_WAIT   /* waiting for the FujiNet at the new rate */
};

/* Configuration window data, re-read by amiga_ctl_net_refresh.  A have_*
 * flag is clear when that request failed; the rows then show "Unknown". */
typedef struct {
  uint8_t have_status;
  uint8_t have_config;
  uint8_t have_adapter;
  uint8_t adapter_error;   /* FN_ERR_UNSUPPORTED: firmware predates it */
  uint8_t have_info;
  uint8_t info_error;      /* FN_ERR_UNSUPPORTED: firmware predates it */
  fn_wifi_status_t status;
  fn_wifi_config_t config;
  fn_wifi_adapter_info_t adapter;   /* Wi-Fi GET_ADAPTER_INFO: the MAC */
  fn_fuji_info_t info;              /* FujiDevice GetInfo: firmware, profile */
  uint8_t scan_count;
  fn_wifi_scan_record_t scan[AMIGA_NET_SCAN_MAX];
  uint32_t baud;           /* serial rate; shown when have_baud */
  uint8_t have_baud;
  uint8_t view;            /* AMIGA_NET_VIEW_* */
} amiga_net_t;

/* Runs a Shell command (FMOUNT/FUMOUNT) and returns its return code; the
 * command's last non-empty output line is copied to `output`. */
typedef int (*amiga_exec_fn)(const char *command, char *output, uint16_t cap,
                             void *ctx);

/* Reports whether a drive exists in AmigaDOS right now.  Mappings saved on
 * the FujiNet outlive a reboot; the DOS drives do not until FMOUNT (or
 * FMOUNTRESTORE) creates them again. */
typedef int (*amiga_probe_fn)(uint8_t unit, void *ctx);

/* Inspects the image at `uri`: density and filesystem.  Returns 0 when it
 * cannot (older firmware, unreadable image); the media is then unknown and
 * no drive is excluded. */
typedef int (*amiga_inspect_fn)(const char *uri, amiga_media_t *media,
                                void *ctx);

/* Reports what DN<unit>'s running DOS handler is fixed to (WB3.1 FFS cannot
 * change geometry or filesystem once started).  Returns 0 when the unit is
 * free to take any media. */
typedef int (*amiga_pin_fn)(uint8_t unit, amiga_media_t *pinned, void *ctx);

enum {
  AMIGA_DRIVE_EMPTY = 0,   /* no saved mapping */
  AMIGA_DRIVE_MOUNTED,     /* mapped and present in AmigaDOS */
  AMIGA_DRIVE_SAVED        /* mapped on the FujiNet but not mounted now */
};

/* Controller shared by the Intuition front end and the SCRIPT= driver.
 * Every operation commits to the FujiNet at once and reports through
 * state->status, like the other config-nio front ends. */
typedef struct {
  config_nio_state_t *state;
  uint8_t page;
  amiga_list_t hosts;
  amiga_list_t entries;
  amiga_list_t catalogue;
  amiga_list_t slots;      /* all 256 slots, for the Catalogue prompt */
  amiga_list_t drives;
  uint8_t browse_host;
  uint8_t browse_resume;   /* a reload dropped the listing; re-read on show */
  uint8_t browse_open;
  /* Browse keeps a window of state->entries, starting at entry browse_base of
   * the sorted folder, and loads another window when a row falls outside it.
   * browse_paged is 0 when the firmware has no ListPages: the whole folder is
   * then read once, and only its first CONFIG_NIO_MAX_ENTRIES entries show. */
  uint8_t browse_paged;
  uint8_t browse_reread;    /* next load asks the device to re-read the folder */
  uint8_t browse_fault;     /* window invalid; Refresh retries after an error */
  uint16_t browse_base;
  uint8_t kick13;
  const char *fmount;
  const char *fumount;
  amiga_exec_fn exec;
  void *exec_ctx;
  amiga_probe_fn probe;     /* NULL: a mapping counts as mounted */
  void *probe_ctx;
  amiga_inspect_fn inspect;   /* NULL: media is never known */
  void *inspect_ctx;
  amiga_pin_fn pin;           /* NULL: no unit is pinned */
  void *pin_ctx;
  amiga_media_t mount_media;  /* of the image the picker is choosing for */
  /* Two catalogue windows (a visible list spans at most two) and one
   * record per drive; AMIGA_CAT_SLOTS / a clear bit mean "not cached". */
  uint16_t cat_base[2];
  uint8_t cat_victim;
  config_nio_slot_t cat[2][AMIGA_CAT_WINDOW];
  uint8_t drive_cached;
  config_nio_slot_t drive_cat[8];
  char msg[CONFIG_NIO_STATUS_MAX + 1];
  char cmd[AMIGA_CMD_MAX];
  char cmd_out[AMIGA_CMD_OUT_MAX];
  /* Pending mount: an image URI from Browse, or a catalogue slot. */
  char mount_uri[CONFIG_NIO_URI_MAX + 1];
  char mount_name[40];
  int16_t mount_slot;
  int16_t add_slot;      /* suggested slot for the Add prompt, or -1 */
  uint8_t mount_return;
  /* The file marked with Copy; copy_uri[0] == 0 when none is pending. */
  char copy_uri[CONFIG_NIO_URI_MAX + 1];
  char copy_name[40];
  /* Occupied catalogue slots, as FIN/FOUT/FMOUNT number them (the
   * Catalogue tab's rows). */
  uint8_t cat_slot[AMIGA_CAT_SLOTS];
  uint8_t cat_ro[AMIGA_CAT_SLOTS];
  char cat_uri[AMIGA_CAT_SLOTS][AMIGA_CAT_URI_MAX + 1];
  uint16_t cat_count;
  uint8_t help_topic;
  uint8_t help_return;
  amiga_list_t help;   /* help lines (topic text) or titles (Contents) */
  amiga_list_t netinfo;    /* Configuration window rows (Device/Network) */
  amiga_list_t networks;   /* Join picker: scanned networks */
  amiga_net_t net;
} amiga_ctl_t;

void amiga_ctl_init(amiga_ctl_t *ctl, config_nio_state_t *state,
                    uint8_t kick13, uint8_t rows, amiga_exec_fn exec,
                    void *exec_ctx);
void amiga_ctl_set_tools(amiga_ctl_t *ctl, const char *fmount,
                         const char *fumount);
void amiga_ctl_set_rows(amiga_ctl_t *ctl, uint8_t rows);
void amiga_ctl_set_page(amiga_ctl_t *ctl, uint8_t page);

int amiga_ctl_host_add(amiga_ctl_t *ctl, const char *uri);
int amiga_ctl_host_replace(amiga_ctl_t *ctl, const char *uri);
int amiga_ctl_host_remove(amiga_ctl_t *ctl);
int amiga_ctl_host_move(amiga_ctl_t *ctl, int8_t delta);
int amiga_ctl_set_prefs(amiga_ctl_t *ctl, uint8_t date_format,
                        uint8_t size_format);

int amiga_ctl_browse_open(amiga_ctl_t *ctl);
int amiga_ctl_browse_refresh(amiga_ctl_t *ctl);
/* Like browse_refresh, but the FujiNet reads the folder again first. */
int amiga_ctl_browse_reread(amiga_ctl_t *ctl);
int amiga_ctl_browse_activate(amiga_ctl_t *ctl);
int amiga_ctl_browse_parent(amiga_ctl_t *ctl);
int amiga_ctl_browse_select_name(amiga_ctl_t *ctl, const char *name);
/* Browse rows: inside a drawer row 0 is ".." (the parent) and the entries
 * follow; row_entry is NULL for ".." and past the end. */
int amiga_ctl_browse_row_is_parent(amiga_ctl_t *ctl, uint16_t row);
config_nio_entry_t *amiga_ctl_browse_row_entry(amiga_ctl_t *ctl, uint16_t row);
int amiga_ctl_browse_uri(amiga_ctl_t *ctl, char *out, uint16_t cap);
int amiga_ctl_browse_assign(amiga_ctl_t *ctl, uint8_t slot,
                            uint8_t readonly);
/* Copy a file, inside the FujiNet: mark the selected Browse file, go to
 * any host and drawer, paste.  The mark survives everything but a
 * successful paste, drop and a new mark. */
int amiga_ctl_copy_mark(amiga_ctl_t *ctl);
void amiga_ctl_copy_drop(amiga_ctl_t *ctl);
/* Asked after every copy step; nonzero cancels the copy. */
typedef int (*amiga_copy_poll_fn)(void *ctx);
/* Copies the marked file into the drawer Browse shows.  state->status holds
 * the progress when `poll` (may be NULL) is called.  Returns a
 * CONFIG_NIO_COPY_* code; on CONFIG_NIO_COPY_EXISTS ask, then call again
 * with `overwrite`. */
uint8_t amiga_ctl_copy_paste(amiga_ctl_t *ctl, uint8_t overwrite,
                             amiga_copy_poll_fn poll, void *poll_ctx);
/* Browse > Catalogue (FIN image): reuses the image's slot, else the
 * first empty one. */
int amiga_ctl_browse_add(amiga_ctl_t *ctl, uint8_t readonly);

/* The Catalogue prompt lists all 256 slots (slots, rows from cat_*).
 * begin puts the cursor on add_slot (the image's slot, else the first
 * empty one; -1 and slot 0 when full); replaces says the slot holds a
 * different image; commit writes and returns to Browse. */
int amiga_ctl_add_begin(amiga_ctl_t *ctl);
int amiga_ctl_add_replaces(amiga_ctl_t *ctl, uint8_t slot);
int amiga_ctl_add_commit(amiga_ctl_t *ctl, uint8_t slot, uint8_t readonly);
void amiga_ctl_add_cancel(amiga_ctl_t *ctl);

/* Catalogue rows are read in aligned windows of AMIGA_CAT_WINDOW slots and
 * cached until the next write.  NULL means the read failed (see status). */
const config_nio_slot_t *amiga_ctl_slot(amiga_ctl_t *ctl, uint8_t slot);
int amiga_ctl_slot_set(amiga_ctl_t *ctl, uint8_t slot, const char *uri,
                       uint8_t readonly);
int amiga_ctl_slot_clear(amiga_ctl_t *ctl, uint8_t slot);

/* Drives are mounted by the FMOUNT/FUMOUNT commands, which own the DOS
 * node lifecycle and persist config-nio/mappings.  Success is judged by the
 * reloaded mapping, not only by the command's return code. */
int amiga_ctl_reload(amiga_ctl_t *ctl);
int amiga_ctl_drive_insert(amiga_ctl_t *ctl, uint8_t unit, uint8_t slot,
                           uint8_t readonly);
int amiga_ctl_drive_eject(amiga_ctl_t *ctl, uint8_t unit);
/* Catalogue record for a mapped drive (one read per drive until the next
 * reload or write); NULL when the drive is unmapped or the read failed. */
const config_nio_slot_t *amiga_ctl_drive_slot(amiga_ctl_t *ctl, uint8_t unit);

/* RO flag to show for a catalogue slot: its stored mode, or 1 when empty. */
uint8_t amiga_ctl_catalogue_readonly(amiga_ctl_t *ctl, uint8_t slot);

/* Mount flow: pick an image (Browse) or slot (Catalogue), then a drive.
 * Commit finds the catalogue slot already holding the image, else the
 * first free one, writes the RO choice to it and runs FMOUNT. */
void amiga_ctl_set_probe(amiga_ctl_t *ctl, amiga_probe_fn probe, void *ctx);
uint8_t amiga_ctl_drive_state(amiga_ctl_t *ctl, uint8_t unit);
int amiga_ctl_drive_mounted(amiga_ctl_t *ctl, uint8_t unit);
/* Mount picker guidance.  set_media_probes supplies the image inspector and
 * the pinned-handler probe; the picker then starts on the first drive that
 * can take the pending image, and the rows say which drives cannot. */
void amiga_ctl_set_media_probes(amiga_ctl_t *ctl, amiga_inspect_fn inspect,
                                void *inspect_ctx, amiga_pin_fn pin,
                                void *pin_ctx);
/* AMIGA_FIT_* of the pending image on `unit`. */
uint8_t amiga_ctl_drive_fit(amiga_ctl_t *ctl, uint8_t unit);
/* Picker row suffix for `unit` ("[DD FFS]", "(HD OFS only)") or "" when the
 * drive can be anything.  Always NUL-terminated within cap. */
void amiga_ctl_drive_note(amiga_ctl_t *ctl, uint8_t unit, char *out,
                          uint16_t cap);
/* First drive that fits: empty, then saved, then in use; the first empty
 * drive when none fits. */
uint8_t amiga_ctl_best_drive(amiga_ctl_t *ctl);
/* Mounts a saved-but-absent drive again with its saved slot and mode. */
int amiga_ctl_drive_remount(amiga_ctl_t *ctl, uint8_t unit);
/* The DOS name to open in a Workbench window (e.g. "DN0:"), or 0 with a
 * status message when the drive is empty. */
int amiga_ctl_drive_window_name(amiga_ctl_t *ctl, uint8_t unit, char *out,
                                uint16_t cap);
uint8_t amiga_ctl_first_empty_drive(amiga_ctl_t *ctl);
int amiga_ctl_mount_begin_browse(amiga_ctl_t *ctl);
int amiga_ctl_mount_begin_slot(amiga_ctl_t *ctl, uint8_t slot);
int amiga_ctl_mount_commit(amiga_ctl_t *ctl, uint8_t unit, uint8_t readonly);
void amiga_ctl_mount_cancel(amiga_ctl_t *ctl);

/* Reads the occupied slots into cat_* with range requests; index of a
 * slot in that list, or -1. */
int amiga_ctl_catalogue_refresh(amiga_ctl_t *ctl);
int amiga_ctl_catalogue_index(amiga_ctl_t *ctl, uint8_t slot);

/* Help page: open a topic (remembering the page to return to), step to the
 * previous/next topic, and close. */
void amiga_ctl_help_open(amiga_ctl_t *ctl, uint8_t topic);
void amiga_ctl_help_step(amiga_ctl_t *ctl, int8_t delta);
void amiga_ctl_help_close(amiga_ctl_t *ctl);

#endif
