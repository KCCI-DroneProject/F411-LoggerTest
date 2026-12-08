#include "KLogger.h"

#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>

#include "cmsis_os.h"

/* 한 줄 최대 길이. 넘치는 부분은 잘린다. */
#define K_LOG_BUFFER_SIZE     128
#define K_LOG_LOCK_TIMEOUT_MS 100
/* 115200bps에서 버퍼 전체(128B)를 보내는 데 약 11ms가 걸린다. */
#define K_LOG_TX_TIMEOUT_MS   100

static const char *const LEVEL_NAMES[] = {"", "E", "W", "I", "D"};

static UART_HandleTypeDef *logUart = NULL;
static osMutexId_t logMutex = NULL;
static uint8_t logLevel = K_LOG_LEVEL_DEBUG;
/* logMutex로 보호한다. */
static char logBuffer[K_LOG_BUFFER_SIZE];

void KLogger_Init(UART_HandleTypeDef *huart)
{
    logUart = huart;
    logMutex = osMutexNew(NULL);
}

void KLogger_SetLevel(uint8_t level)
{
    logLevel = level > K_LOG_LEVEL_DEBUG ? K_LOG_LEVEL_DEBUG : level;
}

uint8_t KLogger_GetLevel(void)
{
    return logLevel;
}

/* ISR에서는 뮤텍스·블로킹 전송을 쓸 수 없으므로 출력하지 않는다. */
static bool KLogger_CanOutput(void)
{
    return logUart != NULL && __get_IPSR() == 0U;
}

/* 스케줄러 시작 전에는 태스크가 하나뿐이라 뮤텍스 없이 출력한다. */
static bool KLogger_TryLock(void)
{
    if (osKernelGetState() != osKernelRunning)
    {
        return true;
    }
    return logMutex != NULL && osMutexAcquire(logMutex, K_LOG_LOCK_TIMEOUT_MS) == osOK;
}

static void KLogger_Unlock(void)
{
    if (osKernelGetState() == osKernelRunning)
    {
        osMutexRelease(logMutex);
    }
}

/* logBuffer에 이미 채워진 length 바이트를 보낸다. 잠금 상태에서 호출한다. */
static void KLogger_TransmitBuffer(int length)
{
    if (length <= 0)
    {
        return;
    }
    if (length >= K_LOG_BUFFER_SIZE)
    {
        length = K_LOG_BUFFER_SIZE - 1;
    }
    HAL_UART_Transmit(logUart, (const uint8_t *)logBuffer, (uint16_t)length, K_LOG_TX_TIMEOUT_MS);
}

void KLogger_Print(uint8_t level, const char *format, ...)
{
    if (level == K_LOG_LEVEL_NONE || level > logLevel || !KLogger_CanOutput())
    {
        return;
    }
    if (!KLogger_TryLock())
    {
        return;
    }

    /* 줄바꿈 2바이트 자리를 남겨두고 본문을 채운다. */
    const int bodySize = K_LOG_BUFFER_SIZE - 2;
    int length = snprintf(logBuffer, (size_t)bodySize, "[%lu][%s] ", (unsigned long)HAL_GetTick(), LEVEL_NAMES[level]);
    if (length >= 0 && length < bodySize)
    {
        va_list args;
        va_start(args, format);
        const int written = vsnprintf(logBuffer + length, (size_t)(bodySize - length), format, args);
        va_end(args);
        if (written > 0)
        {
            length += written;
        }
    }
    if (length < 0)
    {
        length = 0;
    }
    if (length > bodySize - 1)
    {
        length = bodySize - 1;
    }

    logBuffer[length++] = '\r';
    logBuffer[length++] = '\n';
    KLogger_TransmitBuffer(length);
    KLogger_Unlock();
}

void KLogger_Printf(const char *format, ...)
{
    if (!KLogger_CanOutput())
    {
        return;
    }
    if (!KLogger_TryLock())
    {
        return;
    }

    va_list args;
    va_start(args, format);
    const int length = vsnprintf(logBuffer, sizeof(logBuffer), format, args);
    va_end(args);

    KLogger_TransmitBuffer(length);
    KLogger_Unlock();
}

void KLogger_Write(const uint8_t *data, uint16_t size)
{
    if (!KLogger_CanOutput())
    {
        return;
    }
    if (!KLogger_TryLock())
    {
        return;
    }

    HAL_UART_Transmit(logUart, data, size, K_LOG_TX_TIMEOUT_MS);
    KLogger_Unlock();
}
