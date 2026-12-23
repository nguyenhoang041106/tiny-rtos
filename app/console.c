/* Input arrives by interrupt into a queue, so a waiting reader costs no CPU.
 * Output is polled, with a mutex so that lines from two tasks do not mix. */
#include "console.h"

#include "board.h"
#include "format.h"
#include "rtos.h"

static rtos_queue_t input;
static char input_storage[128];
static rtos_mutex_t output;

void UART0_RX_Handler(void);
void UART0_RX_Handler(void)
{
    board_uart_rx_ack();
    for (int c; (c = board_getc()) >= 0;) {
        char ch = (char)c;
        /* A full queue means the typist is far ahead: drop. */
        rtos_queue_send(&input, &ch, RTOS_NO_WAIT);
    }
}

void console_init(void)
{
    rtos_queue_init(&input, input_storage, 1, sizeof input_storage);
    rtos_mutex_init(&output, RTOS_MUTEX_INHERIT);
    board_uart_rx_start();
}

void console_printf(const char *fmt, ...)
{
    char text[160];
    va_list ap;
    va_start(ap, fmt);
    fmt_vsnprintf(text, sizeof text, fmt, ap);
    va_end(ap);

    bool locked = rtos_mutex_lock(&output, RTOS_WAIT_FOREVER) == RTOS_OK;
    board_puts(text);
    if (locked)
        rtos_mutex_unlock(&output);
}

char console_getc(void)
{
    char c = 0;
    rtos_queue_receive(&input, &c, RTOS_WAIT_FOREVER);
    return c;
}
