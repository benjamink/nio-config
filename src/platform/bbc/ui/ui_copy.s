; Browse-screen file copy: C marks the source, P copies it into the folder
; being browsed. The FujiNet copies the data itself; each CopyFile request is
; one bounded step (see the FileDevice protocol document).
;
; The requests are built here: the library's C fn_file_copy() costs about 2.5K,
; which does not fit under the BBC B's C stack. OSWORD &78 takes a 16-bit
; request length, so two full-length URIs are sent in one request.

        .export _copy_mark
        .export _copy_paste
        .export _draw_copy_status
        .export _copy_src

        .import _cgetc
        .import _compose_browse_uri
        .import _config_nio_bbc_entry_get
        .import _config_nio_bbc_invalidate_slot_cache
        .import _config_nio_bbc_put_fixed
        .import _config_nio_bbc_put_tail
        .import _fetch_browse_page
        .import _fn_bbc_file_call
        .import _fnsvc_bbc_resp_buf
        .import _selected_entry
        .import _uri_buf
        .import empty_string
        .import entry_tmp
        .import goto_xy
        .import load_state
        .import restore_saved_state_ptr
        .import OSBYTE
        .import OSWRCH

        .import pusha, pushax
        .importzp ptr1, ptr2

.include "../config_nio_layout.inc"
.include "../bbc_keycodes.inc"

STATE_ENTRY_COUNT       = 5
ENTRY_NAME              = 1
ENTRY_FLAG_DIR          = $01
ENTRY_FLAG_NAME_TRUNCATED = $80
URI_MAX                 = 128

; FileDevice CopyFile; the result codes are the device status (fujinet-nio.h)
CMD_COPY_FILE           = $08
FILE_VERSION            = $01
COPY_OVERWRITE          = $01
COPY_ABORT              = $02
COPY_DONE               = $01
COPY_EXISTS             = $02
FN_ERR_INVALID          = $02
FN_ERR_BUSY             = $03
FN_ERR_IO               = $05
FN_ERR_UNSUPPORTED      = $08

; Request and response share fnsvc_bbc_resp_buf.
COPY_BUF_SIZE           = 2*URI_MAX+12
; u8 version, u8 flags, u16 reserved, u32 next_offset, u32 total_bytes
STEP_FLAGS              = 1
STEP_NEXT               = 4
STEP_TOTAL              = 8
STEP_LENGTH             = 12

OSBYTE_ACK_ESCAPE       = $7E
OSBYTE_INKEY            = $81
TELETEXT_YELLOW         = $83
NAME_PREFIX_WIDTH       = 10

        .bss
_copy_src:      .res URI_MAX+1          ; empty string: nothing marked
copy_msg:       .res 2                  ; one-shot status; high byte 0: none
response_len:   .res 2
copy_offset:    .res 4
copy_flags:     .res 1
step_flags:     .res 1
escaped:        .res 1
number:         .res 3
digit:          .res 1

        .rodata
msg_pastes:     .byte "P pastes: ", 0
msg_dropped:    .byte "Copy mark dropped", 0
msg_folder:     .byte "Folders cannot be copied", 0
msg_name_long:  .byte "Name too long to copy", 0
msg_path_long:  .byte "Path too long to copy", 0
msg_no_mark:    .byte "C marks a file to copy first", 0
msg_starting:   .byte "Copying...  ESC=stop", 0
msg_copying:    .byte "Copying ", 0
msg_of:         .byte "K of ", 0
msg_stop:       .byte "K, ESC=stop", 0
msg_replace:    .byte "Replace existing file? Y/N", 0
msg_kept:       .byte "Not replaced", 0
msg_copied:     .byte "File copied", 0
msg_cancelled:  .byte "Copy cancelled", 0
msg_refused:    .byte "Copy refused: same file or folder", 0
msg_firmware:   .byte "Update FujiNet firmware to copy", 0
msg_busy:       .byte "File is mounted: unmount it first", 0
msg_failed:     .byte "Copy failed", 0

