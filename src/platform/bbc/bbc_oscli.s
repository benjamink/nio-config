        .export _bbc_oscli

        .import         OSCLI

.code

.proc _bbc_oscli
        pha
        txa
        tay
        pla
        tax
        jmp     OSCLI
.endproc
