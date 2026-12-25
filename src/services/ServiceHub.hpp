#pragma once

#include "BleSpoofService.hpp"
#include "NetService.hpp"
#include "PowerService.hpp"
#include "SettingsService.hpp"
#include "WifiSpoofService.hpp"
#include "WifiDeauthService.hpp"
#include "WifiProbeService.hpp"
#include "LabPortalService.hpp"
#include "core/Config.hpp"
#include "hal/Hal.hpp"

namespace krax {

// Unified service hub accessible from every screen via host.services() or ctx.services.
struct ServiceHub {
    Hal& hal;
    AppConfig& config;
    SettingsService settings;
    PowerService power;
    NetService net;
    WifiSpoofService wifiSpoof;
    WifiDeauthService deauth;
    WifiProbeService probe;
    LabPortalService labPortal;
    BleSpoofService bleSpoof;

    ServiceHub(Hal& h, AppConfig& cfg)
        : hal(h), config(cfg), settings(h, cfg), power(h) {}
};

} // namespace krax
