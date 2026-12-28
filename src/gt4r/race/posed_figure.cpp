#include "gt4r/race/posed_figure.h"

#include <algorithm>

namespace gt4r::race {

const gt3r::render::GpuModel* PosedFigure::pose(gt3r::render::GpuContext& ctx, const gt3r::render::GpuModel& stored, const FigureSkin& skin,
                                                const mdls::Palette& palette) {
    if (skin_ != &skin) model_.reset(), skin_ = &skin;
    if (model_ && std::equal(palette.begin(), palette.end(), palette_.begin(), palette_.end(),
                             [](const gt3r::render::Mat4& a, const gt3r::render::Mat4& b) { return a.m == b.m; }))
        return model_.get();
    skin.bound_.pose(palette, skin.meshes_);
    ++skin.made_;
    if (!model_) model_ = std::make_unique<gt3r::render::GpuModel>(ctx, stored);
    if (!model_->update_geometry(skin.meshes_)) model_.reset();
    palette_ = palette;
    return model_.get();
}

} // namespace gt4r::race
