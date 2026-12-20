#pragma once

#include <cstddef>
#include <cstdint>

#include "esp_err.h"
#include "rekord.h"

class HistoryStore {
public:
    esp_err_t begin();
    bool append(uint32_t epoch, uint16_t count, uint32_t& seq);
    bool readPage(uint32_t fromSeq, uint32_t toSeq, Rekord* records,
                  size_t capacity, size_t& count, uint32_t& oldestSeq);
    uint32_t lastSeq() const { return lastSeq_; }
    size_t fileSize() const;

private:
    bool recoverFiles();
    bool repairTruncatedFile();
    bool validateFile();
    bool compact();
    bool replaceWithTemporary();
    bool enoughHeap() const;

    uint32_t lastSeq_ = 0;
};
