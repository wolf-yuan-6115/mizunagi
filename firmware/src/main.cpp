#include "board.hpp"
#include "fsl_device_registers.h"

void firmware_main()
{
    mizunagi::Board board(false, false);
    board.initialize();
    for (;;) {
        __WFI();
    }
}
