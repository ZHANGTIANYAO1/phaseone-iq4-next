.text
.p2align 4
#ifdef __APPLE__
.globl _iq4u_meter_blocks
.private_extern _iq4u_meter_blocks
_iq4u_meter_blocks:
#else
.global iq4u_meter_blocks
.hidden iq4u_meter_blocks
.type iq4u_meter_blocks, %function
iq4u_meter_blocks:
#endif
    dup v2.8h, w2
    dup v3.8h, w3
    movi v16.4s, #0
    movi v17.4s, #0
    movi v18.8h, #0
    movi v19.8h, #0
    movi v20.8h, #0
    movi v21.8h, #0
    cbz x1, 2f
1:
    ld2 {v0.8h, v1.8h}, [x0], #32
    subs x1, x1, #1
    cmhs v4.8h, v2.8h, v0.8h
    cmhs v5.8h, v2.8h, v1.8h
    cmhs v6.8h, v0.8h, v3.8h
    cmhs v7.8h, v1.8h, v3.8h
    uadalp v16.4s, v0.8h
    uadalp v17.4s, v1.8h
    sub v18.8h, v18.8h, v4.8h
    sub v19.8h, v19.8h, v5.8h
    sub v20.8h, v20.8h, v6.8h
    sub v21.8h, v21.8h, v7.8h
    b.ne 1b
2:
    addv s0, v16.4s
    addv s1, v17.4s
    uaddlv s4, v18.8h
    uaddlv s5, v19.8h
    uaddlv s6, v20.8h
    uaddlv s7, v21.8h
    stp s0, s1, [x4]
    stp s4, s5, [x4,#8]
    stp s6, s7, [x4,#16]
    ret
#ifndef __APPLE__
.size iq4u_meter_blocks, .-iq4u_meter_blocks
.section .note.GNU-stack,"",@progbits
#endif
