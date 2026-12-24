#pragma once

#include "core/WifiModel.hpp"
#include "modules/IModule.hpp"

namespace krax {

// One active module owns the radio. Results belong to the driver only
// during collect(), and are released before the next screen redraw.
class WifiSurvey : public IModule {
public:
    void onEnter(AppContext& ctx) override;
    void onTick(AppContext& ctx, uint32_t now) override;
    void onExit(AppContext& ctx) override;
    int8_t scanRailPhase(uint32_t now) const override;
    bool statusContext(const AppContext& ctx, char* out, size_t len, uint16_t& color) const override;

protected:
    explicit WifiSurvey(bool live = false) : live_(live) {}
    virtual void collect(AppContext& ctx, int n) = 0;
    virtual void missed() {}
    void refresh(AppContext& ctx);
    void resetLive(AppContext& ctx);
    void empty(ui::BandPainter& p, const ui::Theme& t) const;
    const ui::KeyHint* emptyHints(size_t& count) const;
    bool busy_ = false;
    bool failed_ = false;
    uint16_t total_ = 0;

private:
    const bool live_;
    bool ready_ = false;
    bool completed_ = false;
    const char* error_ = nullptr;
    uint32_t started_ = 0;
    uint32_t next_ = 0;
    void finish(AppContext& ctx, int n);
};

namespace wifi {
void formatMac(char (&out)[18], const uint8_t* mac);
void drawMetric(ui::BandPainter& p, const ui::Theme& t, int y, const char* label,
                const char* value, bool highlight = false, bool mono = false);
}
} // namespace krax
