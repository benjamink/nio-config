#include "config_nio.h"

#include <string.h>

static int has_scheme_or_prefix(const char *s)
{
  const char *p;

  p = s;
  while (*p && *p != '/' && *p != '\\') {
    if (*p == ':')
      return 1;
    p++;
  }
  return 0;
}

static int append_text(char *out, uint16_t cap, uint16_t *pos, const char *s)
{
  uint16_t len;

  len = (uint16_t) strlen(s);
  if ((uint16_t) (*pos + len) >= cap)
    return 0;
  memcpy(&out[*pos], s, len);
  *pos = (uint16_t) (*pos + len);
  out[*pos] = 0;
  return 1;
}

int config_nio_set_status(config_nio_state_t *state, const char *msg)
{
  uint16_t i;
  uint16_t cap;

  if (!state)
    return 0;
  if (!msg)
    msg = "";
  cap = (uint16_t) sizeof(state->status);
  for (i = 0; (uint16_t) (i + 1) < cap && msg[i]; i++)
    state->status[i] = msg[i];
  state->status[i] = 0;
  return 1;
}

int config_nio_compose_uri(const char *host, const char *path,
                           const char *leaf, char *out, uint16_t cap)
{
  uint16_t pos;
  uint16_t host_len;
  int needs_slash;

  if (!host || !*host || !out || cap == 0)
    return 0;

  out[0] = 0;
  pos = 0;

  if (!has_scheme_or_prefix(host)) {
    if (!append_text(out, cap, &pos, "tnfs://"))
      return 0;
  }

  if (!append_text(out, cap, &pos, host))
    return 0;

  host_len = (uint16_t) strlen(host);
  needs_slash = host_len == 0 || host[host_len - 1] != '/';
  if (path && *path) {
    if (needs_slash && !append_text(out, cap, &pos, "/"))
      return 0;
    if (!append_text(out, cap, &pos, path))
      return 0;
  } else if (leaf && *leaf) {
    if (needs_slash && !append_text(out, cap, &pos, "/"))
      return 0;
  } else if (!has_scheme_or_prefix(host) && needs_slash) {
    if (!append_text(out, cap, &pos, "/"))
      return 0;
  }

  if (leaf && *leaf) {
    if (pos > 0 && out[pos - 1] != '/' && !append_text(out, cap, &pos, "/"))
      return 0;
    if (!append_text(out, cap, &pos, leaf))
      return 0;
  }

  return 1;
}
