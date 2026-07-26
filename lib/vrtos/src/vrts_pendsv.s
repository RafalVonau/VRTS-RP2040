.syntax unified
.cpu cortex-m0plus
.thumb

.global vrts_pendsv_handler

.thumb_func @ Ważne dla poprawnego skoku (bit LSB)
vrts_pendsv_handler:
    cpsid i
    mrs r0, psp

    @ Save registers R4-R11 (Software Context)
    @ We must go 32 bytes below the current PSP
    subs r0, #32
    mov r1, r0      @ r1 is our working pointer

    stmia r1!, {r4-r7}  @ Save R4-R7
    mov r4, r8          @ Move high to low
    mov r5, r9
    mov r6, r10
    mov r7, r11
    stmia r1!, {r4-r7}  @ Save R8-R11 (as R4-R7)

    @ Save new stack pointer (r0) to task structure
    ldr r2, =vrts_now_thread
    ldr r1, [r2]
    str r0, [r1]

    @ Switch to next task: vrts_now_thread = vrts_next_thread
    ldr r2, =vrts_next_thread
    ldr r1, [r2]
    ldr r3, =vrts_now_thread
    str r1, [r3]

    @ Load stack pointer of new task
    ldr r0, [r1]

    @ Restore R8-R11
    adds r0, #16
    ldmia r0!, {r4-r7}
    mov r8, r4
    mov r9, r5
    mov r10, r6
    mov r11, r7

    @ Restore R4-R7
    subs r0, #32
    ldmia r0!, {r4-r7}

    @ Set new PSP (skipping 32 bytes of software context)
    adds r0, #16
    msr psp, r0

    cpsie i
    ldr r0, =0xFFFFFFFD @ Return to Thread Mode, PSP stack
    bx r0
