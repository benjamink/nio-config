; MOS and config-nio symbols that ui/ui_copy.s needs, for soft65c02.
        .export OSBYTE, OSWRCH
        .export goto_xy, load_state, restore_saved_state_ptr
        .export empty_string, entry_tmp, cursor

        .export _test_output, _test_output_len, _test_keys, _test_acks

        .import _test_state
        .importzp ptr1

OUTPUT_MAX = 250

        .bss
entry_tmp:              .res 32
cursor:                 .res 1
empty_string:           .res 1
_test_output:           .res OUTPUT_MAX+1       ; NUL terminated
_test_output_len:       .res 1
_test_keys:             .res 8                  ; typed keys, NUL terminated
_test_acks:             .res 1                  ; Escape conditions acknowledged
save_x:                 .res 1

        .code

; Appends A to the capture. Keeps A, X and Y, as MOS does.
OSWRCH:
        stx     save_x
        ldx     _test_output_len
        cpx     #OUTPUT_MAX
        bcs     @full
        sta     _test_output,x
        inc     _test_output_len
@full:
        ldx     save_x
        rts

; X = column, A = row. Each positioned write starts a new captured line.
goto_xy:
        lda     #10
        jmp     OSWRCH

load_state:
        lda     #<_test_state
        ldx     #>_test_state
        rts

restore_saved_state_ptr:
        jsr     load_state
        sta     ptr1
        stx     ptr1+1
        rts

; &81 reads the next queued key (Escape raises the escape condition);
; &7E acknowledges it.
OSBYTE:
        cmp     #$7E
        bne     @inkey
        inc     _test_acks
        rts
@inkey:
        cmp     #$81
        bne     @unexpected
        ldx     _test_keys
        beq     @none
        ldy     #0
@shift:
        lda     _test_keys+1,y
        sta     _test_keys,y
        iny
        cpy     #7
        bne     @shift
        ldy     #0
        cpx     #$1B
        bne     @done
        ldy     #$1B
@done:
        rts
@none:
        ldy     #$FF
        rts
@unexpected:
        brk
