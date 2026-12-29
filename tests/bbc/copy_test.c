/* Request building, state handling and response parsing of the BBC copy
 * assembly (src/platform/bbc/ui/ui_copy.s), run under soft65c02. The script
 * picks one scenario per run through test_case. */
#include <stdint.h>
#include <string.h>

#define URI_MAX 128
#define OVERWRITE 1
#define ABORT 2
#define DONE 1
#define EXISTS 2

void copy_mark(void);
void copy_paste(void);
void draw_copy_status(void);
extern char copy_src[URI_MAX + 1];

extern char test_output[];
extern uint8_t test_output_len, test_keys[8], test_acks;

uint8_t test_state[8];          /* [5] is entry_count */
uint8_t selected_entry;
char uri_buf[URI_MAX + 1];
uint8_t fnsvc_bbc_resp_buf[2 * URI_MAX + 12];

uint8_t test_case;
uint8_t test_result[2];         /* first failed check, checks run */

static uint8_t entry_flags;
static const char *entry_name = "game.ssd";
static const char *folder = "host:/games";

/* Scripted device replies, one per request. */
typedef struct {
    uint8_t result, flags, length, escape;
    uint32_t next, total;
} reply_t;
static reply_t replies[4];
static uint8_t calls, fetches, invalidations, prompt_key;
static struct {
    uint16_t length;
    uint8_t flags;
    uint32_t offset;
} sent[4];
static uint8_t first_request[2 * URI_MAX + 12];

uint8_t __fastcall__ config_nio_bbc_entry_get(uint8_t index, char *entry)
{
    entry[0] = entry_flags;
    strcpy(entry + 1, entry_name);
    return index == selected_entry;
}

uint8_t __fastcall__ compose_browse_uri(const char *leaf)
{
    strcpy(uri_buf, folder);
    if (*leaf) {
        strcat(uri_buf, "/");
        strcat(uri_buf, leaf);
    }
    return 1;
}

void config_nio_bbc_invalidate_slot_cache(void) { ++invalidations; }
int fetch_browse_page(void) { ++fetches; return 1; }
char cgetc(void) { return prompt_key; }

uint8_t __fastcall__ fn_bbc_file_call(uint8_t command, const uint8_t *request,
                                      uint16_t request_len, uint8_t *response,
                                      uint16_t capacity, uint16_t *response_len)
{
    const reply_t *reply = &replies[calls];
    const uint8_t *tail = request + request_len - 7;

    if (command != 8 || capacity != sizeof(fnsvc_bbc_resp_buf))
        return 0xEE;
    if (!calls)
        memcpy(first_request, request, request_len);
    sent[calls].length = request_len;
    memcpy(&sent[calls].offset, tail, 4);
    sent[calls].flags = tail[6];
    ++calls;
    if (reply->escape) {
        test_keys[0] = 'x';
        test_keys[1] = 0x1B;
    }
    response[0] = 1;
    response[1] = reply->flags;
    response[2] = response[3] = 0;
    memcpy(response + 4, &reply->next, 4);
    memcpy(response + 8, &reply->total, 4);
    *response_len = reply->length ? reply->length : 12;
    return reply->result;
}

static void check(uint8_t ok)
{
    ++test_result[1];
    if (!ok && !test_result[0])
        test_result[0] = test_result[1];
}

static uint8_t shows(const char *text)
{
    return strstr(test_output, text) != 0;
}

static void clear_screen(void)
{
    memset(test_output, 0, 251);
    test_output_len = 0;
}

static void status(void)
{
    clear_screen();
    draw_copy_status();
}

static void mark(void)
{
    test_state[5] = 1;
    copy_mark();
}

static void test_marking(void)
{
    status();                   /* nothing to show: the row is left alone */
    check(test_output_len == 0);
    copy_paste();
    status();
    check(calls == 0 && shows("C marks a file to copy first"));

    entry_flags = 1;
    mark();
    status();
    check(!copy_src[0] && shows("Folders cannot be copied"));
    entry_flags = 0x80;
    mark();
    status();
    check(!copy_src[0] && shows("Name too long to copy"));

    entry_flags = 0;
    mark();
    check(!strcmp(copy_src, "host:/games/game.ssd"));
    status();
    check(shows("\x83P pastes: host:/games/game.ssd"));
    mark();                     /* C on the marked file drops the mark */
    status();
    check(!copy_src[0] && shows("Copy mark dropped"));
    mark();
    entry_name = "other.ssd";   /* C on another file replaces it */
    mark();
    check(!strcmp(copy_src, "host:/games/other.ssd"));
}

