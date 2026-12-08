#include "KCmd.h"

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "KLogger.h"
#include "cmsis_os.h"

/* 가장 긴 명령 한 줄 + '\0' */
#define K_CMD_LINE_SIZE        64
/* 태스크가 처리하기 전까지 쌓아둘 수 있는 수신 바이트 수. 넘치면 버린다. */
#define K_CMD_RX_QUEUE_SIZE    64
/* vsnprintf(KLogger)를 호출하므로 여유 있게 잡는다. */
#define K_CMD_TASK_STACK_BYTES 2048
#define K_CMD_ASCII_DELETE     0x7F

static UART_HandleTypeDef *cmdUart = NULL;
static osMessageQueueId_t rxQueue = NULL;
/* HAL_UART_Receive_IT가 1바이트씩 채우는 버퍼. ISR만 쓴다. */
static uint8_t rxByte;

/* 아래 상태는 명령 태스크만 쓴다. */
static char line[K_CMD_LINE_SIZE];
static uint8_t lineLength = 0;
static bool lineOverflow = false;
static bool lastWasCR = false;

// ---------------------------------------------------------------------------
// sys <command>
// ---------------------------------------------------------------------------

static void KCmd_SysTick(const char *args)
{
    (void)args;
    KLogger_Printf("tick=%lu ms\r\n", (unsigned long)HAL_GetTick());
}

static void KCmd_SysLog(const char *args)
{
    char *end;
    const long level = strtol(args, &end, 10);
    if (end == args || level < K_LOG_LEVEL_NONE || level > K_LOG_LEVEL_DEBUG)
    {
        KLogger_Printf("log level=%u\r\n", KLogger_GetLevel());
        KLogger_Printf("usage: sys log <0:none 1:error 2:warn 3:info 4:debug>\r\n");
        return;
    }

    KLogger_SetLevel((uint8_t)level);
    KLogger_Printf("log level=%u\r\n", KLogger_GetLevel());
}

static const KCmdEntry SYS_COMMANDS[] = {
    {"tick", KCmd_SysTick},
    {"log", KCmd_SysLog},
};

static void KCmd_Sys(const char *args)
{
    KCmd_Dispatch(args, "sys", SYS_COMMANDS, K_CMD_COUNT(SYS_COMMANDS));
}

// ---------------------------------------------------------------------------
// imu <command>
// ---------------------------------------------------------------------------

static void KCmd_ImuRead(const char *args)
{
    (void)args;
    /* shortcut: IMU 드라이버가 없어 출력 형식만 정해둔다, KImu 모듈이 생기면 KImu_GetData() 값으로 교체 */
    KLogger_Printf("IMU,%d,%d,%d,%d,%d,%d\r\n", 0, 0, 0, 0, 0, 0);
}

static const KCmdEntry IMU_COMMANDS[] = {
    {"read", KCmd_ImuRead},
};

static void KCmd_Imu(const char *args)
{
    KCmd_Dispatch(args, "imu", IMU_COMMANDS, K_CMD_COUNT(IMU_COMMANDS));
}

// ---------------------------------------------------------------------------
// 최상위 명령 테이블 — 명령 그룹을 추가할 때는 여기에 한 줄 추가한다.
// ---------------------------------------------------------------------------

static const KCmdEntry COMMANDS[] = {
    {"sys", KCmd_Sys},
    {"imu", KCmd_Imu},
};

// ---------------------------------------------------------------------------
// 토큰 분리 / 디스패치
// ---------------------------------------------------------------------------

const char *KCmd_NextToken(const char *p, char *token, uint8_t size)
{
    while (*p == ' ')
    {
        ++p;
    }

    uint8_t n = 0;
    bool truncated = false;
    while (*p != '\0' && *p != ' ')
    {
        if (n < size - 1)
        {
            token[n++] = *p;
        }
        else
        {
            truncated = true;
        }
        ++p;
    }
    token[n] = '\0';
    return truncated ? NULL : p;
}

