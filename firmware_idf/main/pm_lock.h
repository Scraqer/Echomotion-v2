#pragma once

#include "esp_pm.h"

extern esp_pm_lock_handle_t noLightSleepLock;

class NoLightSleepGuard {
public:
    NoLightSleepGuard() : acquired_(noLightSleepLock &&
                                    esp_pm_lock_acquire(noLightSleepLock) == ESP_OK) {}
    ~NoLightSleepGuard() {
        if (acquired_) esp_pm_lock_release(noLightSleepLock);
    }
    bool acquired() const { return acquired_; }

    NoLightSleepGuard(const NoLightSleepGuard&) = delete;
    NoLightSleepGuard& operator=(const NoLightSleepGuard&) = delete;

private:
    bool acquired_;
};
