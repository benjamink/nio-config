# TRS-80 Model 4/4P config-nio (`CONFIG/CMD`)

Full-screen configuration for a Model 4/4P running LS-DOS 6.3.x, equivalent to the MS-DOS config-nio:
**Hosts**, **Browse** (files left, `:0`-`:7` drives right), **Slots** and **Setup** (Wi-Fi and
preferences). 80x24 ASCII text. Written in C for z88dk (sccz80); the state, store and FujiNet service
layers are the shared ones in `src/platform/portable/`, so the saved hosts, mappings, slot catalogue and
preferences are the same records every other platform reads.

**Status: verified in MAME (`trs80m4p`) against a fake fujinet-nio; not yet verified on a real 4P.**

## Keys

The 4P has no ESC or TAB key, and its arrows are control codes (measured in MAME), so:

| Key | Action |
|---|---|
| Up / Down | move |
| SHIFT+Up / SHIFT+Down | page up / down |
| SHIFT+Left / SHIFT+Right | previous / next tab |
| Right arrow (code 09h) | TAB: switch Files / Drives pane |
| Left arrow (code 08h, Backspace) | up a folder in Browse (from the Drives pane: back to the Files pane); deletes a character in text fields |
| ENTER | open folder, mount the image on the selected drive, accept |
| BREAK | cancel a prompt; quit |
| H B S W | jump to Hosts / Browse / Slots / Setup |
| Q | quit |
| X / R | (drives) eject / toggle read-only; (Browse files) R reloads the folder |
| C P | (Browse) mark the selected file for copying / paste it into the folder on screen |
| X | (Browse files) forget the marked file |
| A E D | (Hosts) add / edit / delete a host |
| N J D Z | (Setup) scan Wi-Fi, join by name, date order, file size style |

Letter commands work in either case. There is no reverse video: the selected row is marked `>`. Text fields edit at
the end only.

## Copying a file

`C` on a file in Browse marks it; the line under the list then names it. Go to any host and folder and press `P`.
The FujiNet makes the copy itself. CONFIG asks before replacing a file of the same name (`Y` replaces), shows the
progress and re-reads the folder afterwards. **Hold** BREAK to cancel, which removes the incomplete file: interrupts
are off during each step (about half a second), so a short tap can go unnoticed. Folders cannot be copied, and a name
too long for this client is refused. The mark is kept after a failure or a declined replace; `X` forgets it. Firmware
without the copy command answers "Update FujiNet firmware to copy".

Rules, the Browse pane divider and the active tab are drawn with the Model 4 2x3 block graphics
(`src/platform/trs80/trs80_glyphs.h`); the active tab stands between half-block sides with a gap in
the rule beneath it. The MAME screen dump shows those bytes as `#`, so tests see the active tab as
`#Browse#`.

At start-up CONFIG shows a splash while it loads: the config-nio logo from
`images/config-nio-160x96x4.png` in 2x3 blocks inside a block frame, with "config nio" and the loading line
as text. `python3 trs80/tools/mksplash.py` regenerates `src/platform/trs80/trs80_splash_data.h` (run-length
coded cells, drawn by `con_rle()`). The coded logo is the initial contents of `uri_buf`/`name_buf` in
`config_ui.c`: it is drawn before the first FujiNet request and then overwritten, so it costs no memory, only
384 bytes of the /CMD.

## Files

- `trs80/` Makefile, `crt0.asm`, `config.c`; sources in `src/platform/trs80/` (`config_ui.c` screens,
  `trs80_console.*` over the LS-DOS `@VDCTL`/`@KEY` SVCs, `ui_widgets.*`, `fnctl_trs80.c`/`nio_glue.asm`
  transport glue, `wifi_trs80.c`).
- Build limits (`trs80/Makefile`): 4 hosts, 12 browse entries per page, 127-byte URIs.
- `make trs80` builds `trs80/build/config.bin`; `make test-trs80-host` runs the host widget tests.

## Mounting and FUJIDRV

CONFIG asks the FujiNet to mount the image and records it in the slot catalogue and drive map. Drives `:1`-`:7`
also need the LS-DOS serial driver (`FUJIDRV :n`). CONFIG checks each mounted drive's DCT (`@GTDCT`): if it is still
the disabled stub `nioboot` leaves, the drive is remembered, and when you quit CONFIG runs
`FUJIDRV :a :b ...` for those drives itself (`@CMNDI`). It cannot install the driver while running, because the
driver lowers HIGH$ over memory CONFIG's client occupies. The mount message says "FUJIDRV runs when you quit".
`FUJIDRV` accepts several drives in one command for this reason. Drives that already have a driver are not touched.