; 1000000, 100000, 10000, 1000, 100, 10
pow_lo:         .byte $40, $A0, $10, $E8, $64, $0A
pow_mid:        .byte $42, $86, $27, $03, $00, $00
pow_hi:         .byte $0F, $01, $00, $00, $00, $00
POW_COUNT       = 6

.macro set_message msg
        lda     #<msg
        ldx     #>msg
        jmp     message
.endmacro

        .code

message:
        sta     copy_msg
        stx     copy_msg+1
        rts

; ---------------------------------------------------------------------------
; void copy_mark(void): C on the selected entry. Marking the marked file again
; drops the mark.
; ---------------------------------------------------------------------------
_copy_mark:
        jsr     restore_saved_state_ptr
        ldy     #STATE_ENTRY_COUNT
        lda     (ptr1),y
        beq     @done
        lda     _selected_entry
        jsr     pusha
        lda     #<entry_tmp
        ldx     #>entry_tmp
        jsr     _config_nio_bbc_entry_get
        cmp     #0
        beq     @done
        lda     entry_tmp
        and     #ENTRY_FLAG_DIR
        beq     @file
        set_message msg_folder
@file:
        lda     entry_tmp
        and     #ENTRY_FLAG_NAME_TRUNCATED
        beq     @whole_name
        set_message msg_name_long
@whole_name:
        lda     #<(entry_tmp+ENTRY_NAME)
        ldx     #>(entry_tmp+ENTRY_NAME)
        jsr     _compose_browse_uri
        cmp     #0
        bne     @composed
        set_message msg_path_long
@composed:
        ldy     #0
@compare:
        lda     _uri_buf,y
        cmp     _copy_src,y
        bne     @take
        iny
        cmp     #0
        bne     @compare
        sta     _copy_src
        set_message msg_dropped
@take:
        ldy     #URI_MAX
@copy:
        lda     _uri_buf,y
        sta     _copy_src,y
        dey
        cpy     #$FF
        bne     @copy
@done:
        rts

; ---------------------------------------------------------------------------
; void copy_paste(void): P copies the marked file into the browsed folder.
; ---------------------------------------------------------------------------
_copy_paste:
        lda     _copy_src
        bne     @marked
        set_message msg_no_mark
@marked:
        lda     #<empty_string
        ldx     #>empty_string
        jsr     _compose_browse_uri
        cmp     #0
        beq     @too_long

        ; The destination is a folder: it must end in '/'.
        ldy     #0
@end:
        lda     _uri_buf,y
        beq     @at_end
        iny
        bne     @end
@at_end:
        lda     _uri_buf-1,y
        cmp     #'/'
        beq     @dest_ready
        cpy     #URI_MAX
        bcs     @too_long
        lda     #'/'
        sta     _uri_buf,y
        lda     #0
        sta     _uri_buf+1,y
@dest_ready:
        ; The request buffer is shared with the slot-page cache.
        jsr     _config_nio_bbc_invalidate_slot_cache
        lda     #0
        sta     copy_flags

@start:
        lda     #0
        ldx     #3
@zero:
        sta     copy_offset,x
        dex
        bpl     @zero
        lda     #<msg_starting
        ldx     #>msg_starting
        jsr     show_line

@next_step:
        lda     copy_flags
        jsr     run_step
        pha
        ; Always consume Escape, or a late one would quit at the next key read.
        jsr     poll_escape
        pla
        beq     @stepped
        cmp     #FN_ERR_UNSUPPORTED
        bne     @not_old
        set_message msg_firmware
@not_old:
        cmp     #FN_ERR_BUSY
        bne     @not_busy
        set_message msg_busy
@not_busy:
        cmp     #FN_ERR_INVALID
        bne     @failed
        set_message msg_refused
@failed:
        set_message msg_failed

@too_long:
        set_message msg_path_long

