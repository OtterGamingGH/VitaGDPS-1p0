.arch armv7-a
.arm
.section .vitalink.fstubs.kubridge,"ax",%progbits
.balign 16
.global kuKernelMemProtect
.type kuKernelMemProtect, %function
kuKernelMemProtect:
    .word 0x00010000
    .word 0x6db9389b
    .word 0x566d2af1
    nop
