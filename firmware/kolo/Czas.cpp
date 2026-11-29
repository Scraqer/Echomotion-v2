#include "Czas.h"
#include <esp_attr.h>
#include <esp_rtc_time.h>
#include <limits>
#include <time.h>
#include <sys/time.h>
#include "config.h"

namespace {
constexpr uint32_t ZNACZNIK_CZASU_RTC = 0x435A4153UL;
RTC_DATA_ATTR uint64_t epochPrzedSnemUs = 0;
RTC_DATA_ATTR uint64_t rtcLicznikPrzedSnemUs = 0;
RTC_DATA_ATTR uint32_t znacznikCzasuRTC = 0;
}

bool Czas::czasWazny() {
    return czasWazny(pobierzTeraz());
}

bool Czas::czasWazny(uint32_t epoch) {
    return epoch >= MIN_PRAWIDLOWY_EPOCH;
}

uint32_t Czas::pobierzTeraz() {
    const time_t teraz = time(nullptr);
    if (teraz < 0 ||
        static_cast<uint64_t>(teraz) > std::numeric_limits<uint32_t>::max()) {
        return 0;
    }
    const uint32_t epoch = static_cast<uint32_t>(teraz);
    return czasWazny(epoch) ? epoch : 0;
}

bool Czas::ustawCzas(uint32_t epoch) {
    if (!czasWazny(epoch)) return false;

    struct timeval tv;
    tv.tv_sec = static_cast<time_t>(epoch);
    tv.tv_usec = 0;
    return settimeofday(&tv, nullptr) == 0;
}

bool Czas::zapiszKopieRTC() {
    struct timeval teraz;
    if (gettimeofday(&teraz, nullptr) != 0 || teraz.tv_sec < 0 ||
        static_cast<uint64_t>(teraz.tv_sec) >
            std::numeric_limits<uint32_t>::max() ||
        !czasWazny(static_cast<uint32_t>(teraz.tv_sec))) {
        return false;
    }

    epochPrzedSnemUs = static_cast<uint64_t>(teraz.tv_sec) * 1000000ULL +
                       static_cast<uint64_t>(teraz.tv_usec);
    rtcLicznikPrzedSnemUs = esp_rtc_get_time_us();
    znacznikCzasuRTC = ZNACZNIK_CZASU_RTC;
    return true;
}

bool Czas::odtworzZKopiiRTC() {
    if (znacznikCzasuRTC != ZNACZNIK_CZASU_RTC) return false;

    const uint64_t terazRtcUs = esp_rtc_get_time_us();
    if (terazRtcUs < rtcLicznikPrzedSnemUs) return false;
    const uint64_t epochTerazUs =
        epochPrzedSnemUs + (terazRtcUs - rtcLicznikPrzedSnemUs);
    const uint64_t epochSekundy = epochTerazUs / 1000000ULL;
    if (epochSekundy > std::numeric_limits<uint32_t>::max() ||
        !czasWazny(static_cast<uint32_t>(epochSekundy))) {
        return false;
    }

    struct timeval teraz;
    teraz.tv_sec = static_cast<time_t>(epochSekundy);
    teraz.tv_usec = static_cast<suseconds_t>(epochTerazUs % 1000000ULL);
    return settimeofday(&teraz, nullptr) == 0;
}