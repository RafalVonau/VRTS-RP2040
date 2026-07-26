# Pico VRTOS - Cooperative Multitasker for Raspberry Pi Pico (RP2040)

A lightweight, minimal cooperative multitasker (task scheduler) designed for ARM Cortex-M0+ microcontrollers, specifically configured and tested for the Raspberry Pi Pico (RP2040).

This project is a port and adaptation based on the excellent work in [Corey-Wong/VRTOS](https://github.com/Corey-Wong/VRTOS).

---

## Single-Core Limitation

**VRTOS can currently only be run on ONE core at a time (core0 by default).**

The scheduler state (thread table, current/next thread pointers, relocated vector table, stack bookkeeping, etc.) is held in **statically allocated, global arrays and variables** — there is no per-core duplication of this state. Calling `VRTS_Init()` on both cores, or running any code path that assumes a second independent scheduler instance on core1, will corrupt shared state and lead to undefined behavior (typically a hard fault or silent memory corruption).

If you need to use core1 in a VRTOS-based application:
* Run VRTOS only on core0.
* Use core1 for plain, scheduler-free work (e.g. via `multicore_launch_core1()`), driven by polling, FIFO messages, or hardware events — **not** by yielding into VRTOS, since VRTOS has no concept of "the other core."

Turning VRTOS into a true per-core scheduler would require duplicating all of its static state per core (thread tables, `vrts_now_thread`/`vrts_next_thread`, vector table copy, etc.) and is not implemented in this version.

---

## How It Works Under the Hood

### 1. Cooperative Scheduling
Unlike preemptive Operating Systems that use a periodic timer (SysTick) to force context switches, this multitasker is **cooperative**. This means tasks (threads) run until they voluntarily yield control back to the scheduler.
* Yielding is done by calling `let()`.
* Delays are performed via `VRTS_delay(us)`, which internally loops and calls `let()`, allowing other tasks to execute instead of blocking the entire CPU.

### 2. Context Switching via PendSV Exception
The multitasker utilizes the **PendSV (Pending Supervisor Call)** exception to perform the actual context switch:
* **Exception Priority:** The PendSV exception priority is configured to the lowest possible level (`0xC0`, which is priority 3 on the Cortex-M0+). This ensures that the context switch does not interrupt any critical hardware interrupt service routines (ISRs).
* **Triggering:** Calling `let()` sets the PendSV pending bit in the **ICSR** (Interrupt Control and State Register) using `scb_hw->icsr = M0PLUS_ICSR_PENDSVSET_BITS`.
* **Hardware Context Saving:** Upon entering the PendSV handler, the Cortex-M0+ hardware automatically saves the basic register frame (`R0-R3`, `R12`, `LR`, `PC`, `xPSR`) to the **Process Stack Pointer (PSP)**.
* **Software Context Saving (`vrts_pendsv_handler` in Assembly):**
  1. Interrupts are disabled (`cpsid i`).
  2. The remaining registers (`R4-R11`) are manually saved onto the current thread's stack. (Since the Cortex-M0+ instruction set cannot directly store high registers `R8-R11` in a single multiple-store instruction, they are temporarily copied to `R4-R7` and then saved).
  3. The resulting stack pointer is saved into the active thread structure (`vrts_now_thread`).
  4. The pointer `vrts_now_thread` is updated to the next thread (`vrts_next_thread`).
  5. The new thread's stack pointer is loaded.
  6. Registers `R4-R11` are restored from the new stack.
  7. The Process Stack Pointer (`PSP`) is updated.
  8. Interrupts are re-enabled (`cpsie i`).
  9. The handler returns to Thread Mode using the PSP by loading `0xFFFFFFFD` into the Program Counter (`PC` / `BX`).

### 3. Dynamic Vector Table Relocation
On the RP2040, the Vector Table is initially located in Flash memory (which is read-only). To register our custom PendSV handler:
* The original vector table is copied into a RAM array (`vrts_vtable`) aligned to 256 bytes.
* The PendSV vector entry (index 14) is modified to point to `vrts_pendsv_handler`.
* The `VTOR` (Vector Table Offset Register) is updated to point to our RAM table.

### 4. Automatic Yielding Inside the Pico SDK (`tight_loop_contents()` override)

The Pico SDK calls a function called `tight_loop_contents()` in dozens of places throughout its low-level drivers whenever it needs to busy-wait for a hardware condition — for example, waiting for an I2C transaction to finish, a DMA channel to become idle, a UART TX FIFO to drain, a PLL to lock, an ADC conversion to complete, and so on. By default, `tight_loop_contents()` is defined in the SDK as a completely empty, `static __force_inline` no-op:

```c
// pico/platform/common.h (stock SDK)
static __force_inline void tight_loop_contents(void) { }
```

Because it is `static` and force-inlined, this function has **no external linkage and cannot be overridden by a strong symbol, a `weak` attribute trick, or a linker-level override** — every translation unit that includes the header gets its own private copy, and the compiler inlines the (empty) body directly at every call site during compilation. A classic "define a strong symbol to replace a weak one" approach simply does not apply here, since there is no symbol resolution step involved at all — the substitution happens entirely inside the preprocessor/compiler, before the linker ever sees the code.

To make **every busy-wait loop across the entire SDK** cooperatively yield to VRTOS instead of blocking the CPU, this project overrides the `pico/platform/common.h` header itself via **compiler include-path shadowing**, without modifying any file inside the actual Pico SDK (2.2.0) checkout:

1. A local copy of the header lives at:
   ```
   vrts/sdk_overrides/pico/platform/common.h
   ```
   with the body of `tight_loop_contents()` changed to call into VRTOS:
   ```c
   static __force_inline void tight_loop_contents(void) {
       if ((g_vrts_initialized_on_core == vrts_core_num())
           && vrts_get_ipsr() == 0          // not in ISR
           && vrts_get_primask() == 0) {    // interrupts enabled
           let();
       }
   }
   ```

2. The `CMakeLists.txt` adds this directory as a regular (non-`SYSTEM`) include path:
   ```cmake
   add_compile_options(-I${CMAKE_CURRENT_SOURCE_DIR}/vrts/sdk_overrides/)
   ```
   GCC always searches all `-I` (regular) include directories **before** any `-isystem` directory, regardless of the order they appear on the command line. Since the Pico SDK's own headers are pulled in as `-isystem` (as is standard for SDK-provided libraries), the local `pico/platform/common.h` is found first and shadows the SDK's version for every translation unit that includes it — including SDK source files themselves.

3. The override guards the actual context switch with three runtime checks, so that `tight_loop_contents()` remains a safe no-op in contexts where yielding would be incorrect or dangerous:
   * **Scheduler must be running** — before `VRTS_Init()` has completed (e.g. during early clock/PLL/XOSC bring-up in `runtime_init()`), there is no valid thread state to switch into.
   * **Not inside an interrupt handler** — checked via the ARM `IPSR` register (`__get_IPSR() == 0` means Thread mode). Cooperative yielding from inside an ISR is meaningless; there is no "current thread" context.
   * **Interrupts must not be disabled** — checked via `PRIMASK` (`__get_PRIMASK() == 0`). This is essential because several very short, interrupt-disabled busy-waits in the SDK — most notably `spin_lock_unsafe_blocking()` in `hardware/sync.h` — run with interrupts intentionally masked *by design*, on the assumption that the wait is extremely short. Triggering a PendSV-based context switch there would either silently do nothing (PendSV is itself a maskable exception and can't fire while `PRIMASK` is set) or, worse, defer the switch until interrupts are re-enabled elsewhere, breaking the atomicity the spinlock code relies on.

With these three guards, calling `busy_wait_ms()`/`busy_wait_us()`, waiting on an I2C/SPI/UART/DMA/ADC/RTC/PLL/XOSC busy-flag, or blocking on a PIO FIFO — all of which internally call `tight_loop_contents()` — now transparently yields the CPU to other VRTOS threads instead of spinning, with no changes required to any individual SDK driver or to application code.

**Verifying it works:** compare a task that blocks via a plain SDK busy-wait against one that yields via `VRTS_delay()`. If the override is active, the second task keeps running on schedule (e.g. printing a timestamped message roughly every 200 ms) even while the first task is inside a `busy_wait_ms(500)` call:

Note that you must take care of calls to `let()` in your own code that is not part of the SDK.

**To disable** this override, comment out add_compile_options(-I${CMAKE_CURRENT_SOURCE_DIR}/vrts/sdk_overrides) in the `CMakeLists.txt` file. After doing so, rebuild your project. Now `busy_wait_ms()`/`busy_wait_us()` will no longer yield to other VRTOS threads and will instead spin in a busy-wait loop. You must not call them and implement your own busy-wait loop instead. The same applies to any other SDK busy-wait calls.


```c
void task1() {
    while (1) {
        gpio_put(PICO_DEFAULT_LED_PIN, 1);
        busy_wait_ms(500);   // SDK busy-wait -> now yields via tight_loop_contents()
        gpio_put(PICO_DEFAULT_LED_PIN, 0);
        busy_wait_ms(500);
    }
}

void task2() {
    while (1) {
        printf("task2 alive at %llu us\n", time_us_64());
        VRTS_delay(200000);  // 200 ms, explicit cooperative yield
    }
}
```

If `task2` keeps printing roughly every 200 ms instead of being starved for the full 500 ms while `task1` busy-waits, the override is confirmed working.

---

## Directory Structure

```text
.

├── CMakeLists.txt      # Top-level CMake file for examples
├── pico_sdk_import.cmake
├── README.md           # This file
├── vrtos/              # Core VRTOS Library
│   ├── CMakeLists.txt  # CMake library definition
│   └── src/
│       ├── vrts.c      # Thread creation, initialization, and cooperative yield
│       ├── vrts.h      # API declarations and types
│       ├── vrts_pendsv.s # Assembly context switch handler
│       └── pico/
│           └── platform/
│               └── common.h # Local override of the SDK header (tight_loop_contents)
└── examples/
    ├── blink/
    │   ├── CMakeLists.txt  # Blink executable target config
    │   └── main.c          # Sample implementation
    └── build/              # Output build directory
```

---

## API Reference

```c
#include "vrts.h"
```

### `bool VRTS_thread(void (*handler)(void), volatile uint32_t *stack, uint16_t size)`
Registers a new thread with the scheduler.
* **`handler`**: Pointer to the function containing the thread's execution loop.
* **`stack`**: Pointer to a `uint32_t` array allocated for the thread's stack.
* **`size`**: Size of the stack in elements (e.g., `256` for 1024 bytes).
* **Returns**: `true` if registered successfully, `false` if the thread limit is exceeded.

### `void VRTS_Init(void)`
Initializes the multitasker on the current core. This function relocates the Vector Table, registers the PendSV handler, configures its priority, switches the execution stack to the Process Stack Pointer (PSP) for the first task, and jumps to the first thread's handler. It does not return.

> **Note:** Call this only once, on a single core (core0 by default). See [Single-Core Limitation](#️-single-core-limitation) above.

### `void let(void)`
Yields processor time to the next thread. This sets the PendSV bit to trigger a context switch.

### `void VRTS_delay(uint32_t us)`
A cooperative microsecond delay. Instead of busy-waiting, it monitors elapsed time and yields control to other threads by calling `let()` in a loop.

---

## Example Usage: Dual Task Blink

The following example registers two separate tasks. Task 1 turns the LED ON and waits, while Task 2 turns the LED OFF and waits. They run cooperatively, switching execution seamlessly using `VRTS_delay`.

```c
#include <stdio.h>
#include "pico/stdlib.h"
#include "vrts.h"

// Define separate stacks for each thread
uint32_t stack1[256];
uint32_t stack2[256];

void task1() {
    while (1) {
        gpio_put(PICO_DEFAULT_LED_PIN, 1);
        VRTS_delay(500000); // Delay 500ms and yield
        VRTS_delay(500000); // Delay 500ms and yield
    }
}

void task2() {
    while (1) {
        VRTS_delay(500000); // Delay 500ms and yield
        gpio_put(PICO_DEFAULT_LED_PIN, 0);
        VRTS_delay(500000); // Delay 500ms and yield
    }
}

int main() {
    stdio_init_all();
    gpio_init(PICO_DEFAULT_LED_PIN);
    gpio_set_dir(PICO_DEFAULT_LED_PIN, GPIO_OUT);

    // Register both tasks
    VRTS_thread(task1, stack1, 256);
    VRTS_thread(task2, stack2, 256);

    // Initialize and start the scheduler
    VRTS_Init();
}
```

---

## How to Build

### Prerequisites
Ensure you have the following installed on your machine:
* **Raspberry Pi Pico SDK** (with `PICO_SDK_PATH` environment variable set correctly)
* **CMake** (v3.13 or newer)
* **GNU Arm Embedded Toolchain** (`arm-none-eabi-gcc`)
* **Make** or **Ninja** build system

### Build Instructions

1. **Clone the Repository:**
   ```bash
   git clone <your-repo-url>
   cd <repo-name>
   ```

2. **Create and Enter a Build Directory:**
   ```bash
   mkdir -p build
   cd build
   ```

3. **Run CMake Configuration:**
   ```bash
   cmake ..
   ```

4. **Compile the Code:**
   ```bash
   make -j$(nproc)
   ```

This will produce the compiled binaries in `build/examples/blink/`, including:
* `blink.elf` (for debugging)
* `blink.uf2` (ready to be flashed onto the Pico)

### Flashing to the Pico
1. Press and hold the **BOOTSEL** button on your Raspberry Pi Pico.
2. Connect the Pico to your PC via a USB cable.
3. Release the **BOOTSEL** button. The Pico will mount as a mass storage device named `RPI-RP2`.
4. Drag and drop the `blink.uf2` file onto the `RPI-RP2` volume.
5. The Pico will automatically reboot and start running your cooperative blink example!
