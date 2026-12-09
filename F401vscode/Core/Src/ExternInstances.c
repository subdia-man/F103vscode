#include "main.h"
#include "usbd_cdc_if.h"
#include <stdbool.h>
#include <string.h>

extern void pushRxDataToQueue(uint8_t *Buf, uint32_t Len);

static uint8_t UsartTxBuffer[64];
static uint16_t UsartTxLen = 0;
static volatile bool isNeedTransmit = false;

void setUsartTxFlag(void)
{
    isNeedTransmit = true;
}

void setUsartTxBuffer(uint8_t *Buf, uint16_t Len)
{
    if (Len > sizeof(UsartTxBuffer))
    {
        Len = sizeof(UsartTxBuffer);
    }
    memcpy(UsartTxBuffer, Buf, Len);
    UsartTxLen = Len;
    setUsartTxFlag();
}

void transmitToUsart(void)
{
    if (isNeedTransmit && UsartTxLen > 0)
    {
        if (CDC_Transmit_FS(UsartTxBuffer, UsartTxLen) == USBD_OK)
        {
            isNeedTransmit = false;
            UsartTxLen = 0;
        }
    }
}

void setRxBufferToQueue(uint8_t *Buf, uint32_t Len)
{
    // Больше НЕ вызываем здесь setUsartTxFlag()!
    // Флаг передачи поднимется только тогда, когда парсер реально положит ответ в UsartTxBuffer.
    pushRxDataToQueue(Buf, Len);
}