@stepped:
        lda     _fnsvc_bbc_resp_buf+STEP_FLAGS
        and     #COPY_EXISTS
        bne     @exists
        lda     _fnsvc_bbc_resp_buf+STEP_FLAGS
        and     #COPY_DONE
        bne     @copied
        ldx     #3
@advance:
        lda     _fnsvc_bbc_resp_buf+STEP_NEXT,x
        sta     copy_offset,x
        dex
        bpl     @advance
        lda     escaped
        bne     @abort
        jsr     show_progress
        jmp     @next_step

@abort:
        lda     #COPY_ABORT
        jsr     run_step
        set_message msg_cancelled

@exists:
        lda     #<msg_replace
        ldx     #>msg_replace
        jsr     show_line
        jsr     _cgetc
        ora     #$20
        cmp     #'y'
        bne     @keep
        lda     #COPY_OVERWRITE
        sta     copy_flags
        jmp     @start
@keep:
        set_message msg_kept

@copied:
        lda     #0
        sta     _copy_src
        jsr     load_state
        jsr     _fetch_browse_page
        set_message msg_copied

; One CopyFile request with A = flags. Returns 0 in A with the response in
; fnsvc_bbc_resp_buf, else the error code.
run_step:
        sta     step_flags
        lda     #<_fnsvc_bbc_resp_buf
        sta     ptr1
        lda     #>_fnsvc_bbc_resp_buf
        sta     ptr1+1

        lda     #FILE_VERSION
        jsr     put
        lda     #<_copy_src
        ldx     #>_copy_src
        jsr     put_string
        lda     #<_uri_buf
        ldx     #>_uri_buf
        jsr     put_string
        ldy     #0
@offset:
        lda     copy_offset,y
        jsr     put
        iny
        cpy     #4
        bne     @offset
        lda     #0                      ; max_bytes: the device chooses
        jsr     put
        jsr     put
        lda     step_flags
        jsr     put

        lda     #CMD_COPY_FILE
        jsr     pusha
        lda     #<_fnsvc_bbc_resp_buf
        ldx     #>_fnsvc_bbc_resp_buf
        jsr     pushax
        lda     ptr1                    ; request length
        sec
        sbc     #<_fnsvc_bbc_resp_buf
        pha
        lda     ptr1+1
        sbc     #>_fnsvc_bbc_resp_buf
        tax
        pla
        jsr     pushax
        lda     #<_fnsvc_bbc_resp_buf
        ldx     #>_fnsvc_bbc_resp_buf
        jsr     pushax
        lda     #<COPY_BUF_SIZE
        ldx     #>COPY_BUF_SIZE
        jsr     pushax
        lda     #<response_len
        ldx     #>response_len
        jsr     _fn_bbc_file_call
        cmp     #0
        bne     @done
        lda     response_len+1
        bne     @bad
        lda     response_len
        cmp     #STEP_LENGTH
        bne     @bad
        lda     _fnsvc_bbc_resp_buf
        cmp     #FILE_VERSION
        bne     @bad
        lda     #0
@done:
        rts
@bad:
        lda     #FN_ERR_IO
        rts

; Append A at ptr1. Keeps A and Y.
put:
        ldx     #0
        sta     (ptr1,x)
        inc     ptr1
        bne     @done
        inc     ptr1+1
@done:
        rts

; Append the string at AX (at most URI_MAX long) with its u16 length.
put_string:
        sta     ptr2
        stx     ptr2+1
        ldy     #$FF
@length:
        iny
        lda     (ptr2),y
        bne     @length
        tya
        jsr     put
        lda     #0
        jsr     put
        tay
@copy:
        lda     (ptr2),y
        beq     @done
        jsr     put
        iny
        bne     @copy
@done:
        rts

; Drain the keyboard buffer, leaving escaped nonzero if Escape was in it.
poll_escape:
        lda     #0
        sta     escaped
