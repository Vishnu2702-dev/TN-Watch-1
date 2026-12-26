/*
 * TN-Watch-1 SmartFusion2/QEMU cooperative context switch (Cortex-M3 Thumb-2).
 *
 * void sf2_context_switch(uint32_t **save_sp, uint32_t *const *load_sp)
 *
 * Saves r4-r11, r12 and lr on the current stack, publishes the saved stack
 * pointer through *save_sp, loads the new stack pointer from *load_sp, and
 * restores that context.  Ten words keep SP 8-byte aligned across switches.
 * This is a cooperative coroutine switch, not pre-emptive scheduling.
 */
    .syntax unified
    .thumb
    .text
    .align 2
    .thumb_func
    .global sf2_context_switch
    .type sf2_context_switch, %function
sf2_context_switch:
    push {r4-r11, r12, lr}
    str sp, [r0]
    ldr.w sp, [r1]
    pop {r4-r11, r12, pc}
    .size sf2_context_switch, . - sf2_context_switch