static void test_copy(void)
{
    static const uint8_t expected[] = {
        1,
        20, 0, 'h','o','s','t',':','/','g','a','m','e','s','/',
               'g','a','m','e','.','s','s','d',
        8, 0, 's','d','0',':','/','i','n','/',
        0, 0, 0, 0,  0, 0,  0
    };

    mark();
    folder = "sd0:/in";         /* sent with the trailing '/' */
    replies[0].next = 12288UL;
    replies[0].total = 368640UL;
    replies[1].next = 368640UL;
    replies[1].total = 368640UL;
    replies[1].flags = DONE;
    clear_screen();
    copy_paste();
    check(calls == 2 && invalidations == 1);
    check(sent[0].length == sizeof(expected) &&
          !memcmp(first_request, expected, sizeof(expected)));
    check(sent[1].offset == 12288UL && sent[1].flags == 0);
    check(shows("Copying...  ESC=stop"));
    check(shows("Copying 12K of 360K, ESC=stop"));
    check(!copy_src[0] && fetches == 1);
    status();
    check(shows("File copied"));
    status();                   /* a message is shown once */
    check(test_output_len == 0);
}

static void test_replace(void)
{
    mark();
    replies[0].flags = EXISTS;
    prompt_key = 'n';
    clear_screen();
    copy_paste();
    check(shows("Replace existing file? Y/N"));
    check(calls == 1 && copy_src[0] && fetches == 0);
    status();
    check(shows("Not replaced"));

    calls = 0;
    replies[1].flags = DONE;
    prompt_key = 'Y';
    copy_paste();
    check(calls == 2 && sent[0].flags == 0);
    check(sent[1].flags == OVERWRITE && sent[1].offset == 0);
    check(!copy_src[0] && fetches == 1);
}

static void test_cancel(void)
{
    mark();
    replies[0].next = 4096UL;
    replies[0].total = 0xFFFFFFFFUL;
    replies[1].next = 1024000000UL;
    replies[1].total = 0xFFFFFFFFUL;
    replies[2].next = 1024004096UL;
    replies[2].total = 0xFFFFFFFFUL;
    replies[2].escape = 1;
    clear_screen();
    copy_paste();
    check(shows("Copying 4K of 4194303K, ESC=stop"));
    check(shows("Copying 1000000K of 4194303K, ESC=stop"));
    check(calls == 4 && test_acks == 1 && test_keys[0] == 0);
    check(sent[3].flags == ABORT && sent[3].offset == 1024004096UL);
    check(copy_src[0] && fetches == 0);
    status();
    check(shows("Copy cancelled"));
}

/* Escape pressed during the last step is consumed, not left to quit. */
static void test_late_escape(void)
{
    mark();
    replies[0].flags = DONE;
    replies[0].escape = 1;
    copy_paste();
    check(calls == 1 && test_acks == 1 && test_keys[0] == 0);
    check(!copy_src[0] && fetches == 1);
}

static void failed_with(uint8_t result, uint8_t length, const char *message)
{
    calls = 0;
    replies[0].result = result;
    replies[0].length = length;
    copy_paste();
    status();
    check(calls == 1 && copy_src[0] && fetches == 0 && shows(message));
}

static void test_failures(void)
{
    mark();
    failed_with(8, 0, "Update FujiNet firmware to copy");
    failed_with(2, 0, "Copy refused: same file or folder");
    failed_with(3, 0, "File is mounted: unmount it first");
    failed_with(5, 0, "Copy failed");
    failed_with(0, 11, "Copy failed");
}

/* The longest URIs the UI composes need a 268-byte request. */
static void test_longest(void)
{
    static char name[URI_MAX + 1], dest[URI_MAX + 1];

    memset(name, 'a', URI_MAX);
    memcpy(copy_src, name, URI_MAX + 1);
    memset(dest, 'b', URI_MAX - 1);
    folder = dest;              /* 127 + '/' = 128 */
    replies[0].flags = DONE;
    copy_paste();
    check(calls == 1 && sent[0].length == 268);
    check(first_request[1] == URI_MAX && first_request[131] == URI_MAX);
    check(first_request[260] == '/' && !copy_src[0]);

    memset(dest, 'b', URI_MAX); /* no room left for the '/' */
    memcpy(copy_src, name, URI_MAX + 1);
    calls = 0;
    copy_paste();
    status();
    check(calls == 0 && copy_src[0] && shows("Path too long to copy"));
}

void test_func(void)
{
    switch (test_case) {
    case 0: test_marking(); break;
    case 1: test_copy(); break;
    case 2: test_replace(); break;
    case 3: test_cancel(); break;
    case 4: test_late_escape(); break;
    case 5: test_failures(); break;
    case 6: test_longest(); break;
    }
}

