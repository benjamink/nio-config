#ifndef FNSVC_H
#define FNSVC_H

#include <stdint.h>

#include "fnctl.h"

#define FNSVC_MAX_URI   255
#define FNSVC_MAX_PATH  127

#ifndef FNSVC_IO_BUF_SIZE
#define FNSVC_IO_BUF_SIZE FNCTL_MAX_DATA
#endif

/* Small targets (TRS-80) build with -DFNSVC_SHARE_REQ_BUF: the request buffer is
 * not static but shared as fnsvc_req_buf, and config_nio_store.c uses it as its
 * app-store scratch instead of a buffer of its own.  Safe because both are
 * scratch for one blocking call: a request is built, sent and dead before the
 * call returns, and no store call runs inside an fnsvc call or its callbacks. */
#ifdef FNSVC_SHARE_REQ_BUF
extern uint8_t fnsvc_req_buf[FNSVC_IO_BUF_SIZE];
#endif

enum {
  FNSVC_STATUS_OK = 0
};

enum {
  FNSVC_ERR_NONE = 0,
  FNSVC_ERR_INVALID_ARG,
  FNSVC_ERR_REQUEST_TOO_LARGE,
  FNSVC_ERR_TRANSPORT,
  FNSVC_ERR_STATUS,
  FNSVC_ERR_BAD_VERSION,
  FNSVC_ERR_SHORT_RESPONSE,
  FNSVC_ERR_ENTRIES_BOUNDS,
  FNSVC_ERR_ENTRY_BOUNDS,
  FNSVC_ERR_UNSUPPORTED  /* firmware has no ListPages */
};

typedef void (*fnsvc_list_cb)(uint8_t is_dir,
                              const char *name,
                              uint32_t size,
                              uint32_t mtime,
                              void *ctx);

int fnsvc_list_directory(const char *uri, fnsvc_list_cb cb, void *ctx);
/* Flags variant preserves bit 7 (name cut) as well as bit 0 (directory).
 * The original function retains its boolean callback for existing clients. */
int fnsvc_list_directory_flags(const char *uri, fnsvc_list_cb cb, void *ctx);
/* Paged listing (ListPages): the device sorts the folder once, directories
 * first, and hands out pages of FNSVC_PAGE_SIZE entries.  The page size must
 * stay fixed while one folder is browsed, because page numbers depend on it.
 * first_entry must be a multiple of FNSVC_PAGE_SIZE.  One call delivers whole
 * pages (as many as fit FNSVC_PAGE_BUDGET bytes) through cb, sets *total to the
 * folder's entry count and *delivered to the entries passed to cb.  refresh
 * makes the device re-read the folder. The callback receives entry flags:
 * bit 0 is directory, bit 7 means the name was cut. Returns 0 on failure; fnsvc_last_error()
 * is FNSVC_ERR_UNSUPPORTED on firmware without ListPages, so callers can fall
 * back to fnsvc_list_directory(). */
#define FNSVC_PAGE_SIZE 4
int fnsvc_list_pages(const char *uri, uint32_t first_entry, uint8_t refresh,
                     fnsvc_list_cb cb, void *ctx, uint32_t *total,
                     uint16_t *delivered);
/* One step of a copy made inside the FujiNet (FileDevice CopyFile). dest may
 * end in '/' to name a folder. Start at offset 0 and pass back next_offset
 * until FNSVC_COPY_DONE. Returns 0 on failure; fnsvc_last_error() is
 * FNSVC_ERR_UNSUPPORTED on firmware without CopyFile. Most callers want
 * config_nio_copy_file(), which repeats the steps. */
#define FNSVC_COPY_OVERWRITE 0x01  /* request: replace dest if it exists */
#define FNSVC_COPY_ABORT     0x02  /* request: give up, remove the partial file */
#define FNSVC_COPY_DONE      0x01  /* reply */
#define FNSVC_COPY_EXISTS    0x02  /* reply: dest exists, nothing was copied */
typedef struct {
  uint8_t flags;
  uint32_t next_offset;
  uint32_t total;
} fnsvc_copy_t;
int fnsvc_copy_step(const char *src, const char *dest, uint32_t offset,
                    uint8_t flags, fnsvc_copy_t *out);
/* Mount `uri` in active disk slot `slot`, with its image type detected by
 * NIO. sector_size_hint is the sector size this machine uses for headerless
 * raw media: NIO applies it only when the image's content does not identify
 * its geometry and its extension is ambiguous (for example .dsk, which is
 * 256-byte sectors on an Apple II and 512 on a Mac). Pass 0 for no hint. See
 * "Detection policy" in fujinet-nio's docs/disk_device_protocol.md. */
int fnsvc_disk_mount(uint8_t slot, const char *uri, uint8_t readonly,
                     uint16_t sector_size_hint);
int fnsvc_disk_unmount(uint8_t slot);
/* DiskDevice Inspect: the geometry and first FNSVC_INSPECT_BOOT bytes of the
 * image at `uri`, without mounting it.  Returns 0 when the firmware has no
 * Inspect or the image cannot be read. */
#define FNSVC_INSPECT_BOOT 4
typedef struct {
  uint16_t sector_size;
  uint32_t sector_count;
  uint16_t boot_len;
  uint8_t boot[FNSVC_INSPECT_BOOT];
} fnsvc_disk_inspection_t;
int fnsvc_disk_inspect(const char *uri, fnsvc_disk_inspection_t *out);
/* FN_DISK_ERR_* (fujinet-nio.h) for the most recent fnsvc_disk_*() call:
 * FN_DISK_ERR_NONE after success, the exact reason after a failure NIO
 * explained, otherwise FN_DISK_ERR_UNREPORTED. */
uint8_t fnsvc_disk_last_error(void);
uint8_t fnsvc_last_error(void);
uint8_t fnsvc_last_status(void);
uint8_t fnsvc_last_raw_error(void);
uint16_t fnsvc_last_response_len(void);

#endif
