#pragma once

#include "DeviceClassifier.hpp"
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace krax {

enum class FinderSource : uint8_t {
    Ble = 0,
    WifiAp,
    WifiClient,
    WifiAttack,
};

enum class ProximityZone : uint8_t {
    Lost = 0,
    Cold,
    Warm,
    Hot,
    Near,
};

enum class SignalTrend : uint8_t {
    Wait = 0,
    Closer,
    Farther,
    Hold,
    Here,
};

struct FinderTarget {
    bool valid = false;
    FinderSource source = FinderSource::Ble;
    uint8_t mac[6]{};
    uint8_t ip[4]{};
    uint8_t channel = 0;
    bool randomMac = false;
    int8_t initialRssi = -100;
    DeviceKind kind = DeviceKind::Unknown;
    uint8_t confidence = 0;
    char name[33]{};
    char vendor[16]{};
    char modelHint[24]{};
    char reason[24]{};
};

// Shared handoff slot between Scanner / Networks / LAN Devices and FinderModule.
struct FinderBridge {
    static FinderTarget& pending() {
        static FinderTarget s_target{};
        return s_target;
    }

    static void clear() { pending() = FinderTarget{}; }
};

class FinderTracker {
public:
    static constexpr uint8_t kHistoryLen = 28;
    static constexpr uint32_t kStaleMs = 3500;
    static constexpr int8_t kNoSample = -127;

    void reset() {
        memset(history_, kNoSample, sizeof(history_));
        histCount_ = 0;
        hasSample_ = false;
        latestRssi_ = -100;
        emaRssi_ = -100;
        peakRssi_ = -100;
        lastSampleMs_ = 0;
        lastBeepMs_ = 0;
        samples_ = 0;
    }

    void push(int8_t rssi, uint32_t nowMs) {
        if (rssi < -105) rssi = -105;
        if (rssi > -15) rssi = -15;
        latestRssi_ = rssi;
        if (!hasSample_) {
            hasSample_ = true;
            emaRssi_ = rssi;
            peakRssi_ = rssi;
        } else {
            // Smooth fast enough for walking (alpha = 0.5).
            emaRssi_ = static_cast<int8_t>((static_cast<int16_t>(emaRssi_) + rssi) / 2);
            if (rssi > peakRssi_) peakRssi_ = rssi;
        }
        lastSampleMs_ = nowMs;
        ++samples_;
        appendHistory(rssi);
    }

    void pushGap() {
        appendHistory(kNoSample);
    }

    bool hasSample() const { return hasSample_; }
    bool isStale(uint32_t nowMs) const {
        return !hasSample_ || static_cast<uint32_t>(nowMs - lastSampleMs_) > kStaleMs;
    }

    int8_t latest() const { return latestRssi_; }
    int8_t smoothed() const { return emaRssi_; }
    int8_t peak() const { return peakRssi_; }
    uint32_t sampleCount() const { return samples_; }
    uint8_t historyCount() const { return histCount_; }
    int8_t historyAt(uint8_t i) const { return i < histCount_ ? history_[i] : kNoSample; }

    static uint8_t rssiToPct(int8_t rssi) {
        if (rssi <= -95) return 0;
        if (rssi >= -35) return 100;
        return static_cast<uint8_t>((static_cast<int32_t>(rssi + 95) * 100) / 60);
    }

    static ProximityZone zoneFor(int8_t rssi, bool stale) {
        if (stale) return ProximityZone::Lost;
        if (rssi >= -48) return ProximityZone::Near;
        if (rssi >= -60) return ProximityZone::Hot;
        if (rssi >= -74) return ProximityZone::Warm;
        return ProximityZone::Cold;
    }

    static const char* zoneLabel(ProximityZone z) {
        switch (z) {
            case ProximityZone::Near: return "NEAR";
            case ProximityZone::Hot:  return "HOT";
            case ProximityZone::Warm: return "WARM";
            case ProximityZone::Cold: return "COLD";
            default:                  return "WAIT";
        }
    }

    int8_t trendDelta() const {
        int32_t recentSum = 0, olderSum = 0;
        uint8_t recentN = 0, olderN = 0;
        // Scan newest -> oldest, ignoring gaps.
        for (int i = static_cast<int>(histCount_) - 1; i >= 0; --i) {
            const int8_t v = history_[i];
            if (v == kNoSample) continue;
            if (recentN < 3) {
                recentSum += v;
                ++recentN;
            } else if (olderN < 4) {
                olderSum += v;
                ++olderN;
            } else {
                break;
            }
        }
        if (recentN < 2 || olderN < 2) return 0;
        return static_cast<int8_t>((recentSum / recentN) - (olderSum / olderN));
    }

    SignalTrend trend(uint32_t nowMs) const {
        if (isStale(nowMs)) return SignalTrend::Wait;
        if (emaRssi_ >= -48) return SignalTrend::Here;
        const int8_t d = trendDelta();
        if (d >= 3) return SignalTrend::Closer;
        if (d <= -3) return SignalTrend::Farther;
        return SignalTrend::Hold;
    }

    static const char* trendLabel(SignalTrend tr) {
        switch (tr) {
            case SignalTrend::Here:    return "FOUND";
            case SignalTrend::Closer:  return "CLOSER";
            case SignalTrend::Farther: return "TURN";
            case SignalTrend::Hold:    return "WALK";
            default:                   return "WAIT";
        }
    }

    static void formatDistance(int8_t rssi, char* out, size_t maxLen) {
        const char* s = rssi >= -42 ? "<0.5m"
                      : rssi >= -50 ? "~0.8m"
                      : rssi >= -58 ? "~1.5m"
                      : rssi >= -66 ? "~3m"
                      : rssi >= -74 ? "~6m"
                      : rssi >= -82 ? "~10m"
                                    : ">15m";
        snprintf(out, maxLen, "%s", s);
    }

    // Deterministic slot angle (0..359 deg) so radar blips stay stable across sweeps.
    // Note: PCB antenna is omnidirectional; angle represents device slot, not bearing.
    static uint16_t angleForMac(const uint8_t mac[6]) {
        uint32_t h = 2166136261u;
        for (int i = 0; i < 6; ++i) {
            h ^= mac[i];
            h *= 16777619u;
        }
        return static_cast<uint16_t>(h % 360u);
    }

    static uint8_t radiusForRssi(int8_t rssi, uint8_t maxR) {
        const uint8_t pct = rssiToPct(rssi); // 0 = far, 100 = near
        const uint8_t minR = 5;
        if (maxR <= minR) return minR;
        return static_cast<uint8_t>(minR + ((100u - pct) * (maxR - minR)) / 100u);
    }

    // Stronger signal -> shorter Geiger interval (75..920 ms) and higher pitch (520..1860 Hz).
    static uint32_t beepIntervalMs(int8_t rssi) {
        const uint8_t pct = rssiToPct(rssi);
        return 920u - (static_cast<uint32_t>(pct) * 845u) / 100u;
    }

    static uint16_t beepFreqHz(int8_t rssi) {
        const uint8_t pct = rssiToPct(rssi);
        return static_cast<uint16_t>(520u + (static_cast<uint32_t>(pct) * 1340u) / 100u);
    }

    bool pollBeep(uint32_t nowMs, bool soundEnabled, uint16_t& outFreqHz, uint16_t& outDurMs) {
        if (!soundEnabled || isStale(nowMs)) return false;
        const uint32_t interval = beepIntervalMs(emaRssi_);
        if (lastBeepMs_ != 0 && static_cast<uint32_t>(nowMs - lastBeepMs_) < interval) {
            return false;
        }
        lastBeepMs_ = nowMs;
        outFreqHz = beepFreqHz(emaRssi_);
        outDurMs = rssiToPct(emaRssi_) >= 75 ? 26u : 38u;
        return true;
    }

    void resetBeepTimer() { lastBeepMs_ = 0; }

private:
    void appendHistory(int8_t v) {
        if (histCount_ < kHistoryLen) {
            history_[histCount_++] = v;
        } else {
            memmove(history_, history_ + 1, kHistoryLen - 1);
            history_[kHistoryLen - 1] = v;
        }
    }

    int8_t history_[kHistoryLen]{};
    uint8_t histCount_ = 0;
    bool hasSample_ = false;
    int8_t latestRssi_ = -100;
    int8_t emaRssi_ = -100;
    int8_t peakRssi_ = -100;
    uint32_t lastSampleMs_ = 0;
    uint32_t lastBeepMs_ = 0;
    uint32_t samples_ = 0;
};

} // namespace krax
