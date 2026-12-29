/* Exercise the real ListPages/ListDirectory parser, independently of the
 * controller fake. The replies are literal FileService wire records. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "fnctl.h"
#include "fnsvc.h"
#include "config_nio.h"

static uint8_t reply[1024];
static uint16_t reply_len;
static uint8_t command_expected;
static uint8_t received_flags;
static char received_name[221];
static unsigned calls;
static uint8_t last_request[64];
static uint16_t last_request_len;

/* CopyFile: the replies to give, in turn. */
typedef struct { uint8_t status; uint8_t flags; uint32_t next; uint32_t total; } copy_reply_t;
static const copy_reply_t *copy_replies;
static unsigned copy_calls;
static unsigned cancel_at;
static uint32_t seen_copied, seen_total;

uint16_t fnctl_last_dos_error(void) { return 0; }
int fnctl_nio_call(uint8_t device, uint8_t command, const void *request,
                   uint16_t request_len, void *response, uint16_t capacity,
                   uint8_t *status, uint16_t *response_len)
{
  last_request_len = request_len;
  memcpy(last_request, request, request_len < sizeof(last_request) ? request_len : sizeof(last_request));
  assert(device == (command == 0x0f ? 0xfc : 0xfe) && command == command_expected && capacity >= reply_len);
  if (command == 8) {
    const copy_reply_t *r = &copy_replies[copy_calls++];
    memset(reply, 0, 12);
    reply[0] = 1; reply[1] = r->flags;
    reply[4] = (uint8_t) r->next; reply[5] = (uint8_t) (r->next >> 8); reply[6] = (uint8_t) (r->next >> 16);
    reply[8] = (uint8_t) r->total; reply[9] = (uint8_t) (r->total >> 8); reply[10] = (uint8_t) (r->total >> 16);
    reply_len = r->status ? 0 : 12;
    memcpy(response, reply, reply_len);
    *response_len = reply_len;
    *status = r->status;
    return 1;
  }
  memcpy(response, reply, reply_len);
  *response_len = reply_len;
  *status = 0;
  return 1;
}

static void record(uint8_t flags, const char *name, uint32_t size,
                   uint32_t mtime, void *ctx)
{
  (void) size; (void) mtime; (void) ctx;
  ++calls;
  received_flags = flags;
  strcpy(received_name, name);
}

static void page_reply(uint8_t entry_flags, uint8_t name_len)
{
  uint16_t data_len = (uint16_t) (2 + name_len + 8);
  memset(reply, 0, sizeof(reply));
  reply[0] = 1; reply[4] = 1; reply[10] = 4; reply[11] = 1;
  reply[12] = 1; reply[13] = (uint8_t) data_len; reply[14] = (uint8_t) (data_len >> 8);
  reply[15] = entry_flags; reply[16] = name_len;
  memset(reply + 17, 'x', name_len);
  reply_len = (uint16_t) (15 + data_len);
  command_expected = 7;
  calls = 0;
}

static void directory_reply(uint8_t entry_flags)
{
  memset(reply, 0, sizeof(reply));
  reply[0] = 1; reply[6] = 1; reply[8] = 19;
  reply[10] = entry_flags; reply[11] = 1; reply[12] = 'x';
  reply_len = 29;
  command_expected = 2;
  calls = 0;
}

static int on_progress(uint32_t copied, uint32_t total, void *ctx)
{
  (void) ctx;
  seen_copied = copied; seen_total = total;
  return cancel_at && copied >= cancel_at;
}

static uint8_t run_copy(const copy_reply_t *replies, uint8_t overwrite)
{
  copy_replies = replies; copy_calls = 0; command_expected = 8; reply_len = 0;
  seen_copied = seen_total = 0;
  return config_nio_copy_file("sd0:/a", "tnfs://h/", overwrite, on_progress, NULL);
}

