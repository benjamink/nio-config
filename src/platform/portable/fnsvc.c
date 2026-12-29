#include "fnsvc.h"

#include "fnctl.h"
#include "fujinet-nio.h"

#include <stddef.h>
#include <string.h>

enum {
  NIO_DEVICEID_DISK = 0xFC,
  NIO_DEVICEID_FILE = 0xFE
};

enum {
  NIO_DISK_VERSION = 1,
  NIO_DISK_MOUNT = 0x01,
  NIO_DISK_UNMOUNT = 0x02
};

enum {
  NIO_FILE_VERSION = 1,
  NIO_FILE_LIST_DIRECTORY = 0x02,
  NIO_FILE_LIST_PAGES = 0x07,
  NIO_FILE_COPY = 0x08
};

#ifndef FNSVC_LIST_NAME_MAX
#define FNSVC_LIST_NAME_MAX 220
#endif

#ifdef FNSVC_SHARE_REQ_BUF
uint8_t fnsvc_req_buf[FNSVC_IO_BUF_SIZE];
#define req_buf fnsvc_req_buf
#else
static uint8_t req_buf[FNSVC_IO_BUF_SIZE];
#endif
static uint8_t resp_buf[FNSVC_IO_BUF_SIZE];
static uint8_t last_error;
static uint8_t last_status;
static uint8_t last_raw_error;
static uint16_t last_response_len;
static char list_name[FNSVC_LIST_NAME_MAX + 1];

enum {
  NIO_FILE_LIST_FLAG_COMPACT = 0x01,
  NIO_FILE_LIST_FLAG_SORT_BY_NAME = 0x02,
  NIO_FILE_LIST_RESP_MORE = 0x01,
  NIO_FILE_LIST_RESP_COMPACT = 0x02
};

#define FNSVC_LIST_REQUEST_OVERHEAD 6

#ifndef FNSVC_LIST_MAX_PAYLOAD
#define FNSVC_LIST_MAX_PAYLOAD 420
#endif

static int fail(uint8_t error)
{
  last_error = error;
  return 0;
}

static int service_call(uint8_t device, uint8_t command,
                        const void *request, uint16_t request_len,
                        void *response, uint16_t response_capacity,
                        uint8_t *status, uint16_t *response_len)
{
  if (!fnctl_nio_call(device, command, request, request_len,
                      response, response_capacity, status, response_len)) {
    last_raw_error = (uint8_t) fnctl_last_dos_error();
    return 0;
  }
  last_raw_error = 0;
  return 1;
}

static void put_u16le(uint8_t *p, uint16_t value)
{
  p[0] = (uint8_t) (value & 0xFF);
  p[1] = (uint8_t) ((value >> 8) & 0xFF);
}

static uint16_t get_u16le(const uint8_t *p)
{
  return (uint16_t) p[0] | ((uint16_t) p[1] << 8);
}

static uint32_t get_u32le(const uint8_t *p)
{
  return (uint32_t) p[0]
      | ((uint32_t) p[1] << 8)
      | ((uint32_t) p[2] << 16)
      | ((uint32_t) p[3] << 24);
}