@read:
        lda     #OSBYTE_INKEY
        ldx     #0
        ldy     #0                      ; no wait
        jsr     OSBYTE
        cpy     #CH_ESC
        beq     @condition
        cpy     #0
        bne     @done                   ; nothing left to read
        cpx     #CH_ESC
        bne     @read
        stx     escaped
        beq     @read
@condition:
        sty     escaped
        lda     #OSBYTE_ACK_ESCAPE
        jsr     OSBYTE
        jmp     @read
@done:
        rts

; ---------------------------------------------------------------------------
; Status line
; ---------------------------------------------------------------------------

; Show the last copy message once, else the pending source. With neither,
; the template's own row is left alone.
_draw_copy_status:
        lda     copy_msg+1
        beq     @pending
        tax
        lda     copy_msg
        jsr     show_line
        lda     #0
        sta     copy_msg+1
        rts
@pending:
        lda     _copy_src
        beq     @done
        jsr     line_start
        lda     #<msg_pastes
        ldx     #>msg_pastes
        jsr     pushax
        lda     #NAME_PREFIX_WIDTH
        jsr     _config_nio_bbc_put_fixed
        lda     #<_copy_src
        ldx     #>_copy_src
        jsr     pushax
        lda     #(CONFIG_NIO_BBC_BROWSE_STATUS_WIDTH-NAME_PREFIX_WIDTH)
        jmp     _config_nio_bbc_put_tail
@done:
        rts

; AX = text, padded across the status row.
show_line:
        pha
        txa
        pha
        jsr     line_start
        pla
        tax
        pla
        jsr     pushax
        lda     #CONFIG_NIO_BBC_BROWSE_STATUS_WIDTH
        jmp     _config_nio_bbc_put_fixed

line_start:
        ldx     #CONFIG_NIO_BBC_BROWSE_STATUS_X
        lda     #CONFIG_NIO_BBC_BROWSE_STATUS_Y
        jsr     goto_xy
        lda     #TELETEXT_YELLOW
        jmp     OSWRCH

; Each progress text is at least as long as the one before it, so no padding.
show_progress:
        jsr     line_start
        lda     #<msg_copying
        ldx     #>msg_copying
        jsr     print
        ldx     #STEP_NEXT
        jsr     print_kb
        lda     #<msg_of
        ldx     #>msg_of
        jsr     print
        ldx     #STEP_TOTAL
        jsr     print_kb
        lda     #<msg_stop
        ldx     #>msg_stop

; AX = NUL-terminated text.
print:
        sta     ptr1
        stx     ptr1+1
        ldy     #0
@loop:
        lda     (ptr1),y
        beq     @done
        jsr     OSWRCH
        iny
        bne     @loop
@done:
        rts

; X = offset of a u32 byte count in the response. Prints it in decimal KB.
print_kb:
        lda     _fnsvc_bbc_resp_buf+1,x
        sta     number
        lda     _fnsvc_bbc_resp_buf+2,x
        sta     number+1
        lda     _fnsvc_bbc_resp_buf+3,x
        sta     number+2
        ldy     #2
@shift:
        lsr     number+2
        ror     number+1
        ror     number
        dey
        bne     @shift

        ldx     #0                      ; power; Y = 0 until a digit prints
@power:
        lda     #'0'-1
        sta     digit
@subtract:
        inc     digit
        sec
        lda     number
        sbc     pow_lo,x
        sta     number
        lda     number+1
        sbc     pow_mid,x
        sta     number+1
        lda     number+2
        sbc     pow_hi,x
        sta     number+2
        bcs     @subtract
        lda     number                  ; carry is clear: add the power back
        adc     pow_lo,x
        sta     number
        lda     number+1
        adc     pow_mid,x
        sta     number+1
        lda     number+2
        adc     pow_hi,x
        sta     number+2
        lda     digit
        cmp     #'0'
        bne     @emit
        cpy     #0
        beq     @skip
@emit:
        jsr     OSWRCH
        iny
@skip:
        inx
        cpx     #POW_COUNT
        bne     @power
        lda     number
        ora     #'0'
        jmp     OSWRCH
