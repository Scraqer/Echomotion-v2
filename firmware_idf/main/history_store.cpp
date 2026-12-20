#include "history_store.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <sys/stat.h>
#include <unistd.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_heap_caps.h"
#include "esp_check.h"
#include "esp_littlefs.h"
#include "esp_log.h"
#include "nvs.h"
#include "pm_lock.h"

namespace {
constexpr char TAG[] = "history";
constexpr char BASE[] = "/littlefs";
constexpr char PATH[] = "/littlefs/historia.bin";
constexpr char TEMP[] = "/littlefs/historia.tmp";
constexpr char BACKUP[] = "/littlefs/historia.bak";
constexpr size_t MAX_BYTES = 100000;
constexpr size_t MIN_HEAP = 16 * 1024;
constexpr size_t COMPACT_BATCH = 32;
constexpr uint32_t LAST_SEQ_MAX = UINT32_MAX - 1;

size_t temporaryFileSize() {
    struct stat status {};
    return stat(TEMP, &status) == 0 ? static_cast<size_t>(status.st_size) : 0;
}
}

bool HistoryStore::enoughHeap() const {
    const uint32_t freeHeap = heap_caps_get_free_size(MALLOC_CAP_8BIT);
    const uint32_t largest = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT);
    if (freeHeap >= MIN_HEAP && largest >= MIN_HEAP) return true;
    ESP_LOGE(TAG, "Heap guard: free=%lu largest=%lu bytes",
             static_cast<unsigned long>(freeHeap),
             static_cast<unsigned long>(largest));
    return false;
}

esp_err_t HistoryStore::begin() {
    esp_vfs_littlefs_conf_t conf{};
    conf.base_path = BASE;
    conf.partition_label = "spiffs";
    conf.format_if_mount_failed = false;
    esp_err_t err = esp_vfs_littlefs_register(&conf);
    if (err != ESP_OK) return err;
    if (!recoverFiles() || !repairTruncatedFile() || !validateFile()) {
        return ESP_FAIL;
    }

    nvs_handle_t nvs;
    err = nvs_open("kolo", NVS_READONLY, &nvs);
    uint32_t savedSeq = 0;
    if (err == ESP_OK) {
        const esp_err_t getErr = nvs_get_u32(nvs, "ostSeq", &savedSeq);
        nvs_close(nvs);
        if (getErr != ESP_OK && getErr != ESP_ERR_NVS_NOT_FOUND) return getErr;
    } else if (err != ESP_ERR_NVS_NOT_FOUND) {
        return err;
    }

    const size_t size = fileSize();
    if (size == 0) {
        lastSeq_ = savedSeq;
        return ESP_OK;
    }

    FILE* file = fopen(PATH, "rb");
    if (!file) return ESP_FAIL;
    Rekord first{};
    Rekord last{};
    const bool readOk = fread(&first, sizeof(first), 1, file) == 1 &&
                        fseek(file, -static_cast<long>(sizeof(last)), SEEK_END) == 0 &&
                        fread(&last, sizeof(last), 1, file) == 1;
    fclose(file);
    if (!readOk || first.seq == 0 || last.seq == 0 ||
        last.seq == UINT32_MAX) return ESP_FAIL;
    lastSeq_ = last.seq;
    return ESP_OK;
}

bool HistoryStore::recoverFiles() {
    if (access(PATH, F_OK) != 0 && access(BACKUP, F_OK) == 0) {
        if (rename(BACKUP, PATH) != 0) return false;
    } else if (access(PATH, F_OK) == 0 && access(BACKUP, F_OK) == 0) {
        if (remove(BACKUP) != 0) return false;
    }
    if (access(TEMP, F_OK) == 0 && remove(TEMP) != 0) return false;
    return true;
}

bool HistoryStore::repairTruncatedFile() {
    const size_t size = fileSize();
    const size_t validSize = size - size % sizeof(Rekord);
    if (validSize == size) return true;
    FILE* source = fopen(PATH, "rb");
    FILE* target = fopen(TEMP, "wb");
    if (!source || !target) {
        if (source) fclose(source);
        if (target) fclose(target);
        return false;
    }
    uint8_t buffer[64];
    size_t remaining = validSize;
    bool ok = true;
    while (remaining > 0) {
        const size_t chunk = std::min(remaining, sizeof(buffer));
        if (fread(buffer, 1, chunk, source) != chunk ||
            fwrite(buffer, 1, chunk, target) != chunk) {
            ok = false;
            break;
        }
        remaining -= chunk;
    }
    if (fclose(source) != 0) ok = false;
    if (fclose(target) != 0) ok = false;
    if (!ok || !replaceWithTemporary()) {
        remove(TEMP);
        return false;
    }
    return true;
}

bool HistoryStore::validateFile() {
    FILE* file = fopen(PATH, "rb");
    if (!file) return errno == ENOENT;
    const size_t count = fileSize() / sizeof(Rekord);
    uint32_t previous = 0;
    Rekord record{};
    bool ok = true;
    for (size_t i = 0; i < count; ++i) {
        if (fread(&record, sizeof(record), 1, file) != 1 ||
            record.seq == 0 || record.seq == UINT32_MAX ||
            (previous != 0 && record.seq != previous + 1)) {
            ok = false;
            break;
        }
        previous = record.seq;
    }
    fclose(file);
    return ok;
}

