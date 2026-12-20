#pragma once

#include <cstddef>
#include <cstdint>

#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "rekord.h"

struct SyncCommand {
    uint32_t fromSeq;
    uint32_t toSeq;
    uint16_t connHandle;
    bool paged;
};

esp_err_t bleServiceInit(uint32_t deviceId);
void bleServiceUpdate(uint32_t lastSeq, uint32_t total, uint8_t battery,
                      uint32_t epoch);
bool bleServicePopTime(uint32_t& epoch);
bool bleServicePopCommand(SyncCommand& command);
bool bleServiceConnected();
bool bleServiceHistorySubscribed(uint16_t connHandle);
uint16_t bleServiceConnectionHandle();
uint64_t bleServiceLastActivityUs();
bool bleServiceSendRecords(const Rekord* records, size_t count,
                           uint16_t connHandle);
bool bleServiceSendRecord(const Rekord& record, uint16_t connHandle);
void bleServiceDisconnect(uint16_t connHandle);
