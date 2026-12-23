#include "console.h"
#include "rtos.h"
#include "shell.h"

int main(void)
{
    rtos_init();
    console_init();
    shell_start();
    rtos_start();
    return 1;
}
