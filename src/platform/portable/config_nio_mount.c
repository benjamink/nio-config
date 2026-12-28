#include "config_nio.h"
#include "fujinet-nio.h"

#include <string.h>

/* A short, specific reason for the last failed mount. */
static const char *mount_failure(void)
{
  switch (fnsvc_disk_last_error()) {
  case FN_DISK_ERR_GEOMETRY_REQUIRED: return "Mount: sector size needed";
  case FN_DISK_ERR_INVALID_GEOMETRY:  return "Mount: wrong sector size";
  case FN_DISK_ERR_FILE_NOT_FOUND:    return "Mount: image not found";
  case FN_DISK_ERR_BAD_IMAGE:         return "Mount: bad image";
  case FN_DISK_ERR_UNSUPPORTED_TYPE:  return "Mount: unsupported type";
  default:                            return "Mount failed";
  }
}

/* Sector size NIO should use for a mapped image whose geometry it cannot
 * work out from content or an unambiguous extension. 512 suits the raw
 * media of CONFNIO's current machines; a platform whose raw media differs
 * (Apple II 256, Atari 128/256) should pass its own. */
#define CONFIG_NIO_SECTOR_SIZE_HINT 512

int config_nio_mount_mappings(config_nio_state_t *state)
{
  uint8_t unit;
  uint8_t mounted;

  if (!state)
    return 0;

  mounted = 0;
  for (unit = 0; unit < FNCTL_MAX_UNITS; unit++) {
    config_nio_mapping_t mapping;
    config_nio_slot_t slot;

    if (!config_nio_mapping_get(state, unit, &mapping))
      continue;
    if (!mapping.valid)
      continue;
    if (!config_nio_read_slot(mapping.slot, &slot) ||
        !slot.enabled || !slot.uri[0]) {
      config_nio_set_status(state, "Mapped slot is empty");
      continue;
    }
    if (!fnsvc_disk_mount(unit, slot.uri,
                          (uint8_t) (mapping.readonly ||
                                     strcmp(slot.mode, "r") == 0),
                          CONFIG_NIO_SECTOR_SIZE_HINT)) {
      config_nio_set_status(state, mount_failure());
      continue;
    }
    if (!fnctl_set_unit_slot(unit, unit)) {
      config_nio_set_status(state, "Drive map failed");
      continue;
    }
    mounted++;
  }

  config_nio_set_status(state, mounted ? "Mounted mappings" : "No mappings mounted");
  return mounted > 0;
}
