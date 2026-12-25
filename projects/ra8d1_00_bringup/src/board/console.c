/*
 * console.c - interrupt driven serial console on SCI9 (J-Link virtual COM port)
 *
 * Transmit path: console_write() copies text into a ring buffer and, if the
 * UART is idle, hands the longest contiguous piece to R_SCI_B_UART_Write().
 * When the driver reports UART_EVENT_TX_COMPLETE the next piece is started
 * from the callback. The caller never waits for the UART.
 */
#include "hal_data.h"

#include "board/board.h"
#include "board/console.h"

#define TX_SIZE           (4096U)      /* must be a power of two */
#define RX_SIZE           (256U)       /* must be a power of two */
#define PRINTF_MAX        (256U)       /* longest text of one console_printf() call */
#define PANIC_FIFO_ROOM   (8U)         /* queue at most this many bytes in the 16 byte FIFO */
#define PANIC_WAIT_LOOPS  (2000000U)   /* upper bound for one polled character */

static uint8_t           s_tx[TX_SIZE];
static volatile uint32_t s_tx_head;    /* next free slot, written by console_write()        */
static volatile uint32_t s_tx_tail;    /* next byte to send, advanced by the UART callback  */
static volatile uint32_t s_tx_sending; /* bytes the driver is sending right now (0 if idle) */
static volatile uint32_t s_dropped;

static uint8_t           s_rx[RX_SIZE];
static volatile uint32_t s_rx_head;
static volatile uint32_t s_rx_tail;

static bool s_open;

/* Starts the next transfer. Call with interrupts masked or from the UART callback. */
static void tx_kick (void)
{
    uint32_t head = s_tx_head;
    uint32_t tail = s_tx_tail;

    if ((0U != s_tx_sending) || (head == tail))
    {
        return;
    }

    uint32_t count = (head > tail) ? (head - tail) : (TX_SIZE - tail);

    s_tx_sending = count;
    if (FSP_SUCCESS != R_SCI_B_UART_Write(&g_console_uart_ctrl, &s_tx[tail], count))
    {
        /* Should not happen. Skip the piece so the console cannot lock up. */
        s_tx_sending = 0U;
        s_tx_tail    = (tail + count) & (TX_SIZE - 1U);
        s_dropped   += count;
    }
}

static void tx_put (uint8_t c)
{
    uint32_t next = (s_tx_head + 1U) & (TX_SIZE - 1U);

    if (next == s_tx_tail)
    {
        s_dropped++;
    }
    else
    {
        s_tx[s_tx_head] = c;
        s_tx_head       = next;
    }
}

/* Called by the FSP from the SCI9 interrupts. */
void console_uart_callback (uart_callback_args_t * p_args)
{
    if (UART_EVENT_TX_COMPLETE == p_args->event)
    {
        s_tx_tail    = (s_tx_tail + s_tx_sending) & (TX_SIZE - 1U);
        s_tx_sending = 0U;
        tx_kick();
    }
    else if (UART_EVENT_RX_CHAR == p_args->event)
    {
        uint32_t next = (s_rx_head + 1U) & (RX_SIZE - 1U);
        if (next != s_rx_tail)
        {
            s_rx[s_rx_head] = (uint8_t) p_args->data;
            s_rx_head       = next;
        }
    }
    else
    {
        /* Receive errors and "transmit data empty" need no action. */
    }
}

void console_init (void)
{
    fsp_err_t err = R_SCI_B_UART_Open(&g_console_uart_ctrl, &g_console_uart_cfg);

    s_open = (FSP_SUCCESS == err);
    if (!s_open)
    {
        board_set_driver_error((int) err);
    }
}

void console_write (const char * data, uint32_t len)
{
    if (!s_open)
    {
        return;
    }

    FSP_CRITICAL_SECTION_DEFINE;
    FSP_CRITICAL_SECTION_ENTER;

    for (uint32_t i = 0U; i < len; i++)
    {
        if ('\n' == data[i])
        {
            tx_put((uint8_t) '\r');
        }

        tx_put((uint8_t) data[i]);
    }

    tx_kick();

    FSP_CRITICAL_SECTION_EXIT;
}

void console_puts (const char * text)
{
    uint32_t len = 0U;

    while ('\0' != text[len])
    {
        len++;
    }

    console_write(text, len);
}

void console_printf (const char * format, ...)
{
    char    text[PRINTF_MAX];
    va_list ap;

    va_start(ap, format);
    int len = fmt_vsnprintf(text, sizeof(text), format, ap);
    va_end(ap);

    if (len > (int) (sizeof(text) - 1U))
    {
        len = (int) (sizeof(text) - 1U);
    }

    if (len > 0)
    {
        console_write(text, (uint32_t) len);
    }
}

int console_getc (void)
{
    int c = -1;

    if (s_rx_head != s_rx_tail)
    {
        c         = (int) s_rx[s_rx_tail];
        s_rx_tail = (s_rx_tail + 1U) & (RX_SIZE - 1U);
    }

    return c;
}

void console_flush (uint32_t timeout_ms)
{
    uint32_t start = board_millis();

    while (s_open && ((s_tx_head != s_tx_tail) || (0U != s_tx_sending)))
    {
        if ((uint32_t) (board_millis() - start) >= timeout_ms)
        {
            break;
        }
    }
}

uint32_t console_dropped (void)
{
    return s_dropped;
}

/* Sends one character by polling the UART registers. */
static void panic_putc (R_SCI_B0_Type * p_reg, char c)
{
    uint32_t guard = PANIC_WAIT_LOOPS;

    if (0U != (p_reg->CCR3 & R_SCI_B0_CCR3_FM_Msk))
    {
        /* FIFO mode: wait for room in the transmit FIFO. */
        while (((p_reg->FTSR & R_SCI_B0_FTSR_T_Msk) >= PANIC_FIFO_ROOM) && (0U != guard))
        {
            guard--;
        }
    }
    else
    {
        /* No FIFO: wait until the transmit data register is empty. */
        while ((0U == (p_reg->CSR & R_SCI_B0_CSR_TDRE_Msk)) && (0U != guard))
        {
            guard--;
        }
    }

    p_reg->TDR_BY = (uint8_t) c;
}

void console_panic_puts (const char * text)
{
    R_SCI_B0_Type * p_reg = g_console_uart_ctrl.p_reg;

    if (!s_open || (NULL == p_reg))
    {
        return;
    }

    /* Take the UART away from the interrupt driven path. Text still queued is lost. */
    p_reg->CCR0 &= (uint32_t) ~(R_SCI_B0_CCR0_TIE_Msk | R_SCI_B0_CCR0_TEIE_Msk);
    p_reg->CCR0 |= R_SCI_B0_CCR0_TE_Msk;

    for ( ; '\0' != *text; text++)
    {
        if ('\n' == *text)
        {
            panic_putc(p_reg, '\r');
        }

        panic_putc(p_reg, *text);
    }
}
