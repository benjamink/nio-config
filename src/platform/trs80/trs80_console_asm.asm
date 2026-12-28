; trs80_console_asm.asm -- LS-DOS SVC wrappers for trs80_console.c. Values are passed in the
; globals below (no C stack arguments), IX and IY are saved because SVCs may use them.
        SECTION code_compiler
        PUBLIC  _con_r, _con_c, _con_ch, _con_cmdp
        PUBLIC  _dos_drive_enabled_raw, _dos_exec_raw
        PUBLIC  _con_break_raw
        PUBLIC  _con_putc_raw, _con_cursor_raw, _con_key_raw, _con_rle_raw

_con_putc_raw:                  ; @VDCTL B=2: character _con_ch at (_con_r,_con_c)
        push    ix
        push    iy
        ld      a,(_con_ch)
        ld      c,a
        ld      a,(_con_r)
        ld      h,a
        ld      a,(_con_c)
        ld      l,a
        ld      b,2
        ld      a,15
        rst     0x28
        pop     iy
        pop     ix
        ret

_con_cursor_raw:                ; @VDCTL B=3: move the cursor to (_con_r,_con_c)
        push    ix
        push    iy
        ld      a,(_con_r)
        ld      h,a
        ld      a,(_con_c)
        ld      l,a
        ld      b,3
        ld      a,15
        rst     0x28
        pop     iy
        pop     ix
        ret

_con_key_raw:                   ; @KEY: wait for a key; returns it in HL
        push    ix
        push    iy
        ld      a,1
        rst     0x28
        pop     iy
        pop     ix
        ld      l,a
        ld      h,0
        ret

_con_break_raw:                 ; HL = 1 if BREAK was pressed: @CKBRKC, then drain @KBD (neither waits for a key)
        push    ix
        push    iy
        xor     a
        ld      (brk_seen),a
        ld      a,106           ; @CKBRKC: NZ when the BREAK flag was set (and clears it)
        rst     0x28
        jr      z,brk_keys
        ld      a,1
        ld      (brk_seen),a
brk_keys:
        ld      a,8             ; @KBD: Z and A = the next typed-ahead key, NZ when there is none
        rst     0x28
        jr      nz,brk_done
        cp      0x80
        jr      nz,brk_keys
        ld      a,1
        ld      (brk_seen),a
        jr      brk_keys
brk_done:
        pop     iy
        pop     ix
        ld      a,(brk_seen)
        ld      l,a
        ld      h,0
        ret

_dos_drive_enabled_raw:         ; @GTDCT for the drive in _con_c; HL = 1 when its DCT is not the disabled stub (RET, C9h)
        push    ix
        push    iy
        ld      a,(_con_c)
        ld      c,a
        ld      a,81
        rst     0x28
        ld      a,(iy+0)
        pop     iy
        pop     ix
        cp      0xC9
        ld      hl,1
        ret     nz
        dec     l
        ret

_dos_exec_raw:                  ; @CMNDI: leave CONFIG and run the CR-terminated command at (_con_cmdp)
        ld      hl,(_con_cmdp)
        ld      a,24
        rst     0x28
        ret

_con_rle_raw:                   ; draw the run-length coded cells at (_con_cmdp) from (_con_r,_con_c); format in
        ld      hl,(_con_cmdp)  ; trs80/tools/mksplash.py: a width byte, then cells, skips and repeats to a 0
        ld      a,(_con_c)
        ld      (rle_left),a
        add     a,(hl)
        ld      (rle_right),a
        inc     hl
rle_next:
        ld      a,(hl)
        inc     hl
        or      a
        ret     z
        ld      b,a
        cp      0x40
        jr      c,rle_skip      ; 01h-3Fh: skip B blank cells
        ld      b,1
        cp      0x80
        jr      nc,rle_lit      ; 80h-BFh: one cell
        sub     0x3F            ; 40h-7Fh: the last cell again, A - 3Fh times
        ld      b,a
        jr      rle_put
rle_lit:
        ld      (_con_ch),a
rle_put:
        push    hl
rle_cell:
        push    bc
        call    _con_putc_raw
        pop     bc
        ld      hl,_con_c
        inc     (hl)
        djnz    rle_cell
        pop     hl
        jr      rle_wrap
rle_skip:
        ld      a,(_con_c)
        add     a,b
        ld      (_con_c),a
rle_wrap:                       ; past the right edge: carry the excess onto the next row
        ld      a,(rle_right)
        ld      b,a
        ld      a,(_con_c)
        sub     b
        jr      c,rle_next
        ld      b,a
        ld      a,(rle_left)
        add     a,b
        ld      (_con_c),a
        ld      a,(_con_r)
        inc     a
        ld      (_con_r),a
        jr      rle_wrap

        SECTION data_compiler
rle_left:  defb 0
rle_right: defb 0
brk_seen:  defb 0
_con_cmdp: defw 0
_con_r:  defb 0
_con_c:  defb 0
_con_ch: defb 0
