#include "config_nio.h"

#define STATUS_INVALID_REQUEST 2
#define STATUS_DEVICE_BUSY     3

uint8_t config_nio_copy_file(const char *src, const char *dest, uint8_t overwrite,
                             config_nio_copy_progress progress, void *ctx)
{
  fnsvc_copy_t step;
  uint32_t offset;
  uint8_t flags;
  uint8_t error;

  flags = overwrite ? FNSVC_COPY_OVERWRITE : 0;
  offset = 0;
  for (;;) {
    if (!fnsvc_copy_step(src, dest, offset, flags, &step)) {
      error = fnsvc_last_error();
      if (error == FNSVC_ERR_UNSUPPORTED)
        return CONFIG_NIO_COPY_UNSUPPORTED;
      if (error == FNSVC_ERR_STATUS && fnsvc_last_status() == STATUS_INVALID_REQUEST)
        return CONFIG_NIO_COPY_REFUSED;
      if (error == FNSVC_ERR_STATUS && fnsvc_last_status() == STATUS_DEVICE_BUSY)
        return CONFIG_NIO_COPY_BUSY;
      /* After an error status the FujiNet has removed the partial file itself. */
      return CONFIG_NIO_COPY_FAILED;
    }
    if (step.flags & FNSVC_COPY_EXISTS)
      return CONFIG_NIO_COPY_EXISTS;
    if (step.flags & FNSVC_COPY_DONE)
      return CONFIG_NIO_COPY_OK;
    if (step.next_offset <= offset) {
      (void) fnsvc_copy_step(src, dest, offset, FNSVC_COPY_ABORT, &step);
      return CONFIG_NIO_COPY_FAILED;
    }
    offset = step.next_offset;
    if (progress && progress(offset, step.total, ctx)) {
      (void) fnsvc_copy_step(src, dest, offset, FNSVC_COPY_ABORT, &step);
      return CONFIG_NIO_COPY_CANCELLED;
    }
  }
}