void KCmd_Dispatch(const char *args, const char *group, const KCmdEntry *commands, uint8_t count)
{
    char token[K_CMD_TOKEN_SIZE];
    const char *p = KCmd_NextToken(args, token, sizeof(token));

    if (p != NULL && token[0] != '\0')
    {
        for (uint8_t i = 0; i < count; ++i)
        {
            if (strcasecmp(token, commands[i].name) == 0)
            {
                while (*p == ' ')
                {
                    ++p;
                }
                commands[i].handler(p);
                return;
            }
        }
    }

    if (group == NULL)
    {
        KLogger_Printf("commands:\r\n");
    }
    else
    {
        KLogger_Printf("usage: %s <command>\r\n", group);
    }
    for (uint8_t i = 0; i < count; ++i)
    {
        KLogger_Printf("  %s\r\n", commands[i].name);
    }
}

// ---------------------------------------------------------------------------
// 한 줄 입력 처리 (명령 태스크)
// ---------------------------------------------------------------------------

static void KCmd_Echo(const char *text, uint16_t length)
{
    KLogger_Write((const uint8_t *)text, length);
}

static void KCmd_ProcessChar(char c)
{
    /* \r\n 으로 들어오면 \n 은 이미 처리한 줄바꿈이라 무시한다. */
    if (c == '\n' && lastWasCR)
    {
        lastWasCR = false;
        return;
    }
    lastWasCR = (c == '\r');

    /* 백스페이스 (터미널에 따라 0x08 또는 0x7F) */
    if (c == '\b' || c == K_CMD_ASCII_DELETE)
    {
        if (lineLength > 0 && !lineOverflow)
        {
            --lineLength;
            KCmd_Echo("\b \b", 3);
        }
        return;
    }

    if (c == '\r' || c == '\n')
    {
        KCmd_Echo("\r\n", 2);
        line[lineLength] = '\0';
        if (lineOverflow)
        {
            KLogger_Printf("command too long\r\n");
        }
        else if (lineLength > 0)
        {
            KCmd_Dispatch(line, NULL, COMMANDS, K_CMD_COUNT(COMMANDS));
        }
        lineLength = 0;
        lineOverflow = false;
        return;
    }

    KCmd_Echo(&c, 1);

    /* '\0' 자리 1바이트를 남겨둔다. 넘치면 줄바꿈까지 버린다. */
    if (lineLength < K_CMD_LINE_SIZE - 1)
    {
        line[lineLength++] = c;
    }
    else
    {
        lineOverflow = true;
    }
}

static void KCmd_Task(void *argument)
{
    (void)argument;
    uint8_t c;

    for (;;)
    {
        if (osMessageQueueGet(rxQueue, &c, NULL, osWaitForever) == osOK)
        {
            KCmd_ProcessChar((char)c);
        }
    }
}

// ---------------------------------------------------------------------------
// 수신 (UART 인터럽트)
// ---------------------------------------------------------------------------

/* ISR에서도 호출되므로 실패해도 로그를 남기지 않는다. (KLogger는 ISR에서 출력하지 않음) */
static void KCmd_StartReceive(void)
{
    (void)HAL_UART_Receive_IT(cmdUart, &rxByte, 1);
}

/* shortcut: HAL 콜백은 프로젝트에 하나만 정의할 수 있어 여기서 정의한다,
   다른 모듈도 UART 수신 콜백이 필요해지면 한 곳에서 huart별로 나눠 호출하도록 옮긴다. */
void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart != cmdUart)
    {
        return;
    }
    /* 큐가 가득 차면 timeout 0이라 바로 실패하고 그 바이트는 버린다. */
    osMessageQueuePut(rxQueue, &rxByte, 0, 0);
    KCmd_StartReceive();
}

/* 오버런 등 오류가 나면 HAL이 수신을 멈추므로 다시 시작한다. */
void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
    if (huart != cmdUart)
    {
        return;
    }
    KCmd_StartReceive();
}

void KCmd_Init(UART_HandleTypeDef *huart)
{
    rxQueue = osMessageQueueNew(K_CMD_RX_QUEUE_SIZE, sizeof(uint8_t), NULL);
    const osThreadAttr_t taskAttributes = {
        .name = "cmdTask",
        .stack_size = K_CMD_TASK_STACK_BYTES,
        .priority = osPriorityBelowNormal,
    };
    if (rxQueue == NULL || osThreadNew(KCmd_Task, NULL, &taskAttributes) == NULL)
    {
        KLOG_ERROR("cmd init failed (FreeRTOS heap)");
        return;
    }

    /* 큐와 태스크가 준비된 뒤에 연결해야 콜백이 NULL 큐에 넣지 않는다. */
    cmdUart = huart;
    KCmd_StartReceive();
}
