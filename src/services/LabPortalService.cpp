#include "LabPortalService.hpp"
#include "PortalSubmissionStore.hpp"
#include "WifiRawRadio.hpp"
#include <Arduino.h>
#include <DNSServer.h>
#include <WebServer.h>
#include <WiFi.h>
#include <cstdio>
#include <cstring>

namespace krax {

namespace {

constexpr uint16_t kDnsPort = 53;
constexpr uint16_t kHttpPort = 80;
constexpr size_t kMaxBodyBytes = 256;
constexpr const char* kPortalUrl = "http://192.168.4.1";

const char kPortalHtml[] PROGMEM =
    "<!doctype html><html><head><meta charset=utf-8>"
    "<meta name=viewport content='width=device-width,initial-scale=1'>"
    "<title>Wi-Fi sign in</title>"
    "<style>body{font-family:sans-serif;margin:24px;background:#f4f4f7;color:#18181b}"
    "form{max-width:320px;margin:auto;background:#fff;padding:20px;border-radius:12px}"
    "input{width:100%;box-sizing:border-box;padding:10px;margin:6px 0 14px;border:1px solid #ccc;border-radius:8px}"
    "button{width:100%;padding:11px;border:0;border-radius:8px;background:#111;color:#fff;font-size:15px}"
    "h1{font-size:19px;margin:0 0 6px}p{font-size:13px;color:#666}</style></head>"
    "<body><form method=post action=/submit>"
    "<h1>Wi-Fi sign in</h1><p>Network: Krax-Lab-Portal</p>"
    "<label>Network name (SSID)<input name=ssid maxlength=32 required autocomplete=off></label>"
    "<label>Password<input name=pass type=password maxlength=63 autocomplete=off></label>"
    "<button type=submit>Connect</button></form></body></html>";

WebServer* s_server = nullptr;
DNSServer* s_dns = nullptr;
uint32_t* s_hits = nullptr;

bool sameOriginPost() {
    if (!s_server) return false;
    if (s_server->hasHeader("Origin")) {
        const String origin = s_server->header("Origin");
        if (origin.length() > 0 && origin != kPortalUrl && origin != "http://192.168.4.1:80") return false;
    }
    if (s_server->hasHeader("Referer")) {
        const String ref = s_server->header("Referer");
        if (ref.length() > 0 && !ref.startsWith(kPortalUrl)) return false;
    }
    if (s_server->hasHeader("Host")) {
        const String host = s_server->header("Host");
        if (host.length() > 0 && host != "192.168.4.1" && host != "192.168.4.1:80") return false;
    }
    return true;
}

void redirectToPortal() {
    if (!s_server) return;
    s_server->sendHeader("Location", kPortalUrl, true);
    s_server->sendHeader("Cache-Control", "no-store");
    s_server->send(302, "text/plain", "");
}

void handleRoot() {
    if (!s_server) return;
    if (s_hits) ++(*s_hits);
    s_server->sendHeader("Cache-Control", "no-store");
    s_server->send_P(200, "text/html; charset=utf-8", kPortalHtml);
}

void handleProbe() {
    if (!s_server) return;
    if (s_hits) ++(*s_hits);
    redirectToPortal();
}

void handleSubmit() {
    if (!s_server) return;
    if (!sameOriginPost()) {
        s_server->send(403, "text/plain", "Forbidden");
        return;
    }
    if (!s_server->hasHeader("Content-Length")) {
        s_server->send(411, "text/plain", "Length required");
        return;
    }
    const long cl = s_server->header("Content-Length").toInt();
    if (cl < 0 || cl > static_cast<long>(kMaxBodyBytes)) {
        s_server->send(413, "text/plain", "Payload too large");
        return;
    }
    const String ssid = s_server->arg("ssid");
    const String pass = s_server->arg("pass");
    if (ssid.length() == 0 || ssid.length() > 32 || pass.length() > 63 ||
        ssid.length() + pass.length() > 100) {
        s_server->send(400, "text/plain", "Invalid input");
        return;
    }
    if (s_hits) ++(*s_hits);
    if (!PortalSubmissionStore::add(ssid.c_str(), pass.c_str())) {
        s_server->send(503, "text/plain", "Storage busy");
        return;
    }
    s_server->sendHeader("Cache-Control", "no-store");
    s_server->send(200, "text/html; charset=utf-8",
                   "<!doctype html><html><body style='font-family:sans-serif;text-align:center;padding:40px'>"
                   "<h2>Connected</h2><p>You can close this window.</p></body></html>");
}

void handleNotFound() {
    redirectToPortal();
}

} // namespace

bool LabPortalService::start(NetService& net) {
    if (radio_) return false;
    auto* radio = new WifiRawRadio(net);
    if (!radio || !radio->acquire(kChannel, true)) {
        delete radio;
        return false;
    }
    radio_ = radio;
    hits_ = 0;

    const IPAddress apIp(192, 168, 4, 1);
    const IPAddress subnet(255, 255, 255, 0);
    const bool cfgOk = WiFi.softAPConfig(apIp, apIp, subnet);
    const bool apOk = cfgOk && WiFi.softAP(kApSsid, nullptr, kChannel, 0, 4);

    if (!s_dns) s_dns = new DNSServer();
    if (s_dns) {
        s_dns->setErrorReplyCode(DNSReplyCode::NoError);
        s_dns->start(kDnsPort, "*", apIp);
    }
    if (!s_server) s_server = new WebServer(kHttpPort);
    if (s_server) {
        s_server->on("/", HTTP_GET, handleRoot);
        s_server->on("/generate_204", HTTP_GET, handleProbe);
        s_server->on("/gen_204", HTTP_GET, handleProbe);
        s_server->on("/hotspot-detect.html", HTTP_GET, handleProbe);
        s_server->on("/ncsi.txt", HTTP_GET, handleProbe);
        s_server->on("/connecttest.txt", HTTP_GET, handleProbe);
        s_server->on("/canonical.html", HTTP_GET, handleProbe);
        s_server->on("/submit", HTTP_POST, handleSubmit);
        s_server->onNotFound(handleNotFound);
        static const char* kCollectHeaders[] = {"Content-Length", "Origin", "Referer", "Host"};
        s_server->collectHeaders(kCollectHeaders, 4);
        s_server->begin();
    }
    s_hits = &hits_;

    if (!apOk || !s_server || !s_dns) {
        stop();
        return false;
    }
    return true;
}

void LabPortalService::stop() {
    s_hits = nullptr;
    if (s_server) {
        s_server->stop();
        delete s_server;
        s_server = nullptr;
    }
    if (s_dns) {
        s_dns->stop();
        delete s_dns;
        s_dns = nullptr;
    }
    WiFi.softAPdisconnect(false);
    delete radio_;
    radio_ = nullptr;
}

void LabPortalService::poll() {
    if (!radio_) return;
    if (s_dns) s_dns->processNextRequest();
    if (s_server) s_server->handleClient();
}

uint8_t LabPortalService::clients() const {
    if (!radio_) return 0;
    return static_cast<uint8_t>(WiFi.softAPgetStationNum());
}

} // namespace krax
