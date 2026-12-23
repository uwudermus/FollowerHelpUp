#include "game/Glow.h"

#include "game/Log.h"
#include "game/OwnIds.h"
#include "game/Party.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <vector>

namespace fhu::game
{
namespace
{

// The gold of a help up: put on for this long, and normally let fade long
// before -- the length is only there so that one lost track of ends itself.
// Past the longest hold the menu allows (10 s): it was 8 until 2026-12-21,
// and with a hold over about 7.4 s the gold went out before the ring was full.
constexpr float kHoldSeconds = 12.0f;
// How long the gold takes to come on and to fade.
constexpr float kHoldFadeIn = 0.4f;
constexpr float kHoldFadeOut = 0.6f;

constexpr unsigned int kGhostRed = 0x000FE68C; // GhostRedFXShader

// The gold of a help up, chosen in play (glow-test-7): the shader copied with
// our own texture, its colour and alpha half as strong again.
constexpr GlowShader kLifting{"Gold, brighter", kGhostRed, {.bright = 1.6f}};

std::atomic<bool> g_on{true};

// Red made gold: the red stays, green follows it at three quarters, blue is
// what green was.
RE::Color MadeGold(const RE::Color &c)
{
    RE::Color out = c;
    out.green = static_cast<std::uint8_t>(c.red * 3 / 4);
    out.blue = c.green;
    return out;
}

// The copies, one for each shader listed, made the first time each is
// wanted, on the game thread, and kept until the game is closed. Never in a
// save (ForgetGlowsBeforeSave), and on ids of our own, not the loaded
// save's (game/OwnIds.h).
struct Made
{
    const GlowShader *glow = nullptr;
    RE::TESEffectShader *shader = nullptr;
    RE::TESEffectShader *from = nullptr;
};
std::vector<Made> g_made;

// Whether `shader` is one of our golds, whichever is chosen now.
bool IsOurGold(const RE::TESEffectShader *shader)
{
    return shader && std::ranges::any_of(g_made, [shader](const Made &m) { return m.shader == shader; });
}

// Whose gold was let go, and when, by the mod's own clock: a
// moment later any of it still on is ended, and said -- in case the cut
// lifetime is not obeyed.
struct LetGo
{
    RE::ActorHandle actor;
    double at = 0.0;
};
std::vector<LetGo> g_letGo;
constexpr double kLetGoCheck = 2.0;

RE::Color FromRgb(unsigned int rgb)
{
    RE::Color c;
    c.red = static_cast<std::uint8_t>(rgb >> 16);
    c.green = static_cast<std::uint8_t>(rgb >> 8);
    c.blue = static_cast<std::uint8_t>(rgb);
    c.alpha = 255;
    return c;
}

// A quarter of the way to white.
RE::Color Lighter(RE::Color c)
{
    for (std::uint8_t *v : {&c.red, &c.green, &c.blue})
        *v = static_cast<std::uint8_t>(*v + (255 - *v) / 4);
    return c;
}

// What a copied shader starts from, said once, so that a glow that looks
// like another says why.
void SayShaderData(const RE::TESEffectShader *from)
{
    const auto &d = from->data;
    const auto rgb = [](const RE::Color &c) { return fmt::format("{:02X}{:02X}{:02X}", c.red, c.green, c.blue); };
    log::info("glow: {:08X} as it is: fill {} keys {}/{}/{} scale {:.2f}/{:.2f}/{:.2f} alpha full {:.2f} kept {:.2f} "
              "pulse {:.2f} at {:.2f}; edge {} alpha full {:.2f} kept {:.2f} falloff {:.2f}; colour scale {:.2f}; "
              "flags {:08X}",
              from->GetFormID(), from->fillTexture.textureName.c_str(), rgb(d.fillTextureEffectColorKey1),
              rgb(d.fillTextureEffectColorKey2), rgb(d.fillTextureEffectColorKey3),
              d.fillTextureEffectColorKeyScaleTimeColorKey1Scale, d.fillTextureEffectColorKeyScaleTimeColorKey2Scale,
              d.fillTextureEffectColorKeyScaleTimeColorKey3Scale, d.fillTextureEffectFullAlphaRatio,
              d.fillTextureEffectPersistentAlphaRatio, d.fillTextureEffectAlphaPulseAmplitude,
              d.fillTextureEffectAlphaPulseFrequency, rgb(d.edgeEffectColor), d.edgeEffectFullAlphaRatio,
              d.edgeEffectPersistentAlphaRatio, d.edgeEffectFallOff, d.colorScale,
              static_cast<std::uint32_t>(d.flags.underlying()));
}

RE::TESEffectShader *MakeCopy(RE::TESEffectShader *from, const GlowShader &glow)
{
    const GoldLook &look = glow.look;
    auto *factory = RE::IFormFactory::GetConcreteFormFactoryByType<RE::TESEffectShader>();
    auto *made = factory ? factory->Create() : nullptr;
    if (!made)
        return nullptr;
    // Off the id the engine gave it, one of the loaded save's own. Not
    // moved: it glows all the same, where it is, as it did until 0.3.0.
    static IdRange ids{kFirstShaderId, kLastShaderId};
    if (const RE::FormID given = made->GetFormID(); !GiveOurId(made, ids))
        log::warn("glow: the copy for {} took no id of our own (given {:08X}, now {:08X}) -- left where it is",
                  glow.name, given, made->GetFormID());
    made->data = from->data;
    auto &d = made->data;
    for (RE::Color *c : {&d.fillTextureEffectColorKey1, &d.fillTextureEffectColorKey2, &d.fillTextureEffectColorKey3,
                         &d.colorKey1, &d.colorKey2, &d.colorKey3})
        *c = look.rgb != 0 ? FromRgb(look.rgb) : MadeGold(*c);
    for (RE::Color *c : {&d.edgeEffectColor, &d.edgeColor})
        *c = look.edgeRgb != 0 ? Lighter(FromRgb(look.edgeRgb))
             : look.rgb != 0   ? Lighter(FromRgb(look.rgb))
                               : MadeGold(*c);
    made->fillTexture.textureName = look.texture ? look.texture : "FollowerHelpUp\\GlowGold.dds";
    // Stronger or fainter: the colour and how opaque it is, together.
    for (float *v : {&d.fillTextureEffectColorKeyScaleTimeColorKey1Scale,
                     &d.fillTextureEffectColorKeyScaleTimeColorKey2Scale,
                     &d.fillTextureEffectColorKeyScaleTimeColorKey3Scale, &d.fillTextureEffectFullAlphaRatio,
                     &d.fillTextureEffectPersistentAlphaRatio, &d.colorScale})
        *v *= look.bright;
    for (float *v : {&d.edgeEffectFullAlphaRatio, &d.edgeEffectPersistentAlphaRatio})
        *v *= look.bright * look.rim;
    if (look.pulse > 0.0f)
    {
        d.fillTextureEffectAlphaPulseAmplitude = look.pulse;
        d.fillTextureEffectAlphaPulseFrequency = look.pulseHz;
        d.edgeEffectAlphaPulseAmplitude = look.pulse;
        d.edgeEffectAlphaPulseFrequency = look.pulseHz;
    }
    // The gold comes on and fades softly: it stays on for as long as a help
    // up holds, and is let go by a knock.
    d.fillTextureEffectAlphaFadeInTime = kHoldFadeIn;
    d.edgeEffectAlphaFadeInTime = kHoldFadeIn;
    d.fillTextureEffectAlphaFadeOutTime = kHoldFadeOut;
    d.edgeEffectAlphaFadeOutTime = kHoldFadeOut;
    made->particleShaderTexture.textureName = from->particleShaderTexture.textureName;
    made->holesTexture.textureName = from->holesTexture.textureName;
    made->membranePaletteTexture.textureName = from->membranePaletteTexture.textureName;
    made->particlePaletteTexture.textureName = from->particlePaletteTexture.textureName;
    return made;
}

RE::TESEffectShader *ShaderFor(const GlowShader &glow)
{
    auto *from = RE::TESForm::LookupByID<RE::TESEffectShader>(glow.formId);
    if (!from)
        return nullptr;
    auto known = std::ranges::find(g_made, &glow, &Made::glow);
    if (known != g_made.end())
        return known->shader;
    if (g_made.empty())
        SayShaderData(from);
    Made &made = g_made.emplace_back(Made{&glow, MakeCopy(from, glow), from});
    {
        log::info("glow: made {} from {:08X}: {}", glow.name, glow.formId,
                  made.shader ? fmt::format("form id {:08X}, texture {}", made.shader->GetFormID(),
                                            made.shader->fillTexture.textureName.c_str())
                              : std::string{"FAILED"});
    }
    return made.shader;
}

} // namespace

bool GlowOn()
{
    return g_on.load();
}

void SetGlowOn(bool on)
{
    g_on.store(on);
}

// Every gold of ours on `actor`, found among the game's shader effects: the
// game's own call does not hand back the effect it starts (in 1.6.1170 it
// gave back 1, and keeping that as one crashed the game, 2026-12-13).
template <class F>
void ForEachGoldOn(RE::Actor *actor, F &&each)
{
    auto *lists = RE::ProcessLists::GetSingleton();
    if (!lists || !actor)
        return;
    lists->ForEachShaderEffect([&](RE::ShaderReferenceEffect *effect) {
        if (effect && IsOurGold(effect->effectData) && effect->target.get().get() == actor)
            each(*effect);
        return RE::BSContainer::ForEachResult::kContinue;
    });
}

// On, and not yet let fade.
bool Lasting(const RE::ShaderReferenceEffect &effect)
{
    return !effect.finished && effect.lifetime - effect.age > kHoldFadeOut;
}

void KeepHoldGlow(HoldGlow &glow, RE::Actor *actor, bool on, double now)
{
    if (!on || !g_on.load() || !actor || !actor->Is3DLoaded())
    {
        // Let fade: what is left of it is cut to the fade, which the shader
        // plays out to its end.
        // Nothing is said from inside the walk: the game's lock on its
        // effects is held all through it (a spinlock), and a line in the
        // log is a write to the disk.
        int cut = 0;
        float cutAge = 0.0f;
        float cutLifetime = 0.0f;
        ForEachGoldOn(actor, [&](RE::ShaderReferenceEffect &effect) {
            if (!Lasting(effect))
                return;
            if (cut == 0)
            {
                cutAge = effect.age;
                cutLifetime = effect.lifetime;
            }
            effect.lifetime = effect.age + kHoldFadeOut;
            ++cut;
        });
        if (cut != 0)
            log::info("glow: gold on {} let go at age {:.2f} s (lifetime {:.2f} -> {:.2f}){}", NameAndId(actor), cutAge,
                      cutLifetime, cutAge + kHoldFadeOut, cut > 1 ? fmt::format(", and {} more", cut - 1) : "");
        if (glow.startedAt >= 0.0 && cut == 0 && actor)
            // Harmless: gone by its own end, or cut a moment ago by another
            // attempt for the same fallen. Not for a player's eyes.
            log::debug("glow: gold on {} to let go, and none of it found among the game's effects", NameAndId(actor));
        if (cut != 0 && actor)
            g_letGo.push_back({actor->GetHandle(), now});
        glow.startedAt = -1.0;
        return;
    }
    if (glow.lost)
        return;
    int lasting = 0;
    ForEachGoldOn(actor, [&](RE::ShaderReferenceEffect &effect) { lasting += Lasting(effect) ? 1 : 0; });
    if (lasting > 1)
        log::warn("glow: {} golds on {} at once", lasting, NameAndId(actor));
    if (lasting != 0)
        glow.seen = true;
    // Started a moment ago and not seen yet: it may still be on its way.
    if (lasting != 0 || (glow.startedAt >= 0.0 && now - glow.startedAt < 1.0))
        return;
    // Started over a second ago and never found: the lookup does not work.
    // No more for this help up -- each would stack on the last, for its whole length.
    if (glow.startedAt >= 0.0 && !glow.seen)
    {
        log::warn("glow: gold put on {} is not found among the game's effects -- no more gold for this help up",
                  NameAndId(actor));
        glow.lost = true;
        return;
    }
    auto *shader = ShaderFor(kLifting);
    if (!shader)
        return;
    actor->ApplyEffectShader(shader, kHoldSeconds);
    int found = 0;
    ForEachGoldOn(actor, [&](RE::ShaderReferenceEffect &effect) { found += Lasting(effect) ? 1 : 0; });
    log::info("glow: gold on {}{} ({}); found among the game's effects: {}", NameAndId(actor),
              glow.startedAt >= 0.0 ? " again (the last one ended)" : "", kLifting.name, found);
    glow.startedAt = now;
    glow.seen = found != 0;
}

void TickGlows(double now)
{
    std::erase_if(g_letGo, [now](const LetGo &l) {
        if (now - l.at < kLetGoCheck)
            return false;
        const auto actor = l.actor.get();
        int stuck = 0;
        ForEachGoldOn(actor.get(), [&](RE::ShaderReferenceEffect &effect) {
            // Past its cut lifetime and not ended. Not one put on since, and
            // not one let go a moment ago that is still fading (seen
            // 2026-12-13: the gold of a help up paused and taken up again
            // was ended in the middle of its fade).
            if (!effect.finished && effect.age > effect.lifetime + 0.25f)
            {
                effect.finished = true;
                ++stuck;
            }
        });
        if (stuck != 0)
            log::warn("glow: {} gold(s) on {} still on {:.1f} s after let go -- the cut lifetime is not obeyed; ended",
                      stuck, actor ? NameAndId(actor.get()) : std::string{"?"}, now - l.at);
        else
            log::info("glow: gold on {} let go {:.1f} s ago is gone", actor ? NameAndId(actor.get()) : std::string{"?"},
                      now - l.at);
        return true;
    });
}

void ForgetGlowsBeforeSave()
{
    auto *lists = RE::ProcessLists::GetSingleton();
    if (!lists)
        return;
    int ended = 0;
    lists->ForEachShaderEffect([&](RE::ShaderReferenceEffect *effect) {
        for (const Made &made : g_made)
            if (effect && made.shader && effect->effectData == made.shader)
            {
                effect->effectData = made.from;
                effect->finished = true;
                ++ended;
            }
        return RE::BSContainer::ForEachResult::kContinue;
    });
    if (ended != 0)
        log::info("glow: {} glow(s) of ours ended before the save", ended);
}

} // namespace fhu::game
