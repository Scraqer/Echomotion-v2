#pragma once

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

constexpr uint32_t APP_EVENT_GPIO = 1U << 0;
constexpr uint32_t APP_EVENT_BLE = 1U << 1;

extern TaskHandle_t appTaskHandle;
