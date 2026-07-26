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
#ifndef VRTS_H_
#define VRTS_H_

#include "pico/stdlib.h"
#include <stdbool.h>
#include <stdint.h>


/*!
 * \brief The maximum number of threads supported by VRTS.
 */
#define VRTS_THREAD_LIMIT 8


/*!
 * \brief A task structure representing a thread in VRTS.
 */
typedef struct {
    volatile uint32_t stack; // stack pointer
    void (*handler)(void);   // entry function
} VRTS_Task_t;

#ifdef __cplusplus
extern "C" {
#endif

/*!
 * \brief Creates a new thread with the given handler and stack.
 * \param handler The function to execute in the thread.
 * \param stack The stack to use for the thread.
 * \param size The size of the stack in bytes.
 * \return True if the thread was created successfully, false otherwise.
 */
bool VRTS_thread(void (*handler)(void), volatile uint32_t *stack, uint16_t size);

/*!
 * \brief Yields the CPU to the next task.
 */
void let(void);

/*!
 * \brief Delays execution for a specified number of microseconds.
 * \param us The number of microseconds to delay.
 */
void VRTS_delay(uint32_t us);

/*!
 * \brief Initializes VRTS, setting up the interrupt table and PendSV handler.
 * \note This function must be called after all threads have been created.
 */
void VRTS_Init(void);

/*!
 * \brief Special function that wraps pico SDK tight loop to switch between tasks.
 */
void tight_loop_contents(void);


#ifdef __cplusplus
}
#endif

#endif