static void test_copy(void)
{
  static const uint8_t request[] = {
    1, 6, 0, 's', 'd', '0', ':', '/', 'a', 9, 0, 't', 'n', 'f', 's', ':', '/', '/', 'h', '/',
    0x78, 0x56, 0x34, 0x12, 0, 0, 1 };
  static const copy_reply_t two_steps[] = { { 0, 0, 70000, 100000 }, { 0, 1, 100000, 100000 } };
  static const copy_reply_t exists[] = { { 0, 2, 0, 0 } };
  static const copy_reply_t old[] = { { 8, 0, 0, 0 } };
  static const copy_reply_t refused[] = { { 2, 0, 0, 0 } };
  static const copy_reply_t mounted[] = { { 3, 0, 0, 0 } };
  static const copy_reply_t broken[] = { { 0, 0, 500, 900 }, { 5, 0, 0, 0 } };
  static const copy_reply_t stalled[] = { { 0, 0, 500, 900 }, { 0, 0, 500, 900 }, { 0, 0, 0, 0 } };
  fnsvc_copy_t step;

  copy_replies = two_steps; copy_calls = 0; command_expected = 8; reply_len = 0;
  assert(fnsvc_copy_step("sd0:/a", "tnfs://h/", 0x12345678UL, FNSVC_COPY_OVERWRITE, &step));
  assert(last_request_len == sizeof(request) && !memcmp(last_request, request, sizeof(request)));
  assert(step.flags == 0 && step.next_offset == 70000 && step.total == 100000);
  assert(!fnsvc_copy_step("", "tnfs://h/", 0, 0, &step));
  assert(fnsvc_last_error() == FNSVC_ERR_INVALID_ARG);

  assert(run_copy(two_steps, 0) == CONFIG_NIO_COPY_OK && copy_calls == 2);
  assert(seen_copied == 70000 && seen_total == 100000);
  assert(last_request[20] == 0x70 && last_request[21] == 0x11 && last_request[22] == 1); /* 70000 */
  assert(run_copy(exists, 0) == CONFIG_NIO_COPY_EXISTS && copy_calls == 1);
  assert(run_copy(old, 0) == CONFIG_NIO_COPY_UNSUPPORTED);
  assert(run_copy(refused, 0) == CONFIG_NIO_COPY_REFUSED);
  assert(run_copy(mounted, 0) == CONFIG_NIO_COPY_BUSY && copy_calls == 1);
  assert(run_copy(broken, 0) == CONFIG_NIO_COPY_FAILED && copy_calls == 2);
  /* No progress, or the user gives up: the partial file is taken away. */
  assert(run_copy(stalled, 0) == CONFIG_NIO_COPY_FAILED && copy_calls == 3);
  assert(last_request[last_request_len - 1] == FNSVC_COPY_ABORT);
  cancel_at = 1;
  assert(run_copy(two_steps, 1) == CONFIG_NIO_COPY_CANCELLED && copy_calls == 2);
  assert(last_request[last_request_len - 1] == FNSVC_COPY_ABORT);
  cancel_at = 0;
}

static void test_inspect(void)
{
  static const uint8_t request[] = { 1, 0, 0, 0, 0, 4, 0, 5, 0, 's', 'd', '0', ':', '/' };
  static const uint8_t answer[] = { 1, 3, 0x00, 0x02, 0x40, 0x42, 0x0f, 0x00, 4, 0, 'D', 'O', 'S', 1 };
  char uri[FNSVC_MAX_URI + 2];
  fnsvc_disk_inspection_t in;

  command_expected = 0x0f;
  memcpy(reply, answer, sizeof(answer)); reply_len = sizeof(answer);
  assert(fnsvc_disk_inspect("sd0:/", &in));
  assert(last_request_len == sizeof(request) && !memcmp(last_request, request, sizeof(request)));
  assert(in.sector_size == 512 && in.sector_count == 1000000UL && in.boot_len == 4);
  assert(!memcmp(in.boot, "DOS\1", 4));
  reply_len--;                                      /* shorter than it says */
  assert(!fnsvc_disk_inspect("sd0:/", &in));
  reply[8] = 5; reply_len = sizeof(answer);         /* more boot bytes than asked for */
  assert(!fnsvc_disk_inspect("sd0:/", &in));
  memset(uri, 'x', sizeof(uri)); uri[FNSVC_MAX_URI + 1] = 0;
  assert(!fnsvc_disk_inspect(uri, &in) && !fnsvc_disk_inspect("", &in));
}

int main(void)
{
  uint32_t total;
  uint16_t delivered;

  page_reply(0x80, 220);
  assert(fnsvc_list_pages("sd0:/", 0, 0, record, NULL, &total, &delivered));
  assert(calls == 1 && total == 1 && delivered == 1);
  assert(received_flags == 0x80 && strlen(received_name) == 220);
  page_reply(0x81, 1);
  assert(fnsvc_list_pages("sd0:/", 0, 0, record, NULL, &total, &delivered));
  assert(received_flags == 0x81);

  /* The ListPages page index is first_entry / 4 across the 0x10000 boundaries (computed without a 32-bit
   * shift for z88dk). It follows the URI: version(1) + uri_len(2) + "sd0:/"(5). */
  {
    static const uint32_t entries[] = { 0, 4, 0xFFFC, 0x10000, 0x10004, 0x1FFFC, 0x20000, 0x2FFFC, 0x30000,
                                        0x3FFFC };
    unsigned i;

    for (i = 0; i < sizeof(entries) / sizeof(entries[0]); i++) {
      page_reply(0x80, 1);
      assert(fnsvc_list_pages("sd0:/", entries[i], 0, record, NULL, &total, &delivered));
      assert((uint16_t) (last_request[8] | (last_request[9] << 8)) == entries[i] / 4);
    }
    assert(!fnsvc_list_pages("sd0:/", 0x40000UL, 0, record, NULL, &total, &delivered));
  }

  directory_reply(0x80);
  assert(fnsvc_list_directory_flags("sd0:/", record, NULL));
  assert(calls == 1 && received_flags == 0x80);
  directory_reply(0x80);
  assert(fnsvc_list_directory("sd0:/", record, NULL));
  assert(calls == 1 && received_flags == 0); /* legacy boolean contract */
  test_copy();
  test_inspect();
  puts("Amiga FileService wire tests passed");
  return 0;
}
