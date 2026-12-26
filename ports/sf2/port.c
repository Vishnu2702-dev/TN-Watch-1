#include "sf2.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* R-FOS cooperative context port for the QEMU emcraft-sf2 Cortex-M3 model.
 *
 * Scope: development boot only.  Tasks run in Thread mode on the active MSP
 * and switch only at explicit port_enter/port_leave boundaries called by the
 * R-FOS dispatcher.  There is no pre-emption, no PSP/MSP separation, no MPU
 * and no stack-overflow protection beyond static sizing and the linker
 * check for the scheduler stack. */

#define SF2_MAX_TASKS 4u
#define SF2_TASK_STACK_WORDS 512u /* 2 KiB per task stack */
#define SF2_CONTEXT_WORDS 10u     /* r4-r11, r12, pc */

typedef struct {
    uint32_t *sp;
    void (*start)(void);
    bool created;
} sf2_slot;

static sf2_slot slots[SF2_MAX_TASKS];
static uint32_t task_stacks[SF2_MAX_TASKS][SF2_TASK_STACK_WORDS] __attribute__((aligned(8)));
static uint32_t *scheduler_sp;
static unsigned current_task;
static bool port_active;

static void task_trampoline(void) {
    unsigned index = current_task;
    if (index < SF2_MAX_TASKS && slots[index].start != NULL) {
        slots[index].start();
    }
    sf2_fatal("task entry returned without parking");
}

bool port_begin(void) {
    if (port_active) {
        return false;
    }
    for (unsigned i = 0u; i < SF2_MAX_TASKS; ++i) {
        slots[i] = (sf2_slot){0};
    }
    scheduler_sp = NULL;
    current_task = 0u;
    port_active = true;
    return true;
}

bool port_end(void) {
    if (!port_active) {
        return false;
    }
    for (unsigned i = 0u; i < SF2_MAX_TASKS; ++i) {
        if (slots[i].created) {
            return false;
        }
    }
    port_active = false;
    return true;
}

bool port_create(unsigned index, void (*start)(void)) {
    if (!port_active || index >= SF2_MAX_TASKS || start == NULL || slots[index].created) {
        return false;
    }
    uint32_t *top = &task_stacks[index][SF2_TASK_STACK_WORDS];
    uint32_t *sp = top - SF2_CONTEXT_WORDS;
    for (unsigned i = 0u; i < SF2_CONTEXT_WORDS; ++i) {
        sp[i] = 0u;
    }
    /* Frame order expected by sf2_context_switch: r4-r11, r12, pc.  Bit 0
     * selects Thumb state for the initial return into task_trampoline. */
    sp[SF2_CONTEXT_WORDS - 1u] = (uint32_t)(uintptr_t)task_trampoline | 1u;
    slots[index].start = start;
    slots[index].sp = sp;
    slots[index].created = true;
    return true;
}

void port_delete(unsigned index) {
    if (index >= SF2_MAX_TASKS) {
        return;
    }
    slots[index] = (sf2_slot){0};
}

void port_enter(unsigned index) {
    if (!port_active || index >= SF2_MAX_TASKS || !slots[index].created ||
        slots[index].sp == NULL) {
        sf2_fatal("port_enter on invalid task slot");
    }
    current_task = index;
    sf2_context_switch(&scheduler_sp, &slots[index].sp);
}

void port_leave(void) {
    if (!port_active || current_task >= SF2_MAX_TASKS || !slots[current_task].created) {
        sf2_fatal("port_leave outside a created task");
    }
    sf2_context_switch(&slots[current_task].sp, &scheduler_sp);
}
