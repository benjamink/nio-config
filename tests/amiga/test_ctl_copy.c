#include "check.h"
#include "fake_nio.h"
#include "amiga_ctl.h"
#include "amiga_script.h"

static config_nio_state_t state;
static amiga_ctl_t ctl;
static unsigned polls;
static char reply[128];

static int no_exec(const char *command, char *output, uint16_t cap,
                   void *ctx)
{
  (void) command;
  (void) output;
  (void) cap;
  (void) ctx;
  return 20;
}

static int poll_go_on(void *ctx)
{
  (void) ctx;
  if (!polls++)
    CHECK_STR(state.status, "Copying big.bin: 4K of 10K");
  return 0;
}

static int poll_cancel(void *ctx)
{
  (void) ctx;
  return 1;
}

static void script_out(const char *line, void *ctx)
{
  (void) ctx;
  strncpy(reply, line, sizeof(reply) - 1);
}

static int script(const char *line)
{
  uint16_t ticks = 0;

  return amiga_script_line(&ctl, line, script_out, NULL, &ticks);
}

static void open_host(uint16_t host)
{
  amiga_list_select(&ctl.hosts, host);
  CHECK(amiga_ctl_browse_open(&ctl));
}

void test_ctl_copy(void)
{
  static const fake_dir_entry_t online[] = {
    { CONFIG_NIO_ENTRY_FLAG_DIR, "GAMES", 0, 0 },
    { 0, "big.bin", 10000, 0 },
    { CONFIG_NIO_ENTRY_FLAG_NAME_TRUNCATED, "very_long_na", 1, 1 },
  };
  static const fake_dir_entry_t other[] = { { 0, "old.adf", 100, 0 } };
  static const fake_dir_entry_t has_one[] = { { 0, "big.bin", 7, 0 } };
  unsigned reads;

  fake_nio_reset();
  fake_dir_put("tnfs://fujinet.online/", online, 3);
  fake_dir_put("tnfs://fujinet.online/GAMES/", other, 1);
  fake_dir_put("tnfs://fujinet.diller.org/", other, 1);
  CHECK(config_nio_load(&state));
  amiga_ctl_init(&ctl, &state, 0, 10, no_exec, NULL);

  CHECK(!amiga_ctl_copy_mark(&ctl));       /* not on Browse */
  open_host(2);
  CHECK(amiga_ctl_copy_paste(&ctl, 0, NULL, NULL) == CONFIG_NIO_COPY_FAILED);
  CHECK_STR(state.status, "Use Copy on a file first");

  /* Folders and cut names cannot be marked. */
  CHECK(amiga_ctl_browse_select_name(&ctl, "GAMES"));
  CHECK(!amiga_ctl_copy_mark(&ctl));
  CHECK_STR(state.status, "Pick a file, not a drawer");
  CHECK(amiga_ctl_browse_select_name(&ctl, "very_long_na"));
  CHECK(!amiga_ctl_copy_mark(&ctl));
  CHECK(ctl.copy_uri[0] == 0);

  CHECK(amiga_ctl_browse_select_name(&ctl, "big.bin"));
  CHECK(amiga_ctl_copy_mark(&ctl));
  CHECK_STR(ctl.copy_uri, "tnfs://fujinet.online/big.bin");

  /* Onto itself is refused and keeps the mark. */
  CHECK(amiga_ctl_copy_paste(&ctl, 0, NULL, NULL) == CONFIG_NIO_COPY_REFUSED);
  CHECK_STR(state.status, "Cannot copy a file onto itself");
  CHECK(ctl.copy_uri[0] != 0);

  /* Cancel sends the abort step and leaves no file. */
  open_host(1);
  CHECK(amiga_ctl_copy_paste(&ctl, 0, poll_cancel, NULL) ==
        CONFIG_NIO_COPY_CANCELLED);
  CHECK_STR(state.status, "Copy cancelled");
  CHECK(fake_copy_aborts() == 1);
  CHECK(ctl.copy_uri[0] != 0);
  CHECK(fake_dir_file_size("tnfs://fujinet.diller.org/", "big.bin") == -1);

  /* A failure keeps the mark. */
  fake_copy_fail_at(FAKE_COPY_STEP);
  CHECK(amiga_ctl_copy_paste(&ctl, 0, NULL, NULL) == CONFIG_NIO_COPY_FAILED);
  CHECK_STR(state.status, "Copy failed: error 4 status 5");
  CHECK(ctl.copy_uri[0] != 0);
  fake_copy_fail_at(0xFFFFFFFFUL);

  /* To another host: progress, a re-read listing and no mark left. */
  reads = fake_dir_pages_refreshes();
  polls = 0;
  CHECK(amiga_ctl_copy_paste(&ctl, 0, poll_go_on, NULL) == CONFIG_NIO_COPY_OK);
  CHECK(polls == 2);
  CHECK_STR(state.status, "File copied");
  CHECK(ctl.copy_uri[0] == 0);
  CHECK(fake_dir_pages_refreshes() == reads + 1);
  CHECK(ctl.entries.count == 2);
  CHECK(amiga_ctl_browse_select_name(&ctl, "big.bin"));
  CHECK(fake_dir_file_size("tnfs://fujinet.diller.org/", "big.bin") == 10000);

  /* An existing file is left alone until the user agrees. */
  fake_dir_put("tnfs://fujinet.online/GAMES/", has_one, 1);
  open_host(2);
  CHECK(amiga_ctl_browse_select_name(&ctl, "big.bin"));
  CHECK(amiga_ctl_copy_mark(&ctl));
  CHECK(amiga_ctl_browse_select_name(&ctl, "GAMES"));
  CHECK(amiga_ctl_browse_activate(&ctl));
  CHECK(amiga_ctl_copy_paste(&ctl, 0, NULL, NULL) == CONFIG_NIO_COPY_EXISTS);
  CHECK_STR(state.status, "big.bin exists here: not replaced");
  CHECK(ctl.copy_uri[0] != 0);
  CHECK(fake_dir_file_size("tnfs://fujinet.online/GAMES/", "big.bin") == 7);
  CHECK(amiga_ctl_copy_paste(&ctl, 1, NULL, NULL) == CONFIG_NIO_COPY_OK);
  CHECK(fake_dir_file_size("tnfs://fujinet.online/GAMES/", "big.bin") == 10000);
  CHECK(ctl.copy_uri[0] == 0);

  /* The same through SCRIPT, on old firmware and after forget. */
  CHECK(script("copy") == AMIGA_SCRIPT_ERR);   /* ".." is selected */
  CHECK(script("select big.bin") == AMIGA_SCRIPT_OK);
  CHECK(script("copy") == AMIGA_SCRIPT_OK);
  CHECK(script("parent") == AMIGA_SCRIPT_OK);
  CHECK(script("paste") == AMIGA_SCRIPT_ERR);
  CHECK_STR(reply, "ERR big.bin exists here: not replaced");
  CHECK(script("paste replace") == AMIGA_SCRIPT_OK);
  CHECK(script("select big.bin") == AMIGA_SCRIPT_OK);
  CHECK(script("copy") == AMIGA_SCRIPT_OK);
  fake_copy_unsupported();
  CHECK(script("paste") == AMIGA_SCRIPT_ERR);
  CHECK_STR(reply, "ERR Update FujiNet firmware to copy");
  CHECK(ctl.copy_uri[0] != 0);
  CHECK(script("forget") == AMIGA_SCRIPT_OK);
  CHECK(ctl.copy_uri[0] == 0);
}
