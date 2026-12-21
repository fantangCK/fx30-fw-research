/* FX30 6.01 Unicorn-only scratch text. No target address is reserved on camera.
 * Non-OG inputs replay the displaced instruction and resume stock code. */
.text
.global compare_og
compare_og:
    cmp w3, #3840
    b.ne 1f
    cmp w1, #2560
    b.eq 2f
1:  mov w0, #5760
    cmp w3, w0
    b.ne 3f
    cmp w1, #3840
    b.ne 3f
2:  mov w0, #1
    ret
3:  cmp w1, #2160
    b cmp_resume

.org 0x80
validator_og:
    mov w1, #3840
    movk w1, #2560, lsl #16
    cmp w0, w1
    b.eq 1f
    mov w1, #5760
    movk w1, #3840, lsl #16
    cmp w0, w1
    b.ne 2f
1:  b validator_uhd
2:  mov w1, #7680
    b validator_resume

.org 0x100
format_og:
    cmp w27, #3840
    b.ne 1f
    uxth w8, w24
    cmp w8, #2560
    b.eq 2f
1:  mov w8, #5760
    cmp w27, w8
    b.ne 3f
    uxth w8, w24
    cmp w8, #3840
    b.ne 3f
2:  b format_uhd
3:  mov w8, #7680
    b format_resume

.org 0x180
aspect_og:
    uxth w8, w19
    cmp w21, #2560
    b.ne 1f
    cmp w8, #3840
    b.eq 2f
1:  cmp w21, #3840
    b.ne 3f
    mov w0, #5760
    cmp w8, w0
    b.ne 3f
2:  b aspect_uhd
3:  mov w8, #4320
    b aspect_resume
