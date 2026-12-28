/* Apart from fnsvc.c so that front ends which do not inspect images do not carry it: not
 * every linker leaves out a function nobody calls. */
#include "fnsvc.h"

#include "fnctl.h"

#include <string.h>

#define NIO_DEVICEID_DISK 0xFC
#define NIO_DISK_VERSION 1
#define NIO_DISK_INSPECT 0x0F
#define REQUEST_HEADER 9
#define REPLY_HEADER 10

static uint8_t request[REQUEST_HEADER + FNSVC_MAX_URI];

static uint16_t get_u16le(const uint8_t *p)
{
  return (uint16_t) (p[0] | ((uint16_t) p[1] << 8));
}

int fnsvc_disk_inspect(const char *uri, fnsvc_disk_inspection_t *out)
{
  uint8_t reply[REPLY_HEADER + FNSVC_INSPECT_BOOT];
  uint8_t status;
  uint16_t reply_len;
  uint16_t uri_len = (uint16_t) strlen(uri);
  uint16_t boot_len;

  if (uri_len == 0 || uri_len > FNSVC_MAX_URI)
    return 0;
  memset(request, 0, REQUEST_HEADER);    /* no slot (inspects the URI), detect the type, no sector-size hint */
  request[0] = NIO_DISK_VERSION;
  request[5] = FNSVC_INSPECT_BOOT;
  request[7] = (uint8_t) uri_len;
  request[8] = (uint8_t) (uri_len >> 8);
  memcpy(&request[REQUEST_HEADER], uri, uri_len);

  if (!fnctl_nio_call(NIO_DEVICEID_DISK, NIO_DISK_INSPECT, request,
                      (uint16_t) (REQUEST_HEADER + uri_len),
                      reply, sizeof(reply), &status, &reply_len))
    return 0;
  if (status != FNSVC_STATUS_OK || reply_len < REPLY_HEADER ||
      reply[0] != NIO_DISK_VERSION)
    return 0;
  boot_len = get_u16le(&reply[8]);
  if (boot_len > FNSVC_INSPECT_BOOT || reply_len != (uint16_t) (REPLY_HEADER + boot_len))
    return 0;
  out->sector_size = get_u16le(&reply[2]);
  out->sector_count = get_u16le(&reply[4]) | ((uint32_t) get_u16le(&reply[6]) << 16);
  out->boot_len = boot_len;
  memcpy(out->boot, &reply[REPLY_HEADER], boot_len);
  return 1;
}
