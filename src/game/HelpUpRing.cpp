// Our own code, first written in our fork of Follower Tactics (branch overhead-probe, commit 3c461da).
#include "game/HelpUpRing.h"

#include "core/RingFire.h"

#include <chrono>
#include "core/RingLook.h"

#include "game/Log.h"

#include <SKSEMenuFramework.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <mutex>
#include <numbers>
#include <string>

namespace fhu::game
{
namespace
{

namespace Im = ImGuiMCP;
namespace Draw = ImGuiMCP::ImDrawListManager;

// One ring: over whom, and how full. There is one for a fallen however many
// are helping them: the time stood by them is the fallen's (game/HelpUp.cpp),
// and until 2026-12-13 each helper had a ring of their own, so two going to
// the player drew two. `at` is a point in the
// world over where the fallen is, and `x`, `y` where that point is on the
// screen, both set on the game thread: the camera and the point are read in
// the player's own update, each frame, as one consistent pair, and the
// callback, which may run on another thread, only draws at `x`, `y`. Until
// 2026-12-07 the callback projected the point itself from a camera read
// outside the game's frame, and the ring blinked whenever anything moved.
// It is anchored to the ground under them, not to a bone: the head
// of one bleeding out sways with the animation, and a ring that followed it
// from tick to tick jumped and flickered (seen in play 2026-12-07).
struct Ring
{
    std::uint32_t targetId{0};
    RE::ActorHandle target;
    RE::NiPoint3 at;
    // Where `at` is on the screen, 0 to 1 from the top left, and whether it
    // is on it at all; the game thread's, each frame (ProjectRings).
    float x{0.0f};
    float y{0.0f};
    bool onScreen{false};
    // What the tick told last: the fill, how fast it grows by itself until
    // the next telling, and how long ago that was (the callback's count).
    float progress{0.0f};
    float rate{0.0f};
    float since{0.0f};
    // The callback's own: the fill as drawn, and how long shown.
    float drawn{0.0f};
    float age{0.0f};
    // The fallen stood: the ring closes, stays whole for a moment and goes,
    // counted in `leaving`. Until 2026-12-11 it was taken away the instant
    // they stood, while still drawn at the three quarters it was told half a
    // second before, and a raise looked like one that had not finished.
    bool finishing{false};
    float leaving{0.0f};
    // The ring fades out for the key or the animation, once drawn full, and
    // how much of it is left to see.
    bool makesWay{false};
    float seen{1.0f};
    // The key in its place, how much of it is to see and how bright it is
    // drawn now, 0 to 1.
    RingKey key{RingKey::None};
    std::string_view keyName;
    float keySeen{0.0f};
    float keyLit{0.0f};
    // The ring of a fall (DressHelpUpRing).
    bool red{false};
    bool attended{false};
    bool waits{true};
    float left{0.0f};
    float whole{0.0f};
    float lit{0.0f}; // `attended`, eased
    // Seen by the player: on the screen and in their line of sight (the game
    // thread's). One of a fall not seen goes to the corner (the menu's).
    bool inSight{false};
    int sightIn{0};      // frames until the line of sight is looked at again
    std::string name;    // shown beside it in the corner
    float dock{0.0f};    // 0 over them, 1 in the corner; eased
};

// The corner (the menu's): which, how far from the edges, how large.
std::atomic<int> g_dockCorner{1};
// The key is held the whole time (the menu), or pressed once the ring is full.
std::atomic<bool> g_holdKey{false};
std::atomic<float> g_dockX{0.03f}, g_dockY{0.12f}, g_dockSize{0.7f};

// core/RingLook.h's canvas on ImGui's draw list.
struct Canvas
{
    Im::ImDrawList *draw;
    static Im::ImU32 Ink(const Rgba &c)
    {
        const auto of = [](float v) { return static_cast<int>(std::clamp(v, 0.0f, 255.0f)); };
        return IM_COL32(of(c.r), of(c.g), of(c.b), of(c.a));
    }
    void Circle(float x, float y, float r, const Rgba &c, float thick)
    {
        Draw::AddCircle(draw, Im::ImVec2{x, y}, r, Ink(c), 48, thick);
    }
    void Disc(float x, float y, float r, const Rgba &c) { Draw::AddCircleFilled(draw, Im::ImVec2{x, y}, r, Ink(c), 8); }
    void Arc(float x, float y, float r, float from, float to, const Rgba &c, float thick)
    {
        Draw::PathArcTo(draw, Im::ImVec2{x, y}, r, from, to, 48);
        Draw::PathStroke(draw, Ink(c), 0, thick);
    }
    void Triangle(float ax, float ay, float bx, float by, float cx, float cy, const Rgba &c)
    {
        Draw::AddTriangleFilled(draw, Im::ImVec2{ax, ay}, Im::ImVec2{bx, by}, Im::ImVec2{cx, cy}, Ink(c));
    }
};

// core/RingFire.h's canvas: textured triangles into ImGui's draw list. The
// framework's functions are looked up once, not at every corner.
struct FireCanvas
{
    Im::ImDrawList *draw;
    static inline std::array<Im::ImTextureID, 3> textures{};
    static inline bool tried = false;

