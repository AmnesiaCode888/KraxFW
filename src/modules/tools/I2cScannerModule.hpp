#pragma once

#include "core/NavModel.hpp"
#include "modules/IModule.hpp"
#include <cstdint>

namespace krax {

// Borderless I2C bus scanner (Internal G8/G9 or Grove G2/G1), 5 visible rows.
class I2cScannerModule final : public IModule {
public:
    void onEnter(AppContext& ctx) override;
    ModuleResult onInput(AppContext& ctx, const KeyEvent& ev) override;
    void onRender(AppContext& ctx, ui::BandPainter& p) override;

    const char* screenTitle() const override { return "I2C"; }
    bool statusContext(const AppContext& ctx, char* out, size_t maxLen, uint16_t& outColor) const override;
    const ui::KeyHint* footerHints(size_t& outCount) const override;

private:
    void runScan(AppContext& ctx);

    static constexpr size_t kMaxFound = 16;
    uint8_t found_[kMaxFound]{};
    size_t foundCount_ = 0;
    bool useGrove_ = false;
    ListWindow list_{};
};

} // namespace krax
