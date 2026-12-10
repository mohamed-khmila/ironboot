/**
 * @file startup.c
 * @brief Minimal Cortex-M4 start-up shared by the bootloader and the app.
 *
 * Only the 16 core exception vectors are populated: neither image uses
 * peripheral interrupts. Faults spin in a named handler so a debugger shows
 * immediately which one fired.
 */
#include <stdint.h>
#include <string.h>

extern uint32_t _sidata, _sdata, _edata, _sbss, _ebss, _estack;
int main(void);

void Reset_Handler(void)
{
    memcpy(&_sdata, &_sidata, (size_t)((uintptr_t)&_edata - (uintptr_t)&_sdata));
    memset(&_sbss, 0, (size_t)((uintptr_t)&_ebss - (uintptr_t)&_sbss));
    (void)main();
    for (;;) {
    }
}

#define SPIN_HANDLER(name) void name(void) { for (;;) { } }
SPIN_HANDLER(NMI_Handler)
SPIN_HANDLER(HardFault_Handler)
SPIN_HANDLER(MemManage_Handler)
SPIN_HANDLER(BusFault_Handler)
SPIN_HANDLER(UsageFault_Handler)
SPIN_HANDLER(Default_Handler)

__attribute__((section(".isr_vector"), used)) const void *const g_vectors[16] = {
    &_estack,          Reset_Handler,      NMI_Handler,     HardFault_Handler,
    MemManage_Handler, BusFault_Handler,   UsageFault_Handler, 0,
    0,                 0,                  0,               Default_Handler, /* SVC */
    Default_Handler,   0,                  Default_Handler, Default_Handler, /* DebugMon, PendSV, SysTick */
};
