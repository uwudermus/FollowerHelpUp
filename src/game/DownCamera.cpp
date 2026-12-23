#include "game/DownCamera.h"

#include "core/DownCamera.h"
#include "game/Addresses.h"
#include "game/Log.h"
#include "game/OwnFall.h"
#include "game/RunMode.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <numbers>

namespace fhu::game
{
namespace
{

// The game's bleedout camera, read in its Update (AE 50716, and the same on
// SE in 49788, 49790 and 49791; 2026-12-21): it
// builds its view only while the rotation it keeps is still the identity --
// on its first frame, or when the camera hits something -- from the heading
// at +0x118 and the pitch at +0x110. Every frame it stands at the pelvis less
// the distance (+0x10C) along the rotation's second column, and asks
// PlayerCamera::CheckCameraCollision whether that spot is clear;
// if not, it builds the view anew on the heading a step round, up to three
// times -- the jump by a wall. So a new heading or pitch takes once that
// rotation is the identity again, and a distance clear before the game asks
// keeps it from turning away. +0xDE is set while its first frame is to come.
constexpr std::size_t kFirstFrameOffset = 0xDE;

// The mouse wheel's two "keys" on the mouse device.
constexpr std::uint32_t kWheelUp = 8;
constexpr std::uint32_t kWheelDown = 9;

// Input of the frames since the camera last looked: the mouse and the wheel
// added up, the stick as it stood. Game thread (the input events and the
// camera both).
std::atomic<std::int32_t> g_mouseX{0};
std::atomic<std::int32_t> g_mouseY{0};
std::atomic<std::int32_t> g_wheel{0};
std::atomic<float> g_stickX{0.0f};
std::atomic<float> g_stickY{0.0f};

// The game's own pitch and distance, as the camera was made with them: its
// Begin (AE 50714) sets neither again, so after a camera of ours they are put
// back at the next one's first frame -- a death, a knockdown, another's
// bleedout keep the game's view. Not after one we left alone: a mod that set
// its own keeps it.
float g_gamePitch = 0.5235988f;
float g_gameZoom = 200.0f;
bool g_changed = false;

// What the player chose while down, kept for their next fall this session
// (the heading is the game's own random one each time).
bool g_chosen = false;
float g_chosenPitch = 0.0f;
float g_wantZoom = 200.0f;
float g_shownZoom = 200.0f; // where it stands now: in from a wall, easing back out

// This camera: the player's choice put into it, the direction checked
// against the game's, what the log said.
bool g_applied = false;
bool g_checked = false;
bool g_turned = false;
bool g_said = false;
std::chrono::steady_clock::time_point g_lastSaid{};

// The game's own question whether the camera may stand there.
using CollisionFn = bool (*)(RE::TESCamera *, RE::NiPoint3 *, bool);
CollisionFn g_collision = nullptr;

// The game's look settings, read as each camera begins: the menu may have
// changed them since.
LookFeel g_feel;

LookFeel ReadFeel()
{
    auto *prefs = RE::INIPrefSettingCollection::GetSingleton();
    const auto read = [prefs](const char *name) { return prefs ? prefs->GetSetting(name) : nullptr; };
    const auto *mouse = read("fMouseHeadingSensitivity:Controls");
    const auto *stick = read("fGamepadHeadingSensitivity:Controls");
    const auto *invert = read("bInvertYValues:Controls");
    return FeelFromGame(mouse ? mouse->GetFloat() : kGameMouseSensitivity,
                        stick ? stick->GetFloat() : kGameStickSensitivity, invert && invert->GetBool());
}

bool BleedoutCameraUp()
{
    const auto *camera = RE::PlayerCamera::GetSingleton();
    return camera && camera->currentState && camera->currentState->id == RE::CameraState::kBleedout;
}

class LookSink final : public RE::BSTEventSink<RE::InputEvent *>
{
  public:
    RE::BSEventNotifyControl ProcessEvent(RE::InputEvent *const *events, RE::BSTEventSource<RE::InputEvent *> *) override
    {
        if (!events || !OwnFallLying() || !BleedoutCameraUp())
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
            else if (const auto *button = event->AsButtonEvent();
                     button && button->GetDevice() == RE::INPUT_DEVICE::kMouse && button->IsDown())
            {
                if (button->GetIDCode() == kWheelUp)
                    ++g_wheel;
                else if (button->GetIDCode() == kWheelDown)
                    --g_wheel;
            }
        return RE::BSEventNotifyControl::kContinue;
    }
};
LookSink g_sink;

float Degrees(float radians)
{
    return radians * 180.0f / std::numbers::pi_v<float>;
}

// The furthest distance up to the one wanted that the game will find clear
// this frame, the view as it stands (found to a few units: no steps).
float ClearFor(RE::BleedoutCameraState *state, float wanted)
{
    if (!g_collision || !state->animatedBone || !state->camera)
        return wanted;
    const RE::NiPoint3 pelvis = state->animatedBone->world.translate;
    const ViewDirection look = DownViewDirection({state->randHeading, state->pitch});
    return ClearZoom(wanted, [&](float zoom) {
        RE::NiPoint3 at{pelvis.x - zoom * look.x, pelvis.y - zoom * look.y, pelvis.z - zoom * look.z};
        return g_collision(state->camera, &at, true);
    });
}

// The camera's own update (slot 3 of its vtable): the input
// put into its heading, pitch and distance first, then the game's own.
struct CameraUpdate
{
    static void Thunk(RE::BleedoutCameraState *state, RE::BSTSmartPointer<RE::TESCameraState> &next)
    {
        bool rebuilt = false;
        const bool lying = state && OwnFallLying();
        if (state)
        {
            auto *firstFrame = reinterpret_cast<std::uint8_t *>(state) + kFirstFrameOffset;
            if (*firstFrame != 0)
            {
                if (g_changed)
                {
                    state->pitch = g_gamePitch;
                    state->zoom = g_gameZoom;
                    g_changed = false;
                }
                g_applied = g_checked = g_turned = g_said = false;
                g_mouseX = g_mouseY = g_wheel = 0;
                g_stickX = g_stickY = 0.0f;
            }
            if (lying && !g_applied)
            {
                g_applied = true;
                g_feel = ReadFeel();
                if (g_chosen)
                {
                    state->pitch = g_chosenPitch;
                    state->rotationMtx = RE::NiMatrix3{}; // the identity: built anew this frame
                    rebuilt = true;
                }
                else
                    g_wantZoom = g_gameZoom;
                g_shownZoom = g_wantZoom;
            }
            if (lying && !g_said)
            {
                g_said = true;
                log::info("camera: the player is down -- the mouse and the right stick turn the camera, the wheel "
                          "brings it nearer or further (heading {:.0f}, pitch {:.0f}, distance {:.0f}; the game's "
                          "look: mouse x{:.2f}, stick x{:.2f}, Y {})",
                          Degrees(std::fmod(state->randHeading, kTwoPi)), Degrees(state->pitch), g_wantZoom,
                          g_feel.mouse, g_feel.stick, g_feel.invertY ? "inverted" : "as is");
            }
            LookInput in;
            in.mouseX = g_mouseX.exchange(0);
            in.mouseY = g_mouseY.exchange(0);
            // Taken once: a stick back at the centre may send nothing more.
            in.stickX = g_stickX.exchange(0.0f);
            in.stickY = g_stickY.exchange(0.0f);
            const int notches = g_wheel.exchange(0);
            if (lying)
            {
                g_changed = true;
                if (in.Any())
                {
                    const ViewAngles view =
                        TurnDownView({state->randHeading, state->pitch}, in, RE::GetSecondsSinceLastFrame(), g_feel);
                    state->randHeading = view.heading;
                    state->pitch = view.pitch;
                    state->rotationMtx = RE::NiMatrix3{};
                    rebuilt = true;
                }
                if (notches != 0)
                    g_wantZoom = ZoomByWheel(g_wantZoom, notches);
                if (in.Any() || notches != 0)
                {
                    g_chosen = true;
                    g_chosenPitch = state->pitch;
                    const auto now = std::chrono::steady_clock::now();
                    if (!g_turned)
                        log::info("camera: turned by the player (heading {:.0f}, pitch {:.0f}, distance {:.0f})",
                                  Degrees(state->randHeading), Degrees(state->pitch), g_wantZoom);
                    if (!g_turned || now - g_lastSaid >= std::chrono::seconds(2))
                    {
                        log::debug("camera: turning by the player (heading {:.0f}, pitch {:.0f}, distance {:.0f})",
                                   Degrees(state->randHeading), Degrees(state->pitch), g_wantZoom);
                        g_turned = true;
                        g_lastSaid = now;
                    }
                }
                g_shownZoom = EaseZoom(g_shownZoom, ClearFor(state, g_wantZoom), RE::GetSecondsSinceLastFrame());
                state->zoom = g_shownZoom;
            }
        }
        original(state, next);
        // Once a fall, the view the game built against ours: the wall check
        // above stands on our reading of it.
        if (lying && rebuilt && !g_checked)
        {
            g_checked = true;
            const ViewDirection ours = DownViewDirection({state->randHeading, state->pitch});
            const auto &m = state->rotationMtx.entry;
            const float off = std::fabs(m[0][1] - ours.x) + std::fabs(m[1][1] - ours.y) + std::fabs(m[2][1] - ours.z);
            if (off < 0.01f)
                log::debug("camera: the game's view direction is the one reckoned here");
            else
                log::warn("camera: the game's view direction ({:.3f}, {:.3f}, {:.3f}) is not the one reckoned here "
                          "({:.3f}, {:.3f}, {:.3f}) -- the check by walls looks the wrong way",
                          m[0][1], m[1][1], m[2][1], ours.x, ours.y, ours.z);
        }
    }
    static inline REL::Relocation<decltype(Thunk)> original;
};

std::atomic<bool> g_installed{false};

} // namespace

bool DownCameraOn() noexcept
{
    return g_installed.load();
}

void InstallDownCamera()
{
    static std::atomic_flag installed;
    if (installed.test_and_set())
        return;
    // Read on 1.7.104, 1.6.1170 and 1.5.97 (the byte at +0xDE, slot 3, the wall check),
    // as the runner is (game/RunMode.h). And no use where our fall never comes.
    if (!ReadHere())
    {
        log::info("camera: left as the game has it: read on Skyrim 1.7.104, 1.6.1170 and 1.5.97 only");
        return;
    }
    if (AnyDeathModPresent())
    {
        log::info("camera: left as the game has it: a death-alternative mod puts the player down, not us");
        return;
    }
    if (auto *camera = RE::PlayerCamera::GetSingleton())
        if (auto *state = camera->cameraStates[RE::CameraState::kBleedout].get())
        {
            g_gamePitch = static_cast<RE::BleedoutCameraState *>(state)->pitch;
            g_gameZoom = static_cast<RE::BleedoutCameraState *>(state)->zoom;
        }
    g_collision = reinterpret_cast<CollisionFn>(addr::kCheckCameraCollision.address());
    REL::Relocation<std::uintptr_t> table{RE::VTABLE_BleedoutCameraState[0]};
    CameraUpdate::original = table.write_vfunc(0x3, CameraUpdate::Thunk);
    g_installed = true;
    if (auto *input = RE::BSInputDeviceManager::GetSingleton())
        input->AddEventSink(&g_sink);
    log::info("camera: while the own fall holds the player down, the mouse and the right stick turn the game's camera "
              "and the wheel moves it (the game's pitch {:.0f}, distance {:.0f})",
              Degrees(g_gamePitch), g_gameZoom);
}

} // namespace fhu::game
