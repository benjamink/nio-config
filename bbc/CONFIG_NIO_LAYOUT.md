# BBC config-nio screen layout

`bbc/config_nio_layout.json` is the source of truth for dynamic text positions on the MODE 7 config-nio pages.

The template generator consumes this layout and emits:

- `src/platform/bbc/config_nio_template_data.s`: compressed table data linked into `CONFNIO`.
- `src/platform/bbc/config_nio_layout.h`: C macros used by the BBC UI overlay code.
- `src/platform/bbc/config_nio_layout.inc`: assembler layout constants, including the shared template header size.

The source template binaries live in `bbc/assets/config-nio-templates/`:

- `CNHOSTS`
- `CNBROW`
- `CNSLOTS`

Running the generator with no arguments reads those required source files:

```sh
python3 bbc/scripts/generate_config_nio_templates.py
```

Each template must be exactly 1000 bytes, laid out as 40 columns by 25 rows. These files are source assets only; they are not copied to the generated SSDs because `CONFNIO` uses the embedded compressed table.

The generator takes the first four lines (160 bytes) from `CNHOSTS`, verifies that the same bytes occur at the start of `CNBROW` and `CNSLOTS`, and stores that common header once. The remaining 21 lines of each screen are stored as separate compressed bodies. When a screen is painted, `CONFNIO` decompresses the shared header followed by the selected body. Change the `--header-lines` argument only when all three artwork files have the same corresponding prefix.

When moving a pane in the artwork, update the matching coordinates in `bbc/config_nio_layout.json` and rerun the generator. The C UI includes the generated header, so row and field locations move together without editing the BBC C/ASM files for each field.

## Browse copy and status row

In Browse, `C` marks the selected file as the copy source and `P` copies it into the folder being browsed; the FujiNet moves the data itself. `C` on the marked file again drops the mark. Folders, and names too long to list in full, cannot be marked. If the destination exists, `P` asks `Replace existing file? Y/N`. Progress is shown in KB and Escape cancels, removing the incomplete file. The mark is kept after a cancel, a declined replace or a failure, and survives changing host, folder and screen.

Messages and the pending source are written over `browse.status` (the template's `Filter:` row), which is left as the artwork has it when there is nothing to show.

Avoid using row 24 for fields that are cleared or fully repainted through `OSWRCH`; writing a full line at the bottom of MODE 7 can scroll the display and move the CRTC screen start.
