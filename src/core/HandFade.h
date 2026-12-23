#pragma once
// What someone holds in their hands -- a sword, a shield, a bow -- made too
// small to see for the time of a paired animation, and given its size back
// after: how small it is now. Quick, but not in one frame. No Skyrim.

namespace fhu
{

class HandFade
{
  public:
    // From full size to nothing to see, and back.
    static constexpr float kSeconds = 0.15f;
    // Too small to see, not zero: a scale of zero has no way back in the
    // engine's own sums.
    static constexpr float kSmall = 0.001f;

    void Hide(bool hide) noexcept
    {
        hide_ = hide;
    }
    void Step(float seconds) noexcept;

    // Of their own size: 1 is exactly that.
    [[nodiscard]] float Scale() const noexcept;
    // Nothing left to do: full size, and not to be hidden.
    [[nodiscard]] bool Whole() const noexcept
    {
        return !hide_ && gone_ <= 0.0f;
    }

  private:
    bool hide_ = false;
    float gone_ = 0.0f; // 0 full size, 1 as small as it gets
};

} // namespace fhu