size_t HistoryStore::fileSize() const {
    struct stat status {};
    return stat(PATH, &status) == 0 ? static_cast<size_t>(status.st_size) : 0;
}

bool HistoryStore::readPage(uint32_t fromSeq, uint32_t toSeq, Rekord* records,
                            size_t capacity, size_t& count,
                            uint32_t& oldestSeq) {
    count = 0;
    oldestSeq = 0;
    if (!records || capacity == 0 || !enoughHeap()) return false;
    FILE* file = fopen(PATH, "rb");
    if (!file) return errno == ENOENT;

    const size_t size = fileSize();
    if (size % sizeof(Rekord) != 0 || size == 0) {
        fclose(file);
        return size == 0;
    }
    Rekord first{};
    if (fread(&first, sizeof(first), 1, file) != 1) {
        fclose(file);
        return false;
    }
    oldestSeq = first.seq;
    const uint32_t start = fromSeq == 0 || fromSeq < oldestSeq
                               ? oldestSeq : fromSeq;
    if (start > toSeq) {
        fclose(file);
        return true;
    }
    const uint64_t offset =
        static_cast<uint64_t>(start - oldestSeq) * sizeof(Rekord);
    if (offset >= size || fseek(file, static_cast<long>(offset), SEEK_SET) != 0) {
        fclose(file);
        return offset >= size;
    }

    uint32_t expected = start;
    while (count < capacity) {
        Rekord record{};
        if (fread(&record, sizeof(record), 1, file) != 1) break;
        if (record.seq != expected || record.seq > toSeq) {
            if (record.seq > toSeq) break;
            fclose(file);
            return false;
        }
        records[count++] = record;
        ++expected;
    }
    const bool readOk = ferror(file) == 0;
    fclose(file);
    return readOk;
}

bool HistoryStore::append(uint32_t epoch, uint16_t count, uint32_t& seq) {
    if (lastSeq_ >= LAST_SEQ_MAX || count == 0 || !enoughHeap()) return false;
    NoLightSleepGuard guard;
    if (!guard.acquired()) return false;
    if (fileSize() + sizeof(Rekord) >= MAX_BYTES && !compact()) return false;

    FILE* file = fopen(PATH, "ab");
    if (!file) return false;
    const Rekord record{lastSeq_ + 1, epoch, count};
    const bool ok = fwrite(&record, sizeof(record), 1, file) == 1 &&
                    fflush(file) == 0;
    const bool closed = fclose(file) == 0;
    if (!ok || !closed) return false;
    lastSeq_ = record.seq;
    seq = record.seq;
    return true;
}

bool HistoryStore::compact() {
    if (!enoughHeap()) return false;
    const size_t bytes = fileSize();
    if (bytes % sizeof(Rekord) != 0) return false;
    const size_t records = bytes / sizeof(Rekord);
    if (records == 0) return true;

    FILE* source = fopen(PATH, "rb");
    if (!source) return false;
    const size_t skip = records / 2;
    if (fseek(source, static_cast<long>(skip * sizeof(Rekord)), SEEK_SET) != 0) {
        fclose(source);
        return false;
    }
    FILE* target = fopen(TEMP, "wb");
    if (!target) {
        fclose(source);
        return false;
    }

    Rekord buffer[COMPACT_BATCH];
    size_t remaining = records - skip;
    uint32_t previous = 0;
    bool ok = true;
    while (remaining > 0) {
        const size_t batch = std::min(remaining, COMPACT_BATCH);
        if (fread(buffer, sizeof(Rekord), batch, source) != batch) {
            ok = false;
            break;
        }
        for (size_t i = 0; i < batch; ++i) {
            if (buffer[i].seq == 0 || buffer[i].seq == UINT32_MAX ||
                (previous != 0 && buffer[i].seq != previous + 1)) {
                ok = false;
                break;
            }
            previous = buffer[i].seq;
        }
        if (!ok || fwrite(buffer, sizeof(Rekord), batch, target) != batch) {
            ok = false;
            break;
        }
        remaining -= batch;
        taskYIELD();
    }
    if (fclose(source) != 0) ok = false;
    if (fflush(target) != 0) ok = false;
    if (fclose(target) != 0) ok = false;
    if (!ok || temporaryFileSize() != (records - skip) * sizeof(Rekord)) {
        remove(TEMP);
        return false;
    }

    nvs_handle_t nvs;
    if (nvs_open("kolo", NVS_READWRITE, &nvs) != ESP_OK) return false;
    const esp_err_t setErr = nvs_set_u32(nvs, "ostSeq", lastSeq_);
    const esp_err_t commitErr = setErr == ESP_OK ? nvs_commit(nvs) : setErr;
    nvs_close(nvs);
    if (commitErr != ESP_OK) return false;
    return replaceWithTemporary();
}

bool HistoryStore::replaceWithTemporary() {
    if (access(BACKUP, F_OK) == 0 && remove(BACKUP) != 0) return false;
    const bool hasSource = access(PATH, F_OK) == 0;
    if (hasSource && rename(PATH, BACKUP) != 0) return false;
    if (rename(TEMP, PATH) != 0) {
        if (hasSource) rename(BACKUP, PATH);
        return false;
    }
    if (hasSource && remove(BACKUP) != 0) return false;
    return true;
}