    // On the framework's own thread, where its device is at hand.
    static bool Ready()
    {
        if (!tried)
        {
            tried = true;
            constexpr std::array<const char *, 3> kFiles{"Data\\Textures\\FollowerHelpUp\\FireGold.dds",
                                                         "Data\\Textures\\FollowerHelpUp\\FireRed.dds",
                                                         "Data\\Textures\\FollowerHelpUp\\Ring.dds"};
            for (std::size_t i = 0; i < kFiles.size(); ++i)
            {
                textures[i] = SKSEMenuFramework::LoadTexture(kFiles[i]);
                if (!textures[i])
                    log::warn("ring: {} could not be loaded -- the plain rings are drawn", kFiles[i]);
            }
        }
        return textures[0] && textures[1] && textures[2];
    }

    void Triangles(RingTexture which, const std::vector<RingVertex> &corners)
    {
        if (corners.empty())
            return;
        using Corner = void (*)(Im::ImDrawList *, const Im::ImVec2, const Im::ImVec2, Im::ImU32);
        static const auto corner = ::GetMenuFrameworkFunction<Corner>("ImDrawList_PrimVtx");
        if (!corner)
            return;
        Draw::PushTextureID(draw, textures[static_cast<std::size_t>(which)]);
        const int count = static_cast<int>(corners.size());
        Draw::PrimReserve(draw, count, count);
        for (const RingVertex &v : corners)
            corner(draw, Im::ImVec2{v.x, v.y}, Im::ImVec2{v.u, v.v}, Canvas::Ink(v.colour));
        Draw::PopTextureID(draw);
    }
};
std::atomic<float> g_size{1.0f};

// A ring is told its fill twice a second and grows by itself in between, for
// no longer than this: a tick that comes late does not let it run ahead.
constexpr float kGrowsAlone = 0.6f;
// The ring of one who stood: whole for this long, then gone over this long.
constexpr float kStaysWhole = 0.45f;
constexpr float kFadesOut = 0.3f;
// The key comes up over this long, from when the ring is half gone.
constexpr float kKeyComes = 0.15f;

constexpr std::size_t kSlots = 8;
std::mutex g_lock;
std::array<Ring, kSlots> g_rings;
// Whether any ring is shown at all, so that the player's update and the
// callback, which run every frame of the whole game, do nothing but read
// this while nobody is being helped. Written with the lock held.
std::atomic<bool> g_any{false};

// Called with the lock held, after a ring was shown or taken away.
void NoteAny()
{
    bool any = false;
    for (const Ring &ring : g_rings)
        any = any || ring.targetId != 0;
    g_any.store(any);
}

// How high over the ground under the fallen the ring hangs, in game units:
// clear of the head of one kneeling in bleedout (about 75 to 85).
constexpr float kAbove = 115.0f;
// The fallen moved this far over the ground from where the ring hangs --
// pushed, or a ragdoll -- and it is hung over them again.
constexpr float kMoved = 48.0f;

RE::NiPoint3 PointOver(RE::Actor *actor)
{
    RE::NiPoint3 point = actor->GetPosition();
    point.z += kAbove;
    return point;
}

// Over the body of one unconscious: where the ragdoll lies, not where the
// actor stood.
RE::NiPoint3 PointOverBody(RE::Actor *actor)
{
    if (auto *root = actor->Get3D())
        if (auto *spine = root->GetObjectByName("NPC Spine2 [Spn2]"))
        {
            RE::NiPoint3 point = spine->world.translate;
            point.z += 60.0f;
            return point;
        }
    return PointOver(actor);
}

// Whether the fallen has left the place the ring hangs over.
bool Strayed(const RE::NiPoint3 &ring, RE::Actor *actor)
{
    const RE::NiPoint3 now = actor->GetPosition();
    const float dx = now.x - ring.x, dy = now.y - ring.y, dz = now.z + kAbove - ring.z;
    return dx * dx + dy * dy + dz * dz > kMoved * kMoved;
}

RE::NiCamera *CameraUnder(RE::NiAVObject *object)
{
    if (!object)
        return nullptr;
    if (auto *camera = netimmerse_cast<RE::NiCamera *>(object))
        return camera;
    if (auto *node = object->AsNode())
        for (const auto &child : node->GetChildren())
            if (auto *camera = CameraUnder(child.get()))
                return camera;
    return nullptr;
}

// Whether rings are drawn at all: the framework is there.
std::atomic<bool> g_drawing{false};

// Each ring's point put on the screen. On the game thread, from the
// player's update, so the camera's matrix and the point are of one frame.
void ProjectRings()
{
    if (!g_drawing.load() || !g_any.load())
        return;
    std::lock_guard lock(g_lock);
    auto *player = RE::PlayerCamera::GetSingleton();
    auto *camera = CameraUnder(player ? player->cameraRoot.get() : nullptr);
    for (Ring &ring : g_rings)
    {
        if (ring.targetId == 0)
            continue;
        ring.onScreen = false;
        if (const auto target = ring.target.get())
        {
            if (ring.name.empty())
                if (const char *name = target->GetDisplayFullName())
                    ring.name = name;
            // A few times a second: a ray through the world is not free.
            if (--ring.sightIn <= 0)
            {
                ring.sightIn = 8;
                bool sure = false;
                auto *me = RE::PlayerCharacter::GetSingleton();
                // The player's own ring: there to be seen whenever on the screen.
                ring.inSight = target->IsPlayerRef() || (me && me->HasLineOfSight(target.get(), sure));
            }
        }
        if (!camera)
            continue;
        // Pushed away from the place, or a ragdoll: hung over them again.
        if (const auto target = ring.target.get(); target && ring.red && !ring.finishing)
        {
            // Eased, so that a body still rolling does not shake the ring.
            const RE::NiPoint3 to = PointOverBody(target.get());
            ring.at.x += (to.x - ring.at.x) * 0.15f;
            ring.at.y += (to.y - ring.at.y) * 0.15f;
            ring.at.z += (to.z - ring.at.z) * 0.15f;
        }
        else if (target && Strayed(ring.at, target.get()))
            ring.at = PointOver(target.get());
        float x = 0.0f, y = 0.0f, z = 0.0f;
        if (RE::NiCamera::WorldPtToScreenPt3(camera->GetRuntimeData().worldToCam, camera->GetRuntimeData2().port,
                                             ring.at, x, y, z, 1e-5f) &&
            std::isfinite(x) && std::isfinite(y) && z > 0.0f && x > 0.02f && x < 0.98f && y > 0.03f && y < 0.97f)
        {
            ring.x = x;
            ring.y = 1.0f - y;
            ring.onScreen = true;
        }
    }
}

void __stdcall Render()
{
    // Loaded ahead of the first fall, so that no fight stutters for it.
    const bool textured = FireCanvas::Ready();
    if (!g_any.load())
        return;
    auto *ui = RE::UI::GetSingleton();
    if (!ui || ui->GameIsPaused() || SKSEMenuFramework::IsAnyBlockingWindowOpened())
        return;
    const Im::ImGuiIO *io = Im::GetIO();
    const Im::ImVec2 display = io->DisplaySize;
    // The time between two frames by the clock, not by the framework, whose
    // own delta can stand still while the game runs.
    static auto last = std::chrono::steady_clock::now();
    const auto clock = std::chrono::steady_clock::now();
    const float dt = std::clamp(std::chrono::duration<float>(clock - last).count(), 0.0f, 0.1f);
    last = clock;
    const float scale = std::clamp(display.y / 1080.0f, 0.65f, 2.5f) * g_size.load();
    Im::ImDrawList *draw = Im::GetForegroundDrawList();

    std::lock_guard lock(g_lock);
    bool gone = false;
    int slot = 0; // rings in the corner so far
    for (Ring &ring : g_rings)
    {
        if (ring.targetId == 0)
            continue;
        ring.age += dt;
        float out = 1.0f;
        if (ring.finishing)
        {
            // Closed quickly, whole for a moment, then gone. Made way for the
            // key or the animation already: it goes as it was going.
            ring.drawn += (1.0f - ring.drawn) * (std::min)(1.0f, dt * 20.0f);
            ring.leaving += dt;
            if (ring.makesWay)
                ring.seen -= dt / kFadesOut;
            if (ring.leaving >= kStaysWhole + kFadesOut || ring.seen <= 0.0f)
            {
                ring = Ring{};
                gone = true;
                continue;
            }
            out = 1.0f - std::clamp((ring.leaving - kStaysWhole) / kFadesOut, 0.0f, 1.0f);
        }
        else if (ring.makesWay)
        {
            // Closed quickly, and out of the way.
            ring.drawn += (1.0f - ring.drawn) * (std::min)(1.0f, dt * 20.0f);
            if (ring.drawn > 0.98f)
                ring.seen = (std::max)(0.0f, ring.seen - dt / kFadesOut);
        }
        else
        {
            ring.seen = (std::min)(1.0f, ring.seen + dt / kFadesOut);
            // Growing by itself between two tellings; and never drawn going
            // back: a knock between them stops it where it is until what is
            // told catches up.
            ring.since += dt;
            const float told =
                std::clamp(ring.progress + ring.rate * (std::min)(ring.since, kGrowsAlone), 0.0f, 1.0f);
            if (told > ring.drawn)
                ring.drawn += (told - ring.drawn) * (std::min)(1.0f, dt * 12.0f);
        }
        const bool keyed = ring.key != RingKey::None && !ring.finishing && !ring.keyName.empty();
        if (!keyed)
            ring.keySeen = ring.keyLit = 0.0f;
        else if (ring.seen <= 0.5f)
            ring.keySeen = (std::min)(1.0f, ring.keySeen + dt / kKeyComes);
        // A ring of a fall is never lost: not seen, it waits in the corner,
        // one under another. Any other ring is drawn only over them.
        const bool fall = ring.whole > 0.0f;
        const bool docked = fall && !(ring.onScreen && ring.inSight) && !ring.finishing;
        ring.dock += ((docked ? 1.0f : 0.0f) - ring.dock) * (std::min)(1.0f, dt * 8.0f);
        if (!fall && !ring.onScreen)
            continue;
        if (!ring.onScreen && !docked && ring.dock < 0.02f)
            continue;
        if (!fall)
            out *= ring.seen;
        // In over a fifth of a second, from a little smaller.
        const float in = std::clamp(ring.age / 0.2f, 0.0f, 1.0f);
        const float headRadius = (textured ? 34.0f : 24.0f) * scale * (0.7f + 0.3f * in);
        const float dockRadius = (textured ? 34.0f : 24.0f) * std::clamp(display.y / 1080.0f, 0.65f, 2.5f) * g_dockSize.load();
        const int corner = g_dockCorner.load();
        const bool right = corner == 1 || corner == 3, bottom = corner >= 2;
        const float step = dockRadius * 3.1f * static_cast<float>(slot);
        const Im::ImVec2 dockAt{right ? display.x * (1.0f - g_dockX.load()) - dockRadius * 1.6f
                                      : display.x * g_dockX.load() + dockRadius * 1.6f,
                                bottom ? display.y * (1.0f - g_dockY.load()) - dockRadius * 1.6f - step
                                       : display.y * g_dockY.load() + dockRadius * 1.6f + step};
        if (docked)
            ++slot;
        // Off the screen, the place over them is no place: straight to the corner.
        const float d = ring.onScreen ? ring.dock : 1.0f;
        const float radius = headRadius + (dockRadius - headRadius) * d;
        const float thick = 4.5f * scale;
        const Im::ImVec2 centre{ring.x * display.x + (dockAt.x - ring.x * display.x) * d,
                                ring.y * display.y + (dockAt.y - ring.y * display.y) * d};
        const auto alpha = [in, out](float of) { return static_cast<int>(of * in * out); };
        // The time left runs on between two tellings, no longer than a late tick.
        if (!ring.waits && ring.since < kGrowsAlone)
            ring.left = (std::max)(0.0f, ring.left - dt);
        // One of no fall of ours (the player) burns while it fills.
        const bool burns = ring.whole > 0.0f ? ring.attended : ring.rate > 0.0f;
        ring.lit += ((burns || ring.finishing ? 1.0f : 0.0f) - ring.lit) * (std::min)(1.0f, dt * 6.0f);
        RingLook look;
        look.red = ring.red;
        look.fill = ring.drawn;
        look.left = ring.whole > 0.0f ? ring.left / ring.whole : 1.0f;
        look.attended = ring.lit;
        look.time = ring.age;
        look.alpha = in * out;
        look.scale = scale;
        if (textured)
        {
            // Bursting from the moment they stand; the fade is the burst's own.
            const float burst = ring.finishing ? std::clamp(ring.leaving / (kStaysWhole + kFadesOut), 0.0f, 1.0f) : 0.0f;
            look.alpha = in;
            FireCanvas canvas{draw};
            DrawRingFire(canvas, centre.x, centre.y, radius, look, burst);
        }
        else
        {
            Canvas canvas{draw};
            DrawRing(canvas, centre.x, centre.y, radius, look);
        }
        if (fall && !ring.finishing)
        {
            const float own = Im::GetFontSize();
            // The name beside it, toward the middle of the screen.
            if (ring.dock > 0.05f && !ring.name.empty() && own > 0.0f)
            {
                const float by = 17.0f * radius / 34.0f / own * 1.1f;
                const Im::ImVec2 size = Im::CalcTextSize(ring.name.c_str());
                const float x = right ? centre.x - radius * 1.55f - size.x * by : centre.x + radius * 1.55f;
                Draw::AddText(draw, Im::GetFont(), own * by, Im::ImVec2{x + 1.5f, centre.y - size.y * by * 0.5f + 1.5f},
                              IM_COL32(0, 0, 0, alpha(200.0f * ring.dock)), ring.name.c_str());
                Draw::AddText(draw, Im::GetFont(), own * by, Im::ImVec2{x, centre.y - size.y * by * 0.5f},
                              ring.red ? IM_COL32(255, 150, 130, alpha(245.0f * ring.dock))
                                       : IM_COL32(255, 225, 160, alpha(245.0f * ring.dock)),
                              ring.name.c_str());
            }
            // The key to hold, under the ring.
            if (ring.key != RingKey::None && !ring.keyName.empty() && own > 0.0f)
            {
                ring.keyLit += ((ring.key == RingKey::Bright ? 1.0f : 0.0f) - ring.keyLit) * (std::min)(1.0f, dt * 12.0f);
                const std::string text = (g_holdKey.load() ? "Mantén " : "Pulsa ") + std::string{ring.keyName};
                const float by = 15.0f * radius / 34.0f / own;
                const Im::ImVec2 size = Im::CalcTextSize(text.c_str());
                const Im::ImVec2 at{centre.x - size.x * by * 0.5f, centre.y + radius * 1.62f};
                const int shade = static_cast<int>(170.0f + 85.0f * ring.keyLit);
                Draw::AddRectFilled(draw, Im::ImVec2{at.x - 6.0f, at.y - 2.0f},
                                    Im::ImVec2{at.x + size.x * by + 6.0f, at.y + size.y * by + 2.0f},
                                    IM_COL32(0, 0, 0, alpha(110.0f + 60.0f * ring.keyLit)), 4.0f, 0);
                Draw::AddText(draw, Im::GetFont(), own * by, at,
                              IM_COL32(shade, shade, shade, alpha(120.0f + 135.0f * ring.keyLit)), text.c_str());
            }
        }
        if (fall && !ring.finishing)
        {
            // The seconds left.
            const std::string text = std::to_string(static_cast<int>(std::ceil(ring.left)));
            const float own = Im::GetFontSize();
            const Im::ImVec2 size = Im::CalcTextSize(text.c_str());
            if (own > 0.0f)
            {
                const float by = 30.0f * radius / 34.0f / own;
                Draw::AddText(draw, Im::GetFont(), own * by,
                              Im::ImVec2{centre.x - size.x * by * 0.5f, centre.y - size.y * by * 0.5f},
                              IM_COL32(255, 235, 225, alpha(240.0f)), text.c_str());
            }
        }
        if (fall || !keyed || ring.keySeen <= 0.0f)
            continue;
        // The key: white on a dark plate when it will do, grey until then.
        // Round for a letter, wider for a longer name.
        ring.keyLit += ((ring.key == RingKey::Bright ? 1.0f : 0.0f) - ring.keyLit) * (std::min)(1.0f, dt * 12.0f);
        const float lit = ring.keyLit;
        const auto keyAlpha = [&ring](float of) { return static_cast<int>(of * ring.keySeen); };
        const std::string text{ring.keyName};
        const float own = Im::GetFontSize();
        const Im::ImVec2 size = Im::CalcTextSize(text.c_str());
        if (own <= 0.0f || size.x <= 0.0f)
            continue;
        const float by = (text.size() > 2 ? 17.0f : 24.0f) * scale / own;
        const float high = 17.0f * scale;
        const float wide = (std::max)(high, size.x * by * 0.5f + 9.0f * scale);
        Draw::AddRectFilled(draw, Im::ImVec2{centre.x - wide, centre.y - high},
                            Im::ImVec2{centre.x + wide, centre.y + high},
                            IM_COL32(0, 0, 0, keyAlpha(90.0f + 90.0f * lit)), high, 0);
        const Im::ImVec2 at{centre.x - size.x * by * 0.5f, centre.y - size.y * by * 0.5f};
        const int shade = static_cast<int>(170.0f + 85.0f * lit);
        Draw::AddText(draw, Im::GetFont(), own * by, at, IM_COL32(shade, shade, shade, keyAlpha(110.0f + 145.0f * lit)),
                      text.c_str());
    }
    if (gone)
        NoteAny();
}

} // namespace

void InstallHelpUpRings()
{
    if (!SKSEMenuFramework::IsInstalled())
    {
        log::info("ring: SKSE Menu Framework is not installed -- no ring over the fallen; the rest works");
        return;
    }
    if (REL::Module::IsVR())
    {
        log::info("ring: not on VR -- no ring over the fallen; the rest works");
        return;
    }
    // Kept for the life of the process: the framework calls it each frame.
    static const auto *element = SKSEMenuFramework::AddHudElement(Render);
    g_drawing.store(true);
    log::info("ring: drawn over the fallen through SKSE Menu Framework{}", element ? "" : " (no element returned)");
}

bool HelpUpRingsDrawn()
{
    return g_drawing.load();
}

void KeyInHelpUpRing(std::uint32_t targetId, RingKey shown, std::string_view key)
{
    std::lock_guard lock(g_lock);
    for (Ring &ring : g_rings)
        if (ring.targetId == targetId && targetId != 0 && !ring.finishing)
        {
            ring.key = shown;
            ring.keyName = key;
            if (shown != RingKey::None)
                ring.makesWay = true;
        }
}

void HelpUpRingMakesWay(std::uint32_t targetId, bool way)
{
    std::lock_guard lock(g_lock);
    for (Ring &ring : g_rings)
        if (ring.targetId == targetId && targetId != 0 && !ring.finishing)
            ring.makesWay = way;
}

void ProjectHelpUpRings()
{
    ProjectRings();
}

void ShowHelpUpRing(RE::Actor *target)
{
    if (!target)
        return;
    std::lock_guard lock(g_lock);
    const std::uint32_t id = target->GetFormID();
    Ring *slot = nullptr;
    for (Ring &ring : g_rings)
        if (ring.targetId == id)
            slot = &ring;
    // One is over them already, for another helper or an earlier attempt:
    // it stays as it is, and what it shows is told by the next update.
    if (slot && !slot->finishing)
        return;
    if (!slot)
        for (Ring &ring : g_rings)
            if (ring.targetId == 0)
            {
                slot = &ring;
                break;
            }
    if (!slot)
        return;
    *slot = Ring{};
    slot->targetId = id;
    slot->target = target->GetHandle();
    slot->at = PointOver(target);
    NoteAny();
}

void UpdateHelpUpRing(std::uint32_t targetId, float progress, float perSecond)
{
    std::lock_guard lock(g_lock);
    for (Ring &ring : g_rings)
        if (ring.targetId == targetId && targetId != 0 && !ring.finishing)
        {
            ring.progress = std::clamp(progress, 0.0f, 1.0f);
            ring.rate = (std::max)(0.0f, perSecond);
            ring.since = 0.0f;
        }
}

void EmptyHelpUpRing(std::uint32_t targetId)
{
    std::lock_guard lock(g_lock);
    for (Ring &ring : g_rings)
        if (ring.targetId == targetId && targetId != 0 && !ring.finishing)
        {
            ring.progress = 0.0f;
            ring.rate = 0.0f;
            ring.since = 0.0f;
            ring.drawn = 0.0f;
            ring.makesWay = false;
        }
}

void FinishHelpUpRing(std::uint32_t targetId)
{
    std::lock_guard lock(g_lock);
    for (Ring &ring : g_rings)
        if (ring.targetId == targetId && targetId != 0 && !ring.finishing)
        {
            ring.finishing = true;
            ring.leaving = 0.0f;
        }
}

void DressHelpUpRing(std::uint32_t targetId, bool red, float left, float whole, bool waits, bool attended)
{
    std::lock_guard lock(g_lock);
    for (Ring &ring : g_rings)
        if (ring.targetId == targetId && targetId != 0 && !ring.finishing)
        {
            // Turned red: the longer rescue has more to fill.
            if (red && !ring.red)
                ring.drawn = 0.0f;
            ring.red = red;
            ring.left = left;
            ring.whole = whole;
            ring.waits = waits;
            ring.attended = attended;
            // Nobody by them: nothing grows, and this is the last telling.
            if (!attended)
            {
                ring.rate = 0.0f;
                ring.since = 0.0f;
            }
        }
}

void SetHelpUpRingDock(int corner, float x, float y, float size)
{
    g_dockCorner.store(std::clamp(corner, 0, 3));
    g_dockX.store(std::clamp(x, 0.0f, 0.4f));
    g_dockY.store(std::clamp(y, 0.0f, 0.6f));
    g_dockSize.store(std::clamp(size, 0.4f, 1.5f));
}

void SetHelpUpRingHold(bool hold)
{
    g_holdKey.store(hold);
}

void SetHelpUpRingSize(float size)
{
    g_size.store(std::clamp(size, 0.5f, 2.5f));
}

void UndressHelpUpRing(std::uint32_t targetId)
{
    HideHelpUpRing(targetId);
}

void HideHelpUpRing(std::uint32_t targetId)
{
    std::lock_guard lock(g_lock);
    // One that is closing goes by itself.
    for (Ring &ring : g_rings)
        if (ring.targetId == targetId && targetId != 0 && !ring.finishing)
            ring = Ring{};
    NoteAny();
}

void HideAllHelpUpRings()
{
    std::lock_guard lock(g_lock);
    for (Ring &ring : g_rings)
        ring = Ring{};
    NoteAny();
}

} // namespace fhu::game
