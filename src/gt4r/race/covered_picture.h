#pragma once

// The race's 3D picture while a display covers all of it (B-spec's Race Monitor): not drawn, unless a later picture is made
// from it.

namespace gt4r::race {

class CoveredPicture {
public:
    // The next picture; whether to draw it. `covered`: nothing of it is seen; `needed`: the pictures after it are made from it
    // (a cut's dissolve near, a pass with a history); `freezes`: it freezes the last picture for a dissolve.
    bool next(bool covered, bool needed, bool freezes) {
        if (freezes) frozen_ = drawn_;
        return drawn_ = !covered || needed || freezes;
    }
    // Whether the last picture was drawn.
    bool drawn() const { return drawn_; }
    // Whether the dissolve has the picture before its cut. Without it (that picture was not drawn) the cut is shown at once.
    bool frozen() const { return frozen_; }

private:
    bool drawn_ = true, frozen_ = true;
};

} // namespace gt4r::race