static int list_directory(const char *uri, fnsvc_list_cb cb, void *ctx, uint8_t preserve_flags)
{
  uint16_t uri_len = (uint16_t) strlen(uri);
  uint16_t start = 0;
  uint8_t status;
  uint16_t resp_len;

  if (!cb)
    return fail(FNSVC_ERR_INVALID_ARG);

  last_error = FNSVC_ERR_NONE;
  last_status = 0;
  last_raw_error = 0;
  last_response_len = 0;

  for (;;) {
    uint16_t off = 0;
    uint16_t count;
    uint16_t entries_len;
    uint16_t pos;
    uint16_t idx;
    uint8_t flags;

    /* v1 + uriLen + startIndex + maxPayloadBytes + flags = 6 bytes. */
    if ((size_t) uri_len + FNSVC_LIST_REQUEST_OVERHEAD > sizeof(req_buf))
      return fail(FNSVC_ERR_REQUEST_TOO_LARGE);

    req_buf[off++] = NIO_FILE_VERSION;
    put_u16le(&req_buf[off], uri_len);
    off += 2;
    memcpy(&req_buf[off], uri, uri_len);
    off += uri_len;
    put_u16le(&req_buf[off], start);
    off += 2;
    put_u16le(&req_buf[off], FNSVC_LIST_MAX_PAYLOAD);
    off += 2;
    req_buf[off++] = NIO_FILE_LIST_FLAG_SORT_BY_NAME;

    if (!service_call(NIO_DEVICEID_FILE, NIO_FILE_LIST_DIRECTORY,
                      req_buf, off, resp_buf, sizeof(resp_buf), &status, &resp_len))
      return fail(FNSVC_ERR_TRANSPORT);

    last_status = status;
    last_response_len = resp_len;

    if (status != FNSVC_STATUS_OK)
      return fail(FNSVC_ERR_STATUS);
    if (resp_len < 10)
      return fail(FNSVC_ERR_SHORT_RESPONSE);
    if (resp_buf[0] != NIO_FILE_VERSION)
      return fail(FNSVC_ERR_BAD_VERSION);

    flags = resp_buf[1];
    count = get_u16le(&resp_buf[6]);
    entries_len = get_u16le(&resp_buf[8]);
    if ((uint16_t) (10 + entries_len) > resp_len)
      return fail(FNSVC_ERR_ENTRIES_BOUNDS);

    pos = 10;
    for (idx = 0; idx < count; idx++) {
      uint8_t eflags;
      uint8_t name_len;
      uint32_t size = 0;
      uint32_t mtime = 0;

      if ((uint16_t) (pos + 2) > resp_len)
        return fail(FNSVC_ERR_ENTRY_BOUNDS);
      eflags = resp_buf[pos++];
      name_len = resp_buf[pos++];
      if ((uint16_t) (pos + name_len) > resp_len || name_len >= sizeof(list_name))
        return fail(FNSVC_ERR_ENTRY_BOUNDS);
      memcpy(list_name, &resp_buf[pos], name_len);
      list_name[name_len] = 0;
      pos += name_len;

      if ((flags & NIO_FILE_LIST_RESP_COMPACT) == 0) {
        if ((uint16_t) (pos + 16) > resp_len)
          return fail(FNSVC_ERR_ENTRY_BOUNDS);
        size = get_u32le(&resp_buf[pos]);
        mtime = get_u32le(&resp_buf[pos + 8]);
        pos += 16;
      }

      cb((uint8_t) (eflags & (preserve_flags ? 0x81 : 0x01)), list_name, size, mtime, ctx);
    }

    start = (uint16_t) (start + count);
    if ((flags & NIO_FILE_LIST_RESP_MORE) == 0)
      break;
    if (count == 0)
      return fail(FNSVC_ERR_SHORT_RESPONSE);
  }

  return 1;
}

int fnsvc_list_directory(const char *uri, fnsvc_list_cb cb, void *ctx)
{
  return list_directory(uri, cb, ctx, 0);
}

int fnsvc_list_directory_flags(const char *uri, fnsvc_list_cb cb, void *ctx)
{
  return list_directory(uri, cb, ctx, 1);
}

/* ListPages request: version, uriLen, uri, startPage, pageSize,
 * maxPayloadBytes, listFlags, maxNameBytes.  The reply starts with a 12 byte
 * header; its budget leaves room for the FujiBus framing in a 1024 byte packet
 * (four maximum length names are 920 bytes). */
#define FNSVC_PAGES_HEADER 12
#define FNSVC_PAGE_BUDGET ((FNSVC_IO_BUF_SIZE) >= 1024 ? 960 : \
                           (FNSVC_IO_BUF_SIZE) - FNSVC_PAGES_HEADER - 32)
#define FNSVC_PAGES_FLAG_SORT 0x01
#define FNSVC_PAGES_FLAG_DIRS_FIRST 0x02
#define FNSVC_PAGES_FLAG_REFRESH 0x04
#define FNSVC_PAGES_RESP_MORE 0x01
#define FNSVC_STATUS_UNSUPPORTED 8

/* first_entry / FNSVC_PAGE_SIZE for first_entry < 0x40000, in 16-bit arithmetic. The TRS-80 build avoids
 * 32-bit `/ 4` (sccz80 l_long_asr_u) after a stack imbalance seen in an early build; the emulator checks in
 * docs/trs80-config.md could not reproduce it with z88dk v23854 or v27081, so this is kept as a cheap,
 * equivalent form (test_fnsvc_wire covers the 0x10000 boundaries), not as a known compiler bug. */
static uint16_t first_page(uint32_t first_entry)
{
  uint16_t page = (uint16_t) first_entry / FNSVC_PAGE_SIZE;

  if (first_entry > 0xFFFFUL)
    page += 0x4000;
  if (first_entry > 0x1FFFFUL)
    page += 0x4000;
  if (first_entry > 0x2FFFFUL)
    page += 0x4000;
  return page;
}

