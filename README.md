# Pico VRTOS - Cooperative Multitasker for Raspberry Pi Pico (RP2040)

A lightweight, minimal cooperative multitasker (task scheduler) designed for ARM Cortex-M0+ microcontrollers, specifically configured and tested for the Raspberry Pi Pico (RP2040). 

This project is a port and adaptation based on the excellent work in [Corey-Wong/VRTOS](https://github.com/Corey-Wong/VRTOS).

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

---

## Directory Structure

```text
.
├── README.md               # This file
├── lib/
│   └── vrtos/              # Core VRTOS Library
│       ├── CMakeLists.txt  # CMake library definition
│       └── src/
│           ├── vrts.c      # Thread creation, initialization, and cooperative yield
│           ├── vrts.h      # API declarations and types
│           └── vrts_pendsv.s # Assembly context switch handler
└── examples/
    ├── CMakeLists.txt      # Top-level CMake file for examples
    ├── pico_sdk_import.cmake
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

2. **Navigate to the Examples Directory:**
   ```bash
   cd examples
   ```

3. **Create and Enter a Build Directory:**
   ```bash
   mkdir -p build
   cd build
   ```

4. **Run CMake Configuration:**
   ```bash
   cmake ..
   ```

5. **Compile the Code:**
   ```bash
   make -j$(nproc)
   ```

This will produce the compiled binaries in `examples/build/blink/`, including:
* `blink.elf` (for debugging)
* `blink.uf2` (ready to be flashed onto the Pico)

### Flashing to the Pico
1. Press and hold the **BOOTSEL** button on your Raspberry Pi Pico.
2. Connect the Pico to your PC via a USB cable.
3. Release the **BOOTSEL** button. The Pico will mount as a mass storage device named `RPI-RP2`.
4. Drag and drop the `blink.uf2` file onto the `RPI-RP2` volume.
5. The Pico will automatically reboot and start running your cooperative blink example!
