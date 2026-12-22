// The full Spec II acknowledgment appears once per profile.

#include "gt4r/app/app.h"
#include "gt4r/app/page.h"

#include "app/ui.h"

#include <memory>
#include <string>

namespace gt4r {

namespace {

constexpr char kAgreed[] = "agreed";
constexpr const char* kNotice[] = {
    "Gran Turismo 4 Spec II was originally created by TheAdmiester and the Spec II Mod contributors.",
    "Spec II in GT4 Revisited is an independent implementation of the game, not an emulator. "
    "It runs an adaptation of the original mod, not the original code on the disc.",
    "If you encounter a bug while playing Spec II in GT4 Revisited, please report it to matt-pulsipher/GT4-Revisited on GitHub. "
    "Please do not send these reports to TheAdmiester or the Spec II maintainers.",
    "Your Spec II saves, replays and photos are kept separate from your other GT4 games.",
};

class SpecIINotice : public Screen {
public:
    bool menu_input_any_device() const override { return true; }

    void update(App& app, double) override {
        if (!shown_) return; // The input that selected the disc must not also agree.
        bool agree = app.menu().pressed(PadButton::Cross);
        for (const RowPointer::Hit& h : mouse_.read(app)) agree = agree || h.click;
        if (!agree) return;
        app.config().set("game", "spec_ii_notice", kAgreed);
        app.save_config();
        app.pop();
    }

    void render(App&, Ui& ui) override {
        const auto& safe = ui.safe();
        const float x = safe.x + 32;
        float y = safe.y + 44;
        ui.text_big(x, y, "Gran Turismo 4 Spec II", 2, gt3r::colors::kAccent);
        y += 32;
        for (const char* paragraph : kNotice) {
            for (const std::string& line : Ui::wrap(paragraph, safe.w - 64)) {
                ui.text(x, y, line);
                y += 16;
            }
            y += 10;
        }
        const gt3r::UiRect button{x, y + 8, 120, 28};
        ui.button(button, "I agree", true, false, true);
        mouse_.begin();
        mouse_.place(0, 0, button);
        ui.footer("{Cross}: I agree");
        shown_ = true;
    }

private:
    bool shown_ = false;
    RowPointer mouse_;
};

} // namespace

// Over the first screen of Spec II, once (scripted runs: GT4R_DISC_NOTICE=1 alone).
void App::show_disc_notice() {
    const char* asked = SDL_getenv("GT4R_DISC_NOTICE");
    if (scripted_ && !(asked && *asked == '1')) return;
    if (!disc_ || disc_->info().mod != DiscMod::SpecII) return;
    // Earlier builds recorded "seen" for an informational page without this acknowledgment.
    if (config_.get("game", "spec_ii_notice") != kAgreed) push(std::make_unique<SpecIINotice>());
}

} // namespace gt4r
