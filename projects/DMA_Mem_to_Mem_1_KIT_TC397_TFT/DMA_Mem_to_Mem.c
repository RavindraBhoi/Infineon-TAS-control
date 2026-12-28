#include <stdio.h>
#include <string.h>
#include "DMA_Mem_to_Mem.h"
#include "IfxAsclin_Asc.h"
#include "IfxCpu_Irq.h"
#include "Bsp.h"

#define DMA_CHANNEL_ID      IfxDma_ChannelId_0
#define DATA_ARRAY_LENGTH   10

#define UART_BAUDRATE       115200
#define INTPRIO_ASCLIN0_RX  18
#define INTPRIO_ASCLIN0_TX  19
#define UART_RX_BUFFER_SIZE 64
#define UART_TX_BUFFER_SIZE 64

dmaParams g_DMA;

/* Source buffer in DSPR0, Destination buffer in DLMU0 */
uint32 g_dataForDmaTransfer[DATA_ARRAY_LENGTH] __attribute__((section(".bss_cpu0")));
uint32 g_dmaLmuDestination[DATA_ARRAY_LENGTH]  __attribute__((section(".lmubss_cpu0")));

static IfxAsclin_Asc g_ascHandle;
static uint8 g_ascTxBuffer[UART_TX_BUFFER_SIZE + sizeof(Ifx_Fifo) + 8] __attribute__((aligned(8)));
static uint8 g_ascRxBuffer[UART_RX_BUFFER_SIZE + sizeof(Ifx_Fifo) + 8] __attribute__((aligned(8)));

static char g_rxLine[32];
static uint8 g_rxIdx = 0;
static uint32 g_blinkMs = 500;

IFX_INTERRUPT(asclin0TxISR_dma, 0, INTPRIO_ASCLIN0_TX);
void asclin0TxISR_dma(void)
{
    IfxAsclin_Asc_isrTransmit(&g_ascHandle);
}

IFX_INTERRUPT(asclin0RxISR_dma, 0, INTPRIO_ASCLIN0_RX);
void asclin0RxISR_dma(void)
{
    IfxAsclin_Asc_isrReceive(&g_ascHandle);
}

static void uart_send_str(const char *s)
{
    Ifx_SizeT len = (Ifx_SizeT)strlen(s);
    IfxAsclin_Asc_write(&g_ascHandle, s, &len, TIME_INFINITE);
}

static void initLED(void)
{
    IfxPort_setPinMode(LED_DMA_SUCCESS, IfxPort_Mode_outputPushPullGeneral);
    IfxPort_setPinMode(LED_DMA_FAILURE, IfxPort_Mode_outputPushPullGeneral);
    IfxPort_setPinHigh(LED_DMA_SUCCESS);
    IfxPort_setPinHigh(LED_DMA_FAILURE);
}

void initUART(void)
{
    IfxAsclin_Asc_Config ascConfig;
    IfxAsclin_Asc_initModuleConfig(&ascConfig, &MODULE_ASCLIN0);
    ascConfig.baudrate.baudrate = UART_BAUDRATE;
    ascConfig.interrupt.rxPriority = INTPRIO_ASCLIN0_RX;
    ascConfig.interrupt.txPriority = INTPRIO_ASCLIN0_TX;
    ascConfig.interrupt.typeOfService = IfxCpu_Irq_getTos(IfxCpu_getCoreIndex());
    ascConfig.rxBuffer = &g_ascRxBuffer;
    ascConfig.rxBufferSize = UART_RX_BUFFER_SIZE;
    ascConfig.txBuffer = &g_ascTxBuffer;
    ascConfig.txBufferSize = UART_TX_BUFFER_SIZE;
    const IfxAsclin_Asc_Pins pins = {
        NULL_PTR, IfxPort_InputMode_pullUp,
        &IfxAsclin0_RXA_P14_1_IN, IfxPort_InputMode_pullUp,
        NULL_PTR, IfxPort_OutputMode_pushPull,
        &IfxAsclin0_TX_P14_0_OUT, IfxPort_OutputMode_pushPull,
        IfxPort_PadDriver_cmosAutomotiveSpeed1
    };
    ascConfig.pins = &pins;
    IfxAsclin_Asc_initModule(&g_ascHandle, &ascConfig);
}

void initDMA(void)
{
    IfxDma_Dma_initModuleConfig(&g_DMA.dmaConfig, &MODULE_DMA);
    IfxDma_Dma_initModule(&g_DMA.dmaHandle, &g_DMA.dmaConfig);
    IfxDma_Dma_initChannelConfig(&g_DMA.dmaChNCfg, &g_DMA.dmaHandle);

    g_DMA.dmaChNCfg.channelId = DMA_CHANNEL_ID;
    g_DMA.dmaChNCfg.moveSize = IfxDma_ChannelMoveSize_32bit;
    g_DMA.dmaChNCfg.transferCount = (uint16)DATA_ARRAY_LENGTH;
    g_DMA.dmaChNCfg.requestMode = IfxDma_ChannelRequestMode_completeTransactionPerRequest;
    IfxDma_Dma_initChannel(&g_DMA.dmaChannel, &g_DMA.dmaChNCfg);

    g_DMA.pSourceAddressForDmaTransfer = g_dataForDmaTransfer;
    g_DMA.pDestinationAddressForDmaTransfer = g_dmaLmuDestination;

    initLED();
}

