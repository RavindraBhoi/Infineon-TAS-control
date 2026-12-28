#include <string.h>
#include "IfxAsclin_Asc.h"
#include "IfxCpu_Irq.h"
#include "IfxPort.h"
#include "ASCLIN_UART.h"

#define UART_BAUDRATE           115200
#define UART_PIN_RX             IfxAsclin0_RXA_P14_1_IN   /* TriBoard TC3x7 USB-UART RX */
#define UART_PIN_TX             IfxAsclin0_TX_P14_0_OUT   /* TriBoard TC3x7 USB-UART TX */

#define LED                     &MODULE_P33,4             /* TriBoard TC3x7 LED (active-low) */

#define INTPRIO_ASCLIN0_RX      18
#define INTPRIO_ASCLIN0_TX      19

#define UART_RX_BUFFER_SIZE     64
#define UART_TX_BUFFER_SIZE     64

static IfxAsclin_Asc g_ascHandle;
static uint8 g_ascTxBuffer[UART_TX_BUFFER_SIZE + sizeof(Ifx_Fifo) + 8];
static uint8 g_ascRxBuffer[UART_RX_BUFFER_SIZE + sizeof(Ifx_Fifo) + 8];

IFX_INTERRUPT(asclin0TxISR, 0, INTPRIO_ASCLIN0_TX);
void asclin0TxISR(void)
{
    IfxAsclin_Asc_isrTransmit(&g_ascHandle);
}

IFX_INTERRUPT(asclin0RxISR, 0, INTPRIO_ASCLIN0_RX);
void asclin0RxISR(void)
{
    IfxAsclin_Asc_isrReceive(&g_ascHandle);
}

static void uart_send_str(const char *str)
{
    Ifx_SizeT len = (Ifx_SizeT)strlen(str);
    IfxAsclin_Asc_write(&g_ascHandle, str, &len, TIME_INFINITE);
}

void init_ASCLIN_UART(void)
{
    /* Configure LED P33.4 OFF initially (active-low) */
    IfxPort_setPinMode(LED, IfxPort_Mode_outputPushPullGeneral);
    IfxPort_setPinState(LED, IfxPort_State_high);

    IfxAsclin_Asc_Config ascConfig;
    IfxAsclin_Asc_initModuleConfig(&ascConfig, &MODULE_ASCLIN0);

    ascConfig.baudrate.baudrate = UART_BAUDRATE;
    ascConfig.interrupt.txPriority = INTPRIO_ASCLIN0_TX;
    ascConfig.interrupt.rxPriority = INTPRIO_ASCLIN0_RX;
    ascConfig.interrupt.typeOfService = IfxCpu_Irq_getTos(IfxCpu_getCoreIndex());

    ascConfig.txBuffer = &g_ascTxBuffer;
    ascConfig.txBufferSize = UART_TX_BUFFER_SIZE;
    ascConfig.rxBuffer = &g_ascRxBuffer;
    ascConfig.rxBufferSize = UART_RX_BUFFER_SIZE;

    const IfxAsclin_Asc_Pins pins =
    {
        NULL_PTR,       IfxPort_InputMode_pullUp,
        &UART_PIN_RX,   IfxPort_InputMode_pullUp,
        NULL_PTR,       IfxPort_OutputMode_pushPull,
        &UART_PIN_TX,   IfxPort_OutputMode_pushPull,
        IfxPort_PadDriver_cmosAutomotiveSpeed1
    };
    ascConfig.pins = &pins;

    IfxAsclin_Asc_initModule(&g_ascHandle, &ascConfig);
}

void send_receive_ASCLIN_UART_message(void)
{
    char cmd[16];
    uint8 idx = 0;

    uart_send_str("\r\nAURIX TC397 Ready. Send OK to turn LED ON, OFF to turn OFF.\r\n");

    while (1)
    {
        uint8 ch = 0;
        Ifx_SizeT count = 1;
        IfxAsclin_Asc_read(&g_ascHandle, &ch, &count, TIME_INFINITE);
        if (count == 0)
        {
            continue;
        }

        /* Echo character back */
        Ifx_SizeT echoLen = 1;
        IfxAsclin_Asc_write(&g_ascHandle, &ch, &echoLen, TIME_INFINITE);

        if (ch == '\r' || ch == '\n')
        {
            cmd[idx] = '\0';
            if (idx > 0)
            {
                if (strcmp(cmd, "OK") == 0 || strcmp(cmd, "ok") == 0)
                {
                    IfxPort_setPinState(LED, IfxPort_State_low); /* LED ON (active-low) */
                    uart_send_str("\r\nLED ON\r\n");
                }
                else if (strcmp(cmd, "OFF") == 0 || strcmp(cmd, "off") == 0)
                {
                    IfxPort_setPinState(LED, IfxPort_State_high); /* LED OFF */
                    uart_send_str("\r\nLED OFF\r\n");
                }
                else
                {
                    uart_send_str("\r\nUnknown cmd. Use OK or OFF.\r\n");
                }
                idx = 0;
            }
        }
        else if (idx < (sizeof(cmd) - 1))
        {
            cmd[idx++] = (char)ch;
        }
    }
}
