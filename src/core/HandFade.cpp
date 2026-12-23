#include "core/HandFade.h"

#include <algorithm>

namespace fhu
{

void HandFade::Step(float seconds) noexcept
{
    if (!(seconds > 0.0f)) // not a number, too
        return;
    const float step = seconds / kSeconds;
    gone_ = std::clamp(hide_ ? gone_ + step : gone_ - step, 0.0f, 1.0f);
}

float HandFade::Scale() const noexcept
{
    return std::max(1.0f - gone_, kSmall);
}

} // namespace fhu
