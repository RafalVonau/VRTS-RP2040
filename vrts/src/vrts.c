/*
 * Cooperative Multitasker for Raspberry Pi Pico (RP2040)
 *
 *    __     ______ _____ ____
 *    \ \   / /  _ \_   _/ ___|
 *     \ \ / /| |_) || | \___ \
 *      \ V / |  _ < | |  ___) |
 *       \_/  |_| \_\|_| |____/
 *
 * Author: Rafal Vonau <rafal.vonau@gmail.com>
 *   Based on https://github.com/Xaeian/VRTS
 *
 * Licence: MIT
 */

#include "vrts.h"
#include "hardware/structs/scb.h"
#include "hardware/regs/m0plus.h"
#include "hardware/exception.h"
#include <string.h>


volatile unsigned int g_vrts_initialized_on_core = 0xffffffff;


/*!
 * \brief PendSV handler for task switching.
 */
extern void vrts_pendsv_handler(void);

volatile VRTS_Task_t *vrts_now_thread;        /*!< Currently running thread */
volatile VRTS_Task_t *vrts_next_thread;       /*!< Next thread to run       */

/*!
 * \brief VRTS state structure - holds threads and state.
 */
static struct {
    VRTS_Task_t threads[VRTS_THREAD_LIMIT];
    uint32_t current_idx;
    uint32_t total_tasks;
} vrts_state = {0};

/*!
 * \brief Interrupt table copy in RAM - for exclusive access between CPU cores.
 */
static uint32_t vrts_vtable[48] __attribute__((aligned(256)));

static void VRTS_TaskFinished(void) {
    while (1) { let(); }
}

/*!
 * \brief Creates a new thread with the given handler and stack.
 * \param handler The function to execute in the thread.
 * \param stack The stack to use for the thread.
 * \param size The size of the stack in bytes.
 * \return True if the thread was created successfully, false otherwise.
 */
bool VRTS_thread(void (*handler)(void), volatile uint32_t *stack, uint16_t size) {
    if (vrts_state.total_tasks >= VRTS_THREAD_LIMIT) return false;

    VRTS_Task_t *t = &vrts_state.threads[vrts_state.total_tasks];
    t->handler = handler;

    // Find the end of the stack and align it to 8 bytes down
    uint32_t *top = (uint32_t *)(((uint32_t)(&stack[size])) & ~0x7);

    // Prepare the stack frame: 16 registers (64 bytes)
    uint32_t *sp = top - 16;

    // Important: PC and xPSR
    sp[15] = 0x01000000;          // xPSR (T-bit must be 1)
    sp[14] = (uint32_t)handler;   // PC
    sp[13] = (uint32_t)&VRTS_TaskFinished; // LR

    t->stack = (uint32_t)sp;
    vrts_state.total_tasks++;
    return true;
}

/*!
 * \brief Initializes VRTS, setting up the interrupt table and PendSV handler.
 * \note This function must be called after all threads have been created.
 */
void VRTS_Init(void) {
    if (vrts_state.total_tasks == 0) return;


    g_vrts_initialized_on_core = get_core_num();
    // Copy the old vector table to the VRTS vtable (RAM)
    uint32_t *old_vtable = (uint32_t *)scb_hw->vtor;
    for (int i = 0; i < 48; i++) vrts_vtable[i] = old_vtable[i];

    // Set PendSV priority to lowest (bits 23:16 of SHPR3)
    vrts_vtable[14] = (uint32_t)vrts_pendsv_handler;
    scb_hw->vtor = (uint32_t)vrts_vtable;

    // Set PendSV priority to lowest (bits 23:16 of SHPR3)
    // PPB_BASE + 0xD20 to SHPR3. PendSV is byte 2 (bits 23:16)
    volatile uint32_t *shpr3 = (volatile uint32_t *)(PPB_BASE + 0xD20);
    *shpr3 = (*shpr3 & 0x00FFFFFF) | (0xC0 << 16);

    vrts_state.current_idx = 0;
    vrts_now_thread = &vrts_state.threads[0];
    vrts_next_thread = vrts_now_thread;

    // Start the first task on PSP
    // Calculate the top of task 0's stack (sp + 16 words)
    uint32_t top0 = vrts_now_thread->stack + 64;

    __asm volatile (
        "msr psp, %0 \n"
        "mov r0, #2 \n"
        "msr control, r0 \n"
        "isb \n"
        : : "r" (top0) : "r0"
    );

    // Jump to the first task
    vrts_now_thread->handler();

    while (1) { let(); }
}

/*!
 * \brief Yields the CPU to the next task.
 */
void let(void) {
    if (vrts_state.total_tasks < 2) return;

    uint32_t next = (vrts_state.current_idx + 1) % vrts_state.total_tasks;
    vrts_next_thread = &vrts_state.threads[next];
    vrts_state.current_idx = next;

    // Trigger PendSV
    scb_hw->icsr = M0PLUS_ICSR_PENDSVSET_BITS;
    __asm volatile ("isb");
}


static __force_inline uint32_t tlc_get_ipsr(void) {
    uint32_t result;
    __asm volatile ("mrs %0, ipsr" : "=r" (result));
    return result;
}

static __force_inline uint32_t tlc_get_primask(void) {
    uint32_t result;
    __asm volatile ("mrs %0, primask" : "=r" (result) :: "memory");
    return result;
}

void tight_loop_contents(void) {
    if ((g_vrts_initialized_on_core == get_core_num())
        && tlc_get_ipsr() == 0          // not in ISR
        && tlc_get_primask() == 0) {    // interrupts enabled
        let();
    }
}


/*!
 * \brief Delays execution for a specified number of microseconds.
 * \param us The number of microseconds to delay.
 */
void VRTS_delay(uint32_t us) {
    uint32_t start = time_us_32();
    while ((time_us_32() - start) < us) {
        let();
    }
}
