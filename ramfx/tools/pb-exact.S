/* FX30 6.01 file offsets relative to each section. Only w8/w9 and flags
 * are scratch. Preserve stock selectors for every non-OG raster. */
.section .fmt,"ax"
fmt:                            // 115d48
    uxth w9,w24
    cmp w27,3840
    b.eq width4
    mov w8,5760
    cmp w27,w8
    b.eq width57
    cmp w27,4096
    b.eq dci
    mov w8,4320
    cmp w9,w8
    b.ne other
    cmp w27,8192
    mov w8,3
    b.eq selected
    mov w8,7680
    cmp w27,w8
    mov w8,4
    b.eq selected
    b other
dci:
    cmp w9,2160
    mov w8,21
    b.eq selected
    b other
width57:
    cmp w9,3840
    b.eq uhd
    b other
width4:
    cmp w9,2560
    b.eq uhd
    cmp w9,2160
    b.ne other
uhd:
    mov w8,23
    b selected
other:
.set selected,fmt+0x10c

.section .aspect,"ax"
aspect:                         // 23e0e8
    uxth w8,w19
    mov w9,3840
    cmp w21,2160
    b.eq wide
    cmp w21,2560
    b.eq eqwidth
    cmp w21,3840
    b.ne high
    mov w9,5760
    b eqwidth
    nop
high:
    mov w9,4320
    cmp w21,w9
    b.eq highwidth              // else original 480/720 tests
.org 0x80
wide:                           // 23e168
    cmp w8,4096
    b.eq type5
    b eqwidth
eight:
    mov w9,7680
eqwidth:
    cmp w8,w9
    b.ne fallback
    mov w0,2
    b finish
    uxth w8,w19                 // 23e188
    cmp w8,800
    mov w0,4
    b.eq finish
    cmp w8,640
    b.ne fallback
    mov w0,0
    b finish
    nop
highwidth:                      // 23e1ac
    cmp w8,8192
    b.eq type5
    b eight
fallback:
.set type5,aspect+0x78
.set finish,aspect+0x118