int fnsvc_list_pages(const char *uri, uint32_t first_entry, uint8_t refresh,
                     fnsvc_list_cb cb, void *ctx, uint32_t *total,
                     uint16_t *delivered)
{
  uint16_t uri_len;
  uint16_t off = 0;
  uint8_t status;
  uint16_t resp_len;
  uint16_t pos;
  uint8_t pages;
  uint8_t p;
  uint16_t count = 0;

  if (!cb || !total || !delivered || (first_entry % FNSVC_PAGE_SIZE) != 0 ||
      first_entry > 0x3FFFFUL)
    return fail(FNSVC_ERR_INVALID_ARG);
  uri_len = (uint16_t) strlen(uri);
  if ((size_t) uri_len + 12 > sizeof(req_buf))
    return fail(FNSVC_ERR_REQUEST_TOO_LARGE);

  last_error = FNSVC_ERR_NONE;
  last_status = 0;
  last_raw_error = 0;
  last_response_len = 0;
  *delivered = 0;

  req_buf[off++] = NIO_FILE_VERSION;
  put_u16le(&req_buf[off], uri_len);
  off += 2;
  memcpy(&req_buf[off], uri, uri_len);
  off += uri_len;
  put_u16le(&req_buf[off], first_page(first_entry));
  off += 2;
  req_buf[off++] = FNSVC_PAGE_SIZE;
  put_u16le(&req_buf[off], FNSVC_PAGE_BUDGET);
  off += 2;
  req_buf[off++] = (uint8_t) (FNSVC_PAGES_FLAG_SORT | FNSVC_PAGES_FLAG_DIRS_FIRST |
                              (refresh ? FNSVC_PAGES_FLAG_REFRESH : 0));
  req_buf[off++] = 0; /* names up to the firmware's 220 byte limit */

  if (!service_call(NIO_DEVICEID_FILE, NIO_FILE_LIST_PAGES, req_buf, off,
                    resp_buf, sizeof(resp_buf), &status, &resp_len))
    return fail(FNSVC_ERR_TRANSPORT);

  last_status = status;
  last_response_len = resp_len;
  if (status == FNSVC_STATUS_UNSUPPORTED)
    return fail(FNSVC_ERR_UNSUPPORTED);
  if (status != FNSVC_STATUS_OK)
    return fail(FNSVC_ERR_STATUS);
  if (resp_len < FNSVC_PAGES_HEADER)
    return fail(FNSVC_ERR_SHORT_RESPONSE);
  if (resp_buf[0] != NIO_FILE_VERSION)
    return fail(FNSVC_ERR_BAD_VERSION);

  *total = get_u32le(&resp_buf[4]);
  pages = resp_buf[11];
  /* pageCount 0 with "more" set means the page did not fit the budget. */
  if (pages == 0 && (resp_buf[1] & FNSVC_PAGES_RESP_MORE))
    return fail(FNSVC_ERR_SHORT_RESPONSE);

  pos = FNSVC_PAGES_HEADER;
  for (p = 0; p < pages; p++) {
    uint8_t entries;
    uint16_t data_len;
    uint16_t end;
    uint8_t e;

    if ((uint16_t) (pos + 3) > resp_len)
      return fail(FNSVC_ERR_ENTRIES_BOUNDS);
    entries = resp_buf[pos];
    data_len = get_u16le(&resp_buf[pos + 1]);
    pos += 3;
    end = (uint16_t) (pos + data_len);
    if (end > resp_len || end < pos)
      return fail(FNSVC_ERR_ENTRIES_BOUNDS);
    for (e = 0; e < entries; e++) {
      uint8_t eflags;
      uint8_t name_len;

      if ((uint16_t) (pos + 2) > end)
        return fail(FNSVC_ERR_ENTRY_BOUNDS);
      eflags = resp_buf[pos++];
      name_len = resp_buf[pos++];
      if ((uint16_t) (pos + name_len + 8) > end || name_len >= sizeof(list_name))
        return fail(FNSVC_ERR_ENTRY_BOUNDS);
      memcpy(list_name, &resp_buf[pos], name_len);
      list_name[name_len] = 0;
      pos += name_len;
      cb((uint8_t) (eflags & 0x81), list_name, get_u32le(&resp_buf[pos]),
         get_u32le(&resp_buf[pos + 4]), ctx);
      pos += 8;
      count++;
    }
    pos = end;
  }
  *delivered = count;
  return 1;
}

