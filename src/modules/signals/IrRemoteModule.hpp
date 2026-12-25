#pragma once

#include "core/NavModel.hpp"
#include "hal/IrTx.hpp"
#include "modules/IModule.hpp"

namespace krax {

class IrRemoteModule final : public IModule {
public:
    enum class Tool : uint8_t { Legacy, Sweep, Tv, Led, Custom };
    explicit IrRemoteModule(Tool tool = Tool::Legacy) : tool_(tool) {}
    void onEnter(AppContext& ctx) override;
    void onTick(AppContext& ctx, uint32_t now) override;
    ModuleResult onInput(AppContext& ctx, const KeyEvent& ev) override;
    void onRender(AppContext& ctx, ui::BandPainter& p) override;
    void onExit(AppContext& ctx) override;

    const char* screenTitle() const override;
    bool statusContext(const AppContext& ctx, char* out, size_t maxLen, uint16_t& outColor) const override;
    const ui::KeyHint* footerHints(size_t& outCount) const override;

private:
    const ir::Profile& profile() const;
    bool isTvDeck() const { return tool_ == Tool::Tv || tool_ == Tool::Legacy; }
    bool isAllMode() const { return isTvDeck() && allBrands_; }
    void moveTv(int dx, int dy);
    void triggerTvSlot(AppContext& ctx, uint8_t slot);
    void renderTv(ui::BandPainter& p, const ui::Theme& t) const;
    void renderSweep(ui::BandPainter& p, const ui::Theme& t) const;
    void edit(const KeyEvent& e);
    Tool tool_;
    IrTx tx_;
    ir::Sweep sweep_;
    ir::Burst burst_;
    ir::DeviceBurst devBurst_;
    ir::DeviceKind kind_ = ir::DeviceKind::Tv;
    GridNav grid_{4, 8, 0};
    bool allBrands_ = true;
    bool boost_ = true;
    uint8_t brand_ = 0;
    ir::Code custom_ = ir::kTv[0].key(6);
    uint8_t field_ = 0;
    bool failed_ = false;
};

} // namespace krax