static void runDmaCmdCopy(const char *cmd)
{
    /* Write command into DSPR0 source buffer */
    memset(g_dataForDmaTransfer, 0, sizeof(g_dataForDmaTransfer));
    memset(g_dmaLmuDestination, 0, sizeof(g_dmaLmuDestination));
    strncpy((char *)g_dataForDmaTransfer, cmd, sizeof(g_dataForDmaTransfer) - 1);

    /* Configure and trigger DMA transfer DSPR0 -> DLMU0 */
    g_DMA.dmaChNCfg.sourceAddress = (uint32)g_dataForDmaTransfer;
    g_DMA.dmaChNCfg.destinationAddress = (uint32)g_dmaLmuDestination;
    IfxDma_Dma_initChannel(&g_DMA.dmaChannel, &g_DMA.dmaChNCfg);
    IfxDma_Dma_startChannelTransaction(&g_DMA.dmaChannel);

    while (IfxDma_Dma_getAndClearChannelInterrupt(&g_DMA.dmaChannel) != TRUE)
    {
        __nop();
    }

    /* Compare DSPR0 source vs DLMU0 destination */
    int match = (memcmp(g_dataForDmaTransfer, g_dmaLmuDestination, sizeof(g_dataForDmaTransfer)) == 0);
    const char *dstStr = (const char *)g_dmaLmuDestination;
    char msg[128];

    if (match)
    {
        g_DMA.successfulDmaTransaction++;
        IfxPort_setPinHigh(LED_DMA_FAILURE);

        if (strcmp(dstStr, "SLOW") == 0 || strcmp(dstStr, "slow") == 0)
        {
            g_blinkMs = 1000;
            snprintf(msg, sizeof(msg), "\r\nDMA PASS: DLMU0=\"%s\" -> Blink SLOW (1000 ms)\r\n", dstStr);
        }
        else if (strcmp(dstStr, "MEDIUM") == 0 || strcmp(dstStr, "medium") == 0)
        {
            g_blinkMs = 300;
            snprintf(msg, sizeof(msg), "\r\nDMA PASS: DLMU0=\"%s\" -> Blink MEDIUM (300 ms)\r\n", dstStr);
        }
        else if (strcmp(dstStr, "FAST") == 0 || strcmp(dstStr, "fast") == 0)
        {
            g_blinkMs = 80;
            snprintf(msg, sizeof(msg), "\r\nDMA PASS: DLMU0=\"%s\" -> Blink FAST (80 ms)\r\n", dstStr);
        }
        else if (strcmp(dstStr, "CLEAR") == 0 || strcmp(dstStr, "clear") == 0)
        {
            g_blinkMs = 0;
            IfxPort_setPinHigh(LED_DMA_SUCCESS); /* LED OFF (active-low) */
            snprintf(msg, sizeof(msg), "\r\nDMA PASS: DLMU0=\"%s\" -> LED OFF\r\n", dstStr);
        }
        else
        {
            snprintf(msg, sizeof(msg), "\r\nDMA PASS: DLMU0=\"%s\" (use SLOW / MEDIUM / FAST / CLEAR)\r\n", dstStr);
        }
    }
    else
    {
        g_DMA.failedDmaTransaction++;
        IfxPort_setPinLow(LED_DMA_FAILURE);
        snprintf(msg, sizeof(msg), "\r\nDMA FAIL: mismatch between DSPR0 and DLMU0!\r\n");
    }

    uart_send_str(msg);
}

void runDMA(void)
{
    uart_send_str("\r\nAURIX TC397 DMA Control Ready. Send SLOW, MEDIUM, FAST, or CLEAR:\r\n");

    Ifx_TickTime lastToggle = IfxStm_get(&MODULE_STM0);

    while (1)
    {
        /* Non-blocking UART RX poll */
        if (IfxAsclin_Asc_getReadCount(&g_ascHandle) > 0)
        {
            uint8 ch = IfxAsclin_Asc_blockingRead(&g_ascHandle);
            Ifx_SizeT echoLen = 1;
            IfxAsclin_Asc_write(&g_ascHandle, &ch, &echoLen, TIME_INFINITE);

            if (ch == '\r' || ch == '\n')
            {
                if (g_rxIdx > 0)
                {
                    g_rxLine[g_rxIdx] = '\0';
                    runDmaCmdCopy(g_rxLine);
                    g_rxIdx = 0;
                }
            }
            else if (g_rxIdx < (sizeof(g_rxLine) - 1))
            {
                g_rxLine[g_rxIdx++] = (char)ch;
            }
        }

        /* Non-blocking LED blink based on DMA-stored speed */
        if (g_blinkMs > 0)
        {
            Ifx_TickTime now = IfxStm_get(&MODULE_STM0);
            Ifx_TickTime interval = IfxStm_getTicksFromMilliseconds(BSP_DEFAULT_TIMER, g_blinkMs);
            if ((now - lastToggle) >= interval)
            {
                lastToggle = now;
                IfxPort_togglePin(LED_DMA_SUCCESS);
            }
        }
    }
}