### Drive `:0` is protected

`:0` holds the boot disk (LS-DOS, the F* commands and CONFIG itself). CONFIG shows it as `(boot disk)`, starts with
`:2` selected (`:1` stays free for a second physical floppy: `SYSTEM (DRIVE=1,ENABLE)`), and refuses to mount, eject, edit or flip read-only on `:0`. Use `FMOUNT :0 <uri>` to replace
the boot disk deliberately.

## Screen updates

Moving a selection (Up/Down) repaints only the old and new rows (plus the `n/total` counter), not the screen.
A scroll, a page change or any other key repaints the whole screen. Each row is written as one string.

## Memory map

The program loads at 3000h and must end below D000h, where the boot-disk repo's `nioclient_config.asm` (the
SLIP/UART transport, entry `nio_request` at D003h) is loaded in the same `/CMD`. `trimbss.sh` cuts the
uninitialised data from the file and fails the build if the image would leave less than 384 bytes (`STACK_RESERVE`) below D000h: the stack grows
down from D000h into the top of the uninitialised data. LS-DOS enters at
SP near 02DCh; `crt0.asm` moves the stack to D000h. Interrupts are off while a request is in flight.

To fit, the build uses z88dk's `-O3` peephole rules, the widgets and screens share one line buffer (`ui_line`),
`wifi_trs80.c` borrows `fnsvc_req_buf` for its request and reply, and `config_ui.c` builds strings through a few
`__FASTCALL__` helpers. Under sccz80 a `static` local costs much less code than a stack local.

## z88dk pitfalls (found the hard way)

- `-O0` fixes nothing and makes the image 44 KB. Do not use it.
- 32-bit `+` and unsigned `>>`/`/ 4` on `uint32_t` (`l_long_add`, `l_long_asr_u`): an early build showed
  the stack unbalanced after them (arguments after them read the wrong slot). **Not reproduced**: running
  the original expressions in z88dk's Z80 emulator with z88dk v23854 and v27081 (the boot repo's CI image,
  `z88dk/z88dk:20261116`) gave correct results and a balanced stack. `fnsvc_list_pages` and `config_ui.c`
  still do page arithmetic in 16 bits: it is equivalent (checked for all 65,536 `first_entry` values and
  at the 0x10000 boundaries in `tests/amiga/test_fnsvc_wire.c`) and cheaper. If someone reproduces the
  imbalance, record the z88dk version and a minimal case here. 32-bit compare, `%`, `/ 10` work.
- Library code placed after `bss` in `crt0.asm`'s section list is cut from the `/CMD`; keep that order.
- `fujinet-nio-lib`'s `fn_wifi.c` does not compile under sccz80, so Wi-Fi uses `wifi_trs80.c`.

## Tests

The cheapest test that fails for each layer. Anyone with z88dk and gcc can run `make trs80` (build and
memory-map check) and `make test-trs80-host` (console and widget tests); CI runs the latter.

The end-to-end tests live in the boot-disk repo (`boot-trs80-4p`), which is **not published yet** (its
licensing is unresolved), so they cannot be run from this repository alone. They are: `MAME_TESTS=1 python3 -m unittest tests.test_mame_config` boots LS-DOS in MAME, runs the `/CMD` with a
fake fujinet-nio on the serial pty and asserts on screen text and recorded requests (hello, widgets,
fnsvc, store, browse/mount/eject, hosts, Wi-Fi/prefs). `tools/demo_config.py` there opens a MAME window with
CONFIG running against the fake. Link that repo here once it is public.

## Boot disk

`tools/make_boot_image.py` (boot-disk repo, not published yet) adds `CONFIG/CMD` (program + client). It needs about 22 granules, so it
drops LS-DOS BASIC (`BASIC/CMD`, `BASIC/OV1`, `BASIC/OV2`, `BREF/CMD`) on top of `HELP/CMD` and `DOS/HLP`;
`--no-config` keeps BASIC, `--drop NAME/EXT` removes more. It fails loudly if CONFIG does not fit.
