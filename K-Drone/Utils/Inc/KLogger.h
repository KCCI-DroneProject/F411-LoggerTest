#pragma once

#include <stdint.h>

#include "main.h"

/* 로그 레벨: 숫자가 클수록 자세하다. 설정 레벨보다 큰 로그는 버린다. */
#define K_LOG_LEVEL_NONE  0
#define K_LOG_LEVEL_ERROR 1
#define K_LOG_LEVEL_WARN  2
#define K_LOG_LEVEL_INFO  3
#define K_LOG_LEVEL_DEBUG 4

/* STM·ESP·C++·Python 프로젝트와 같은 이름을 쓴다. 줄바꿈은 자동으로 붙는다. */
#define KLOG_ERROR(...) KLogger_Print(K_LOG_LEVEL_ERROR, __VA_ARGS__)
#define KLOG_WARN(...)  KLogger_Print(K_LOG_LEVEL_WARN, __VA_ARGS__)
#define KLOG_INFO(...)  KLogger_Print(K_LOG_LEVEL_INFO, __VA_ARGS__)
#define KLOG_DEBUG(...) KLogger_Print(K_LOG_LEVEL_DEBUG, __VA_ARGS__)

/* 출력할 UART를 연결하고 출력 뮤텍스를 만든다. osKernelInitialize() 뒤에 한 번 호출한다. */
void KLogger_Init(UART_HandleTypeDef *huart);

void KLogger_SetLevel(uint8_t level);
uint8_t KLogger_GetLevel(void);

/* 레벨 접두사와 줄바꿈을 붙여 출력한다. ISR에서는 출력하지 않고 버린다. */
void KLogger_Print(uint8_t level, const char *format, ...) __attribute__((format(printf, 2, 3)));

/* 레벨·접두사 없이 그대로 출력한다. (CLI 응답용, 줄바꿈은 직접 넣는다) */
void KLogger_Printf(const char *format, ...) __attribute__((format(printf, 1, 2)));

/* 바이트를 그대로 출력한다. (CLI 에코용) */
void KLogger_Write(const uint8_t *data, uint16_t size);
