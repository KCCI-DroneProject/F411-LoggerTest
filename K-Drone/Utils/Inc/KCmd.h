#pragma once

#include <stdint.h>

#include "main.h"

#define K_CMD_TOKEN_SIZE 12
#define K_CMD_COUNT(commands) ((uint8_t)(sizeof(commands) / sizeof((commands)[0])))

/* args: 명령 이름 뒤의 나머지 문자열 (앞 공백 제거됨, 없으면 "") */
typedef void (*KCmdHandler)(const char *args);

typedef struct
{
    const char *name;
    KCmdHandler handler;
} KCmdEntry;

/* 명령을 받을 UART를 연결하고 수신 태스크를 시작한다. osKernelInitialize() 뒤에 한 번 호출한다.
   응답은 KLogger 출력 경로로 나간다. */
void KCmd_Init(UART_HandleTypeDef *huart);

/* 공백 전까지 잘라 token에 복사하고 다음 위치를 반환한다. token 크기를 넘으면 NULL. */
const char *KCmd_NextToken(const char *p, char *token, uint8_t size);

/* 첫 토큰으로 명령을 찾아 나머지 인자를 넘긴다. 없으면 명령 목록을 출력한다.
   group은 하위 명령일 때 usage에 표시할 이름, 최상위면 NULL. */
void KCmd_Dispatch(const char *args, const char *group, const KCmdEntry *commands, uint8_t count);
