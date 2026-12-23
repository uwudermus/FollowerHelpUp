#include "game/HandLoad.h"

#include "core/HandFade.h"
#include "game/Log.h"
#include "game/State.h"

#include <algorithm>
#include <vector>

namespace fhu::game
{
namespace
{

// Where the engine hangs what is held, right and left: the left is a shield's
// too, a torch's and a second weapon's.
constexpr const char *kHandNodes[] = {"WEAPON", "SHIELD"};

struct Held
{
    RE::NiPointer<RE::NiAVObject> object;
    float own = 1.0f; // its scale before
};
struct Hands
{
    RE::ActorHandle actor;
    RE::FormID id = 0;
    HandFade fade;
    std::vector<Held> held;
};
std::vector<Hands> g_hands;

void Size(const Held &held, float share)
{
    // The scale and not the culled flag: that one the engine sets again every
    // frame as it sees fit, a scale it leaves alone.
    const float scale = share >= 1.0f ? held.own : held.own * share;
    if (!held.object || held.object->local.scale == scale)
        return;
    held.object->local.scale = scale;
    RE::NiUpdateData data{};
    held.object->Update(data);
}

bool InHand(const Held &held)
{
    const auto *parent = held.object ? held.object->parent : nullptr;
    return parent && std::ranges::any_of(kHandNodes, [&](const char *name) { return parent->name == name; });
}

void TakeIn(Hands &hands, RE::Actor *actor)
{
    const auto *state = actor->AsActorState();
    auto *root = actor->Get3D(false);
    if (!root || !state || !state->IsWeaponDrawn())
        return; // put away, a shield's node may be on their back: stays in sight
    for (const char *name : kHandNodes)
    {
        auto *found = root->GetObjectByName(name);
        auto *node = found ? found->AsNode() : nullptr;
        if (!node)
            continue;
        for (const auto &child : node->GetChildren())
        {
            if (!child || std::ranges::any_of(hands.held, [&](const Held &h) { return h.object == child; }))
                continue;
            hands.held.push_back({child, child->local.scale});
            log::debug("hands: {:08X} {}: \"{}\" made small", hands.id, name, child->name.c_str());
        }
    }
}

} // namespace

void EmptyHands(RE::Actor *actor)
{
    if (!actor)
        return;
    auto it = std::ranges::find(g_hands, actor->GetFormID(), &Hands::id);
    if (it == g_hands.end())
    {
        Hands hands;
        hands.actor = actor->GetHandle();
        hands.id = actor->GetFormID();
        it = g_hands.insert(g_hands.end(), std::move(hands));
    }
    it->fade.Hide(true);
}

void FillHands(RE::Actor *actor)
{
    if (!actor)
        return;
    if (const auto it = std::ranges::find(g_hands, actor->GetFormID(), &Hands::id); it != g_hands.end())
        it->fade.Hide(false);
}

void TickHands(float seconds)
{
    if (g_hands.empty())
        return;
    const auto lock = LockState();
    std::erase_if(g_hands, [seconds](Hands &hands) {
        const auto actor = hands.actor.get();
        if (!actor || actor->IsDead() || !actor->Is3DLoaded())
            hands.fade = {};
        hands.fade.Step(seconds);
        const bool whole = hands.fade.Whole();
        if (!whole)
            TakeIn(hands, actor.get());
        // Put away or dropped meanwhile: no longer in the hand, seen again.
        std::erase_if(hands.held, [](const Held &held) {
            if (InHand(held))
                return false;
            Size(held, 1.0f);
            return true;
        });
        for (const Held &held : hands.held)
            Size(held, hands.fade.Scale());
        if (whole && !hands.held.empty())
            log::debug("hands: {:08X}: {} thing(s) their own size again", hands.id, hands.held.size());
        return whole;
    });
}

void FillAllHands()
{
    for (const Hands &hands : g_hands)
        for (const Held &held : hands.held)
            Size(held, 1.0f);
    g_hands.clear();
}

} // namespace fhu::game
