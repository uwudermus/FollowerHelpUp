#include "game/HelpKey.h"

#include "core/Keys.h"
#include "game/Log.h"

#include <SKSEMenuFramework.h>

#include <atomic>

namespace fhu::game
{
namespace
{

std::atomic<int> g_key{0};
std::atomic<int> g_button{0};
std::atomic<bool> g_gamepadLast{false};
std::atomic<bool> g_wanted{false};
std::atomic<bool> g_pressed{false};
// Our press is still held down: kept from the game until it is let go.
std::atomic<bool> g_swallow{false};
// Our key is down now, wanted or not.
std::atomic<bool> g_held{false};

// A press in a menu, the console or a conversation is not for us.
bool InMenu()
{
    auto *ui = RE::UI::GetSingleton();
    return !ui || ui->GameIsPaused() || ui->IsMenuOpen(RE::Console::MENU_NAME) ||
           ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME) || SKSEMenuFramework::IsAnyBlockingWindowOpened();
}

// One input event looked at; true when the game is not to have it.
bool Look(RE::InputEvent *event)
{
    const auto *button = event ? event->AsButtonEvent() : nullptr;
    if (!button)
        return false;
    const auto device = button->GetDevice();
    const bool gamepad = device == RE::INPUT_DEVICE::kGamepad;
    if (button->IsDown())
        g_gamepadLast = gamepad;
    const int ours = gamepad ? g_button.load() : device == RE::INPUT_DEVICE::kKeyboard ? g_key.load() : 0;
    if (ours == 0 || static_cast<int>(button->GetIDCode()) != ours)
        return false;
    g_held = !button->IsUp() && !InMenu();
    if (button->IsUp())
    {
        g_swallow = false;
        return false;
    }
    // Held from before it was wanted counts too: the player may hold it
    // while walking up.
    if ((button->IsDown() || button->IsHeld()) && g_wanted.load() && !InMenu())
    {
        g_pressed = true;
        g_swallow = true;
    }
    return g_swallow.load();
}

// The framework asks before the game's own listeners hear of it, one event at
// a time: true takes the event out (its InputEventHandler, read 2026-12-19).
bool __stdcall Before(RE::InputEvent *event)
{
    return Look(event);
}

// The game's own input events, should the framework's not come.
class InputSink final : public RE::BSTEventSink<RE::InputEvent *>
{
  public:
    RE::BSEventNotifyControl ProcessEvent(RE::InputEvent *const *events, RE::BSTEventSource<RE::InputEvent *> *) override
    {
        for (auto *event = events ? *events : nullptr; event; event = event->next)
            (void)Look(event);
        return RE::BSEventNotifyControl::kContinue;
    }
};
InputSink g_sink;

} // namespace

void InstallHelpKey()
{
    // No ring, no key, and no animation for the player to ask for
    // (game/HelpUp.cpp, WaitsForPair).
    if (!SKSEMenuFramework::IsInstalled())
        return;
    if (auto *input = RE::BSInputDeviceManager::GetSingleton())
        input->AddEventSink(&g_sink);
    // Kept for the life of the process.
    static const auto *before = SKSEMenuFramework::AddInputEvent(Before);
    log::info("key: listened for{}", before ? ", and kept from the game while a full ring asks for it" : "");
}

void SetHelpKeys(int key, int button)
{
    const bool changed = g_key.exchange(key) != key;
    if (g_button.exchange(button) != button || changed)
        log::info("key: {} or the gamepad's {} helps up once the ring is full", KeyName(key), ButtonName(button));
}

std::string_view HelpKeyLabel()
{
    const int key = g_key.load();
    const int button = g_button.load();
    if (button != 0 && (g_gamepadLast.load() || key == 0))
        return ButtonName(button);
    return key != 0 ? KeyName(key) : std::string_view{};
}

void WantHelpKey(bool wanted)
{
    // A press from before it counted is none.
    if (!g_wanted.exchange(wanted) || !wanted)
        g_pressed = false;
}

bool HelpKeyHeld()
{
    return g_held.load() && g_wanted.load();
}

bool TakeHelpKeyPress()
{
    return g_pressed.exchange(false);
}

} // namespace fhu::game
