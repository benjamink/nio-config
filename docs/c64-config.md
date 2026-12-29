# C64 config

`config-nio` for the C64 is the launcher in `src/platform/compact/` (`compact_app.c` and
`compact_core.c`), which the Atari builds too, over the C64's own screen and keyboard in
`src/platform/c64/`; [its README](../src/platform/compact/README.md) lists what a machine
provides. [The Atari's document](atari-config.md) describes the tabs, the data
it keeps and how booting works; this one covers what differs.

Run it from the boot disk with `LOAD"*",8,1` and `RUN`.

## Keys

| Key | Does |
|---|---|
| Cursor keys, or a joystick in port 2 | Move |
| RETURN, or fire | Choose |
| F1 | Mount the assigned drives and restart the machine |
| F3 or HOME | Change tab |
| F5 | Run the FujiNet demo from the boot disk |
| F7 or H | Help |
| RUN/STOP or the left-arrow key | Cancel; in Browse, forget a marked file |
| DEL | Up a level, and erase when editing |
| C= and @ | Underscore, in a URI |
| C | In Browse, mark the file to copy |
| P | In Browse, copy the marked file into this folder |

Copying works as [on the Atari](atari-config.md#copying-a-file), with RUN/STOP or the
left-arrow key in place of ESC.

## Screen

Text is on the VIC-II's own screen in the lower/upper case character set, since URIs are
case sensitive. The app uses the top 24 of its 25 rows. The VIC-II has one background
colour, so the Atari's coloured row bars (title, selection, errors) are reverse video here.

## Strings

The app and the library compile with no cc65 target (`-t none`, with `__C64__` and
`__CBM__` defined by hand) and link as a c64 program. cc65's `c64` target would turn every
string literal into PETSCII, and everything that crosses FujiBus is ASCII. The strings stay
in ASCII, and only `c64_scr.c` and `c64_input.c` convert: to screen codes, and from PETSCII.

## Drives

D1-D8 in the app are devices 8-15. DiskDevice slot 1 is device 8.

## Memory

The program loads at `$0801` with cc65's usual BASIC stub, and the startup code banks BASIC
out, which leaves up to `$CFFF`. The stack takes the top 2 KB, so code, data and buffers have
`$0801` to `$C7FF`, about 49 KB. They end at `$B688` (the file is about 38 KB; the buffers
that nothing clears follow it in memory), which leaves 4,471 bytes
(`makefiles/cc65-c64-nio.cfg`, and `build/c64/bin/config-nio.map`). The build prints that
figure and refuses a program with less than 512 bytes left (`scripts/check_c64_layout.py`),
so growth is noticed before the linker fails. The app's assembly passes arguments in zero
page, which is why the configuration gives it BASIC's. The app never returns to BASIC as it
found it: F1 leaves through the reset vector.

## The demo

F5 loads and runs `FUJIDEMO` from drive 8, which is the boot disk until F1 mounts something
else. The demo's sources and build are in `repos/nio-core-apps`. The program loads over the
app, so `src/platform/c64/c64_run.s` copies itself to the cassette buffer, sets the KERNAL and
BASIC up again, and uses BASIC's own steps to load and run it. If the file isn't there, the
result is the usual `?FILE NOT FOUND ERROR` and `READY.`, and `LOAD"*",8,1` gets back to the app.

F5 needs the stock KERNAL and BASIC V2 ROMs. `c64_run.s` calls fixed addresses in BASIC (`$A533`,
`$A644`, `$A659`, `$A7AE`) and in the KERNAL (`$E3BF`, `$E453`), so a replacement KERNAL such as
JiffyDOS, or a cartridge that takes BASIC over, makes F5 fail. The rest of the app uses only the
KERNAL's jump table, as the firmware's drive and NIO channel expect.
