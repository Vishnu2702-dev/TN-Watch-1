/*
 * TN-Watch-1 SmartFusion2/QEMU Cortex-M3 startup and vector table.
 *
 * Scope: QEMU `emcraft-sf2` emulator memory map only.  Not a KRYTEN-M3+
 * flight startup, boot ROM, or secure boot implementation.
 */
    .syntax unified
    .thumb

    .section .isr_vector,"a",%progbits
    .align 2
    .global sf2_vectors
sf2_vectors:
    .word _estack
    .word Reset_Handler
    .word Unhandled_Handler        /* NMI */
    .word HardFault_Handler
    .word MemManage_Handler
    .word BusFault_Handler
    .word UsageFault_Handler
    .word 0
    .word 0
    .word 0
    .word 0
    .word Unhandled_Handler        /* SVCall */
    .word Unhandled_Handler        /* DebugMonitor */
    .word 0
    .word Unhandled_Handler        /* PendSV */
    .word SysTick_Handler
    .rept 97
    .word Unexpected_IRQ_Handler
    .endr

    .section .text.Reset_Handler,"ax",%progbits
    .thumb_func
    .global Reset_Handler
    .type Reset_Handler, %function
Reset_Handler:
    /* Vector table base is eNVM 0x0; write VTOR to make it explicit. */
    ldr r0, =0xE000ED08
    ldr r1, =sf2_vectors
    str r1, [r0]

    /* Copy initialised .data from its eNVM load address to eSRAM. */
    ldr r0, =_sidata
    ldr r1, =_sdata
    ldr r2, =_edata
1:
    cmp r1, r2
    bhs 2f
    ldr r3, [r0], #4
    str r3, [r1], #4
    b 1b
2:
    /* Zero .bss (NOLOAD) in eSRAM. */
    ldr r0, =_sbss
    ldr r1, =_ebss
    movs r2, #0
3:
    cmp r0, r1
    bhs 4f
    str r2, [r0], #4
    b 3b
4:
    bl sf2_boot_main
    b .

    .section .text.Unhandled_Handler,"ax",%progbits
    .thumb_func
    .global Unhandled_Handler
    .type Unhandled_Handler, %function
Unhandled_Handler:
    b .

    .section .text.Unexpected_IRQ_Handler,"ax",%progbits
    .thumb_func
    .global Unexpected_IRQ_Handler
    .type Unexpected_IRQ_Handler, %function
Unexpected_IRQ_Handler:
    push {lr}
    bl sf2_unexpected_irq
    pop {pc}

    .section .text.fault_trampolines,"ax",%progbits
    .thumb_func
    .global MemManage_Handler
    .type MemManage_Handler, %function
MemManage_Handler:
    movs r0, #1
    b sf2_fault_dispatch

    .thumb_func
    .global BusFault_Handler
    .type BusFault_Handler, %function
BusFault_Handler:
    movs r0, #2
    b sf2_fault_dispatch

    .thumb_func
    .global HardFault_Handler
    .type HardFault_Handler, %function
HardFault_Handler:
    movs r0, #3
    b sf2_fault_dispatch

    .thumb_func
    .global UsageFault_Handler
    .type UsageFault_Handler, %function
UsageFault_Handler:
    movs r0, #4
    b sf2_fault_dispatch

    .thumb_func
    .global sf2_fault_dispatch
    .type sf2_fault_dispatch, %function
sf2_fault_dispatch:
    b sf2_fault_handler
