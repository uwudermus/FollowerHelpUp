#include "game/PairCamera.h"

#include "core/DownCamera.h"
#include "game/DownCamera.h"
#include "game/Log.h"

#include <atomic>
#include <cmath>
#include <cstdint>
#include <numbers>

namespace fhu::game
{
namespace
{

bool g_installed = false;

// A pair of the player's plays: the look is gathered. Set on the game thread,
// read where the input is told.
std::atomic<bool> g_on{false};
std::atomic<std::int32_t> g_mouseX{0};
std::atomic<std::int32_t> g_mouseY{0};
std::atomic<float> g_stickX{0.0f};
std::atomic<float> g_stickY{0.0f};

// This pair, for the log: what was turned, and whether the game kept it.
GameLook g_look;
float g_turned = 0.0f;
int g_undone = 0;
int g_locked = 0;
int g_theirs = 0; // frames the game turned it by itself again
float g_left = 0.0f; // the free turn as we left it
bool g_wrote = false;

float Degrees(float radians)
{
    return radians * 180.0f / std::numbers::pi_v<float>;
}

// The game's settings, as they are now: the player may have changed them.
GameLook ReadGameLook()
{
    GameLook look;
    auto *prefs = RE::INIPrefSettingCollection::GetSingleton();
    auto *ini = RE::INISettingCollection::GetSingleton();
    const auto read = [prefs, ini](const char *name, float &into) {
        const auto *setting = prefs ? prefs->GetSetting(name) : nullptr;
        if (!setting && ini)
            setting = ini->GetSetting(name);
        if (setting && std::isfinite(setting->GetFloat()) && setting->GetFloat() > 0.0f)
            into = setting->GetFloat();
    };
    read("fMouseHeadingSensitivity:Controls", look.mouse);
    read("fMouseHeadingXScale:Controls", look.mouseX);
    read("fMouseHeadingYScale:Controls", look.mouseY);
    read("fGamepadHeadingSensitivity:Controls", look.stick);
    read("fGamepadHeadingXScale:Controls", look.stickX);
    read("fGamepadHeadingYScale:Controls", look.stickY);
    read("fFreeRotationSpeed:Camera", look.free);
    read("fLookingSpeed:Camera", look.looking);
    const auto *invert = prefs ? prefs->GetSetting("bInvertYValues:Controls") : nullptr;
    look.invertY = invert && invert->GetBool();
    return look;
}

class LookSink final : public RE::BSTEventSink<RE::InputEvent *>
{
  public:
    RE::BSEventNotifyControl ProcessEvent(RE::InputEvent *const *events, RE::BSTEventSource<RE::InputEvent *> *) override
    {
        if (!events || !g_on.load())
            return RE::BSEventNotifyControl::kContinue;
        if (auto *ui = RE::UI::GetSingleton(); ui && ui->GameIsPaused())
            return RE::BSEventNotifyControl::kContinue;
        for (auto *event = *events; event; event = event->next)
            if (const auto *mouse = event->AsMouseMoveEvent())
            {
                g_mouseX += mouse->mouseInputX;
                g_mouseY += mouse->mouseInputY;
            }
            else if (const auto *stick = event->AsThumbstickEvent(); stick && stick->IsRight())
            {
                g_stickX = stick->xValue;
                g_stickY = stick->yValue;
            }
        return RE::BSEventNotifyControl::kContinue;
    }
};
LookSink g_sink;

RE::ThirdPersonState *ThirdPerson()
{
    auto *camera = RE::PlayerCamera::GetSingleton();
    auto *state = camera ? camera->currentState.get() : nullptr;
    return state && state->id == RE::CameraState::kThirdPerson ? static_cast<RE::ThirdPersonState *>(state) : nullptr;
}

} // namespace

void InstallPairCamera()
{
    if (g_installed)
        return;
    if (REL::Module::IsVR())
        return;
    if (REX::W32::GetModuleHandleW(L"TrueDirectionalMovement.dll"))
    {
        log::info("pair camera: left to True Directional Movement");
        return;
    }
    auto *input = RE::BSInputDeviceManager::GetSingleton();
    if (!input)
        return;
    input->AddEventSink(&g_sink);
    g_installed = true;
    log::info("pair camera: the mouse and the right stick turn the camera while the player is in a help up's animation");
}

void TurnPairCamera(float seconds)
{
    if (!g_installed)
        return;
    if (!g_on.load())
    {
        g_mouseX = g_mouseY = 0;
        g_stickX = g_stickY = 0.0f;
        g_look = ReadGameLook();
        g_turned = 0.0f;
        g_undone = g_locked = g_theirs = 0;
        g_wrote = false;
        g_on = true;
        return;
    }
    LookInput in;
    in.mouseX = g_mouseX.exchange(0);
    in.mouseY = g_mouseY.exchange(0);
    // Taken once: a stick back at the centre may send nothing more.
    in.stickX = g_stickX.exchange(0.0f);
    in.stickY = g_stickY.exchange(0.0f);
    auto *state = ThirdPerson();
    if (!state)
        return;
    // Let go, the player has their controls back some 0.4 s before the pair is
    // over: the game turns this same camera by itself then, and ours on top
    // made it twice as fast (seen in the log, 2026-12-22).
    if (const auto *controls = RE::PlayerControls::GetSingleton();
        controls && (controls->data.lookInputVec.x != 0.0f || controls->data.lookInputVec.y != 0.0f))
    {
        ++g_theirs;
        g_wrote = false;
        return;
    }
    if (g_wrote && std::abs(state->freeRotation.x - g_left) > 0.01f)
        ++g_undone;
    g_wrote = false;
    if (!in.Any())
        return;
    if (!state->freeRotationEnabled)
    {
        ++g_locked;
        return;
    }
    // The free turn: to the right up, and up (the view's pitch is the player's
    // less it).
    const ViewAngles turn = GameLookTurn(in, seconds, g_look);
    state->freeRotation.x = std::remainder(state->freeRotation.x + turn.heading, kTwoPi);
    state->freeRotation.y -= turn.pitch;
    // The game's own limits up and down, and its zoom by the pitch: its answer
    // to a look that moved nothing.
    state->HandleLookInput(RE::NiPoint2{0.0f, 0.0f});
    g_turned += std::abs(turn.heading);
    g_left = state->freeRotation.x;
    g_wrote = true;
}

void EndPairCamera()
{
    if (!g_on.exchange(false))
        return;
    const auto *state = ThirdPerson();
    log::info("pair camera: turned {:.0f} deg in all by the player; {:.0f} off the body's heading at the end; undone by "
              "another {} frame(s), locked {} frame(s), turned by the game itself {} frame(s)",
              Degrees(g_turned), state ? Degrees(state->freeRotation.x) : 0.0f, g_undone, g_locked, g_theirs);
}

} // namespace fhu::game