int fnsvc_copy_step(const char *src, const char *dest, uint32_t offset,
                    uint8_t flags, fnsvc_copy_t *out)
{
  uint16_t src_len;
  uint16_t dest_len;
  uint16_t off;
  uint16_t resp_len;
  uint8_t status;

  if (!src || !src[0] || !dest || !dest[0] || !out)
    return fail(FNSVC_ERR_INVALID_ARG);
  src_len = (uint16_t) strlen(src);
  dest_len = (uint16_t) strlen(dest);
  /* version, two lengths, offset, maxBytes, flags */
  if (src_len > FNSVC_MAX_URI || dest_len > FNSVC_MAX_URI ||
      (size_t) src_len + dest_len + 12 > FNSVC_IO_BUF_SIZE)
    return fail(FNSVC_ERR_REQUEST_TOO_LARGE);

  last_error = FNSVC_ERR_NONE;
  last_status = 0;
  last_raw_error = 0;
  last_response_len = 0;

  req_buf[0] = NIO_FILE_VERSION;
  put_u16le(&req_buf[1], src_len);
  memcpy(&req_buf[3], src, src_len);
  off = (uint16_t) (3 + src_len);
  put_u16le(&req_buf[off], dest_len);
  off += 2;
  memcpy(&req_buf[off], dest, dest_len);
  off = (uint16_t) (off + dest_len);
  put_u16le(&req_buf[off], (uint16_t) (offset & 0xFFFFUL));
  put_u16le(&req_buf[off + 2], (uint16_t) (offset >> 16));
  put_u16le(&req_buf[off + 4], 0);  /* as much as the device does in one step */
  req_buf[off + 6] = flags;
  off += 7;

  if (!service_call(NIO_DEVICEID_FILE, NIO_FILE_COPY, req_buf, off,
                    resp_buf, sizeof(resp_buf), &status, &resp_len))
    return fail(FNSVC_ERR_TRANSPORT);
  last_status = status;
  last_response_len = resp_len;
  if (status == FNSVC_STATUS_UNSUPPORTED)
    return fail(FNSVC_ERR_UNSUPPORTED);
  if (status != FNSVC_STATUS_OK)
    return fail(FNSVC_ERR_STATUS);
  if (resp_len < 12)
    return fail(FNSVC_ERR_SHORT_RESPONSE);
  if (resp_buf[0] != NIO_FILE_VERSION)
    return fail(FNSVC_ERR_BAD_VERSION);
  out->flags = resp_buf[1];
  out->next_offset = get_u32le(&resp_buf[4]);
  out->total = get_u32le(&resp_buf[8]);
  return 1;
}

uint8_t fnsvc_last_error(void)
{
  return last_error;
}

uint8_t fnsvc_last_status(void)
{
  return last_status;
}

uint8_t fnsvc_last_raw_error(void)
{
  return last_raw_error;
}

uint16_t fnsvc_last_response_len(void)
{
  return last_response_len;
}

static uint8_t disk_last_error = FN_DISK_ERR_NONE;

/* Record a DiskDevice call's outcome. NIO sends {version, DiskError} with
 * every failure, so fnsvc_disk_last_error() can say exactly why. */
static int disk_result(int called, uint8_t status, uint16_t resp_len)
{
  if (!called) {
    disk_last_error = FN_DISK_ERR_UNREPORTED;
    return 0;
  }
  if (status == FNSVC_STATUS_OK) {
    disk_last_error = FN_DISK_ERR_NONE;
    return 1;
  }
  disk_last_error = (resp_len == 2 && resp_buf[0] == NIO_DISK_VERSION)
                        ? resp_buf[1] : FN_DISK_ERR_UNREPORTED;
  return 0;
}

uint8_t fnsvc_disk_last_error(void)
{
  return disk_last_error;
}

int fnsvc_disk_mount(uint8_t slot, const char *uri, uint8_t readonly,
                     uint16_t sector_size_hint)
{
  uint8_t status;
  uint16_t resp_len;
  uint16_t uri_len = (uint16_t) strlen(uri);
  uint16_t off = 0;

  if (slot >= FNCTL_MAX_UNITS || uri_len == 0 ||
      (size_t) 8 + uri_len > sizeof(req_buf))
    return 0;

  req_buf[off++] = NIO_DISK_VERSION;
  req_buf[off++] = (uint8_t) (slot + 1);
  req_buf[off++] = (uint8_t) ((readonly ? 0x01 : 0x00) | 0x02);
  req_buf[off++] = 0x00;
  put_u16le(&req_buf[off], sector_size_hint);
  off += 2;
  put_u16le(&req_buf[off], uri_len);
  off += 2;
  memcpy(&req_buf[off], uri, uri_len);
  off += uri_len;

  if (!service_call(NIO_DEVICEID_DISK, NIO_DISK_MOUNT,
                      req_buf, off, resp_buf, 32, &status, &resp_len))
    return disk_result(0, 0, 0);
  return disk_result(1, status, resp_len);
}

int fnsvc_disk_unmount(uint8_t slot)
{
  uint8_t status;
  uint16_t resp_len;

  if (slot >= FNCTL_MAX_UNITS)
    return 0;
  req_buf[0] = NIO_DISK_VERSION;
  req_buf[1] = (uint8_t) (slot + 1);

  if (!service_call(NIO_DEVICEID_DISK, NIO_DISK_UNMOUNT,
                      req_buf, 2, resp_buf, 16, &status, &resp_len))
    return disk_result(0, 0, 0);
  return disk_result(1, status, resp_len);
}
