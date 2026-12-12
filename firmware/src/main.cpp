#include "fsl_device_registers.h"

void firmware_main()
{
    for (;;) {
        __WFI();
    }
}
