#include "game/MenuPaint.h"

#include <algorithm>
#include <cmath>

namespace fhu::game::paint
{
namespace
{

namespace Draw = ImGuiMCP::ImDrawListManager;

constexpr Im::ImU32 kNone = 0;
constexpr Im::ImU32 kGold = IM_COL32(232, 182, 76, 255);
constexpr Im::ImU32 kGoldHalf = IM_COL32(232, 182, 76, 128);
constexpr Im::ImU32 kGoldWash = IM_COL32(232, 182, 76, 46);
constexpr Im::ImU32 kGoldOut = IM_COL32(232, 182, 76, 0);
constexpr Im::ImU32 kInk = IM_COL32(255, 255, 255, 255);
// The framework's own grey, a fifth of white, cannot be read over the game.
constexpr Im::ImU32 kSoft = IM_COL32(201, 196, 184, 255);
constexpr Im::ImU32 kGreen = IM_COL32(165, 212, 126, 255);
constexpr Im::ImU32 kDark = IM_COL32(0, 0, 0, 128);
constexpr Im::ImU32 kDarker = IM_COL32(12, 10, 8, 242);
constexpr Im::ImU32 kLine = IM_COL32(255, 255, 255, 64);
constexpr Im::ImU32 kLineLit = IM_COL32(255, 255, 255, 153);
constexpr Im::ImU32 kWash = IM_COL32(255, 255, 255, 31);
constexpr Im::ImU32 kWashOut = IM_COL32(255, 255, 255, 0);

// Heights and widths, in units of the page.
constexpr float kRow = 37.0f;
constexpr float kBox = 26.0f;
constexpr float kSliderWide = 185.0f;
constexpr float kValueWide = 70.0f;
constexpr float kListWide = 96.0f;
constexpr float kGap = 34.0f;
constexpr float kNarrow = 700.0f;

// Sizes of text, as shares of the framework's font.
constexpr float kBody = 1.0f;
constexpr float kSmall = 0.86f;
constexpr float kLarge = 1.14f;

[[nodiscard]] Im::ImU32 Faint(Im::ImU32 colour)
{
    const Im::ImU32 alpha = (colour >> 24) & 0xFF;
    return (colour & 0x00FFFFFF) | ((alpha * 2 / 5) << 24);
}

// Taken off in ~Page, so counted here.
constexpr int kColours = 13;
constexpr int kVars = 5;

} // namespace

Page::Page() : font_(Im::GetFontSize()), unit_(font_ / 26.7f), draw_(Im::GetWindowDrawList())
{
    const float u = unit_;
    const Im::ImVec2 at = Im::GetCursorScreenPos();
    all = {at.x + 10.0f * u, at.y + 6.0f * u, Im::GetContentRegionAvail().x - 20.0f * u};

    // The items themselves are not seen: ours is drawn over each.
    for (const auto part : {Im::ImGuiCol_Button, Im::ImGuiCol_ButtonHovered, Im::ImGuiCol_ButtonActive,
                            Im::ImGuiCol_FrameBg, Im::ImGuiCol_FrameBgHovered, Im::ImGuiCol_FrameBgActive,
                            Im::ImGuiCol_SliderGrab, Im::ImGuiCol_SliderGrabActive, Im::ImGuiCol_BorderShadow})
        Im::PushStyleColor(part, kNone);
    Im::PushStyleColor(Im::ImGuiCol_PopupBg, kDarker);
    Im::PushStyleColor(Im::ImGuiCol_Border, kGold);
    Im::PushStyleColor(Im::ImGuiCol_NavHighlight, kInk);
    Im::PushStyleColor(Im::ImGuiCol_Text, kInk);
    Im::PushStyleVar(Im::ImGuiStyleVar_FrameBorderSize, 0.0f);
    Im::PushStyleVar(Im::ImGuiStyleVar_FrameRounding, 0.0f);
    Im::PushStyleVar(Im::ImGuiStyleVar_PopupBorderSize, 1.0f);
    Im::PushStyleVar(Im::ImGuiStyleVar_GrabMinSize, 10.0f * u);
    Im::PushStyleVar(Im::ImGuiStyleVar_FramePadding,
                     Im::ImVec2{8.0f * u, (std::max)(0.0f, (kRow * u - font_) * 0.5f)});
}

Page::~Page()
{
    Im::PopStyleVar(kVars);
    Im::PopStyleColor(kColours);
    // The page is as long as what was put on it.
    Im::SetCursorScreenPos(Im::ImVec2{all.x, all.y});
    Im::Dummy(Im::ImVec2{1.0f, 8.0f * unit_});
}

std::pair<Column, Column> Page::Halves() const
{
    if (all.w < kNarrow * unit_)
        return {all, Column{}};
    const float wide = (all.w - kGap * unit_) * 0.5f;
    return {Column{all.x, all.y, wide}, Column{all.x + wide + kGap * unit_, all.y, wide}};
}

Column &Page::Second(std::pair<Column, Column> &halves)
{
    return halves.second.w > 0.0f ? halves.second : halves.first;
}

void Page::Under(const std::pair<Column, Column> &halves)
{
    all.y = (std::max)(halves.first.y, halves.second.y);
}

void Page::Space(Column &column, float units) const
{
    column.y += units * unit_;
}

float Page::Width(std::string_view text, float size) const
{
    return Im::CalcTextSize(text.data(), text.data() + text.size()).x * size;
}

float Page::Text(float x, float midY, std::string_view text, float size, Im::ImU32 colour, float most) const
{
    if (text.empty())
        return 0.0f;
    float wide = Width(text, size);
    if (most > 0.0f && wide > most)
    {
        size *= most / wide;
        wide = most;
    }
    Draw::AddText(draw_, Im::GetFont(), font_ * size, Im::ImVec2{std::floor(x), std::floor(midY - font_ * size * 0.5f)},
                  colour, text.data(), text.data() + text.size());
    return wide;
}

void Page::Icon(float midX, float midY, const char *icon, float size, Im::ImU32 colour) const
{
    FontAwesome::PushSolid();
    const float own = Im::GetFontSize();
    if (own > 0.0f)
    {
        const float by = size * unit_ / own;
        const Im::ImVec2 is = Im::CalcTextSize(icon);
        Draw::AddText(draw_, Im::GetFont(), own * by,
                      Im::ImVec2{std::floor(midX - is.x * by * 0.5f), std::floor(midY - is.y * by * 0.5f)}, colour,
                      icon);
    }
    FontAwesome::Pop();
}

// A box with its upper left and lower right corners cut.
void Page::Plate(float x, float y, float w, float h, float cut, Im::ImU32 fill, Im::ImU32 line, float thick) const
{
    const float c = cut * unit_;
    const Im::ImVec2 points[]{{x + c, y}, {x + w, y}, {x + w, y + h - c}, {x + w - c, y + h}, {x, y + h}, {x, y + c}};
    Draw::AddConvexPolyFilled(draw_, points, static_cast<int>(std::size(points)), fill);
    Draw::AddPolyline(draw_, points, static_cast<int>(std::size(points)), line, Im::ImDrawFlags_Closed, thick);
}

void Page::Fade(float x, float y, float w, float h, Im::ImU32 from, Im::ImU32 to) const
{
    Draw::AddRectFilledMultiColor(draw_, Im::ImVec2{x, y}, Im::ImVec2{x + w, y + h}, from, to, to, from);
}

bool Page::Over(float x, float y, float w, float h) const
{
    return Im::IsItemHovered(Im::ImGuiHoveredFlags_AllowWhenDisabled) ||
           (Im::IsWindowHovered() && Im::IsMouseHoveringRect(Im::ImVec2{x, y}, Im::ImVec2{x + w, y + h}));
}

void Page::Tip(const char *text) const
{
    if (!text || !*text)
        return;
    Im::PushStyleVar(Im::ImGuiStyleVar_WindowPadding, Im::ImVec2{12.0f * unit_, 9.0f * unit_});
    if (Im::BeginTooltip())
    {
        Im::PushTextWrapPos(430.0f * unit_);
        Im::TextUnformatted(text);
        Im::PopTextWrapPos();
        Im::EndTooltip();
    }
    Im::PopStyleVar();
}

void Page::Title(std::string_view text, std::string_view right)
{
    const float u = unit_, mid = all.y + 15.0f * u, r = 7.0f * u;
    const float at = all.x + 9.0f * u;
    Draw::AddQuadFilled(draw_, Im::ImVec2{at, mid - r}, Im::ImVec2{at + r, mid}, Im::ImVec2{at, mid + r},
                        Im::ImVec2{at - r, mid}, kGold);
    Text(all.x + 28.0f * u, mid, text, kLarge, kGold);
    Text(all.x + all.w - Width(right, kSmall), mid, right, kSmall, kSoft);
    Fade(all.x, all.y + 37.0f * u, all.w, (std::max)(1.0f, 2.0f * u), kGold, kGoldOut);
    all.y += 53.0f * u;
}

void Page::Section(Column &column, const char *icon, std::string_view text)
{
    const float u = unit_, mid = column.y + 13.0f * u;
    Icon(column.x + 11.0f * u, mid, icon, 18.0f, kGold);
    const float wide = Text(column.x + 32.0f * u, mid, text, kSmall, kGold);
    const float from = 44.0f * u + wide;
    if (from < column.w)
        Fade(column.x + from, mid, column.w - from, (std::max)(1.0f, u), kGoldHalf, kGoldOut);
    column.y += 34.0f * u;
}

void Page::Words(Column &column, std::string_view text)
{
    const char *end = text.data() + text.size();
    // Measured at the font's own size, so wrapped at as much more as it is drawn smaller.
    const Im::ImVec2 is = Im::CalcTextSize(text.data(), end, false, column.w / kSmall);
    Draw::AddText(draw_, Im::GetFont(), font_ * kSmall, Im::ImVec2{std::floor(column.x), std::floor(column.y)}, kSoft,
                  text.data(), end, column.w);
    column.y += is.y * kSmall + 8.0f * unit_;
}

int Page::Cards(std::span<const Card> cards, int picked)
{
    if (cards.empty())
        return -1;
    const float u = unit_, gap = 12.0f * u, h = 82.0f * u;
    const float w = (all.w - gap * static_cast<float>(cards.size() - 1)) / static_cast<float>(cards.size());
    int clicked = -1;
    for (int i = 0; i < static_cast<int>(cards.size()); ++i)
    {
        const Card &card = cards[static_cast<std::size_t>(i)];
        const float x = all.x + static_cast<float>(i) * (w + gap), y = all.y;
        const bool lit = i == picked;
        Im::PushID(i);
        Im::SetCursorScreenPos(Im::ImVec2{x, y});
        if (Im::Button("##card", Im::ImVec2{w, h}))
            clicked = i;
        const bool over = Im::IsItemHovered();
        Im::PopID();
        Plate(x, y, w, h, 12.0f, lit ? kGoldWash : kDark, lit ? kGold : over ? kLineLit : kLine,
              (lit ? 2.0f : 1.5f) * u);
        if (lit)
            Draw::AddTriangleFilled(draw_, Im::ImVec2{x + w - 20.0f * u, y}, Im::ImVec2{x + w, y},
                                    Im::ImVec2{x + w, y + 20.0f * u}, kGold);
        Icon(x + 38.0f * u, y + h * 0.5f, card.icon, 28.0f, lit ? kGold : kSoft);
        const float inside = w - 86.0f * u;
        Text(x + 72.0f * u, y + 28.0f * u, card.name, kLarge, lit ? kGold : kInk, inside);
        Text(x + 72.0f * u, y + 56.0f * u, card.line, kSmall, kSoft, inside);
    }
    all.y += h + 12.0f * u;
    return clicked;
}

void Page::Figures(std::span<const std::pair<std::string, std::string>> figures)
{
    if (figures.empty())
        return;
    const float u = unit_, h = 66.0f * u, w = all.w / static_cast<float>(figures.size());
    Plate(all.x, all.y, all.w, h, 10.0f, kDark, kLine, u);
    for (std::size_t i = 0; i < figures.size(); ++i)
    {
        const float x = all.x + static_cast<float>(i) * w;
        const auto &[number, what] = figures[i];
        const float most = w - 12.0f * u;
        Text(x + (w - (std::min)(most, Width(number, kLarge))) * 0.5f, all.y + 22.0f * u, number, kLarge, kInk, most);
        Text(x + (w - (std::min)(most, Width(what, kSmall))) * 0.5f, all.y + 47.0f * u, what, kSmall, kSoft, most);
        if (i != 0)
            Draw::AddRectFilled(draw_, Im::ImVec2{x, all.y + 14.0f * u},
                                Im::ImVec2{x + (std::max)(1.0f, u), all.y + h - 14.0f * u}, kLine, 0.0f, 0);
    }
    all.y += h + 16.0f * u;
}

bool Page::Switch(Column &column, const char *label, const char *tip, bool &on, bool can)
{
    const float u = unit_, h = kRow * u, box = kBox * u;
    Im::PushID(label);
    Im::SetCursorScreenPos(Im::ImVec2{column.x, column.y});
    if (!can)
        Im::PushItemFlag(Im::ImGuiItemFlags_Disabled, true);
    const bool clicked = Im::Button("##switch", Im::ImVec2{column.w, h}) && can;
    if (!can)
        Im::PopItemFlag();
    if (clicked)
        on = !on;
    const bool over = Over(column.x, column.y, column.w, h);
    if (over)
        Fade(column.x, column.y, column.w, h, kWash, kWashOut);
    const auto tone = [can](Im::ImU32 colour) { return can ? colour : Faint(colour); };
    const float mid = column.y + h * 0.5f, x = column.x + column.w - box;
    Text(column.x, mid, label, kBody, tone(kInk), column.w - box - 12.0f * u);
    Draw::AddRectFilled(draw_, Im::ImVec2{x, mid - box * 0.5f}, Im::ImVec2{x + box, mid + box * 0.5f}, kDark, 0.0f, 0);
    Draw::AddRect(draw_, Im::ImVec2{x, mid - box * 0.5f}, Im::ImVec2{x + box, mid + box * 0.5f},
                  tone(on ? kGold : kLineLit), 0.0f, 0, 1.5f * u);
    if (on)
        Icon(x + box * 0.5f, mid, icon::kCheck, 17.0f, tone(kGold));
    if (over)
        Tip(tip);
    Im::PopID();
    column.y += h;
    return clicked;
}

Slid Page::Slider(Column &column, const char *label, const char *tip, int &stop, int least, int most,
                  const std::string &shown)
{
    const float u = unit_, h = kRow * u, w = kSliderWide * u;
    const float x = column.x + column.w - kValueWide * u - w;
    Im::PushID(label);
    Im::SetCursorScreenPos(Im::ImVec2{x, column.y});
    Im::SetNextItemWidth(w);
    Slid slid;
    // No text of its own, and no typing one in: the value is drawn beside it.
    slid.moved = Im::SliderInt("##slider", &stop, least, most, " ",
                               Im::ImGuiSliderFlags_AlwaysClamp | Im::ImGuiSliderFlags_NoInput);
    slid.done = Im::IsItemDeactivatedAfterEdit();
    const bool held = Im::IsItemActive();
    const bool over = Over(column.x, column.y, column.w, h);
    if (over || held)
        Fade(column.x, column.y, column.w, h, kWash, kWashOut);
    const float mid = column.y + h * 0.5f;
    Text(column.x, mid, label, kBody, kInk, x - column.x - 12.0f * u);

    // The knob is where ImGui has its own, so that it stays under the mouse:
    // that one is as wide as one stop, and no narrower than GrabMinSize.
    const float range = static_cast<float>((std::max)(1, most - least));
    const float knob = (std::min)(w, (std::max)(10.0f * u, (w - 4.0f) / (range + 1.0f)));
    const float from = x + 2.0f + knob * 0.5f, to = x + w - 2.0f - knob * 0.5f;
    const float at = from + (to - from) * std::clamp(static_cast<float>(stop - least) / range, 0.0f, 1.0f);
    const float thin = 1.5f * u;
    Draw::AddRectFilled(draw_, Im::ImVec2{from, mid - thin}, Im::ImVec2{to, mid + thin}, kLine, 0.0f, 0);
    Draw::AddRectFilled(draw_, Im::ImVec2{from, mid - thin}, Im::ImVec2{at, mid + thin}, kGold, 0.0f, 0);
    const float a = 5.0f * u, b = 11.0f * u, c = 6.0f * u;
    const Im::ImVec2 points[]{{at, mid - b}, {at + a, mid - c}, {at + a, mid + c},
                              {at, mid + b}, {at - a, mid + c}, {at - a, mid - c}};
    Draw::AddConvexPolyFilled(draw_, points, static_cast<int>(std::size(points)), held ? kInk : kGold);

    const float value = Width(shown, kBody), room = (kValueWide - 8.0f) * u;
    Text(column.x + column.w - (std::min)(value, room), mid, shown, kBody, kInk, room);
    if (over && !held)
        Tip(tip);
    Im::PopID();
    column.y += h;
    return slid;
}

void Page::ListRow(Column &column, const char *label, const char *tip, int lists)
{
    const float u = unit_, h = kRow * u, mid = column.y + h * 0.5f;
    const float wide = static_cast<float>(lists) * (kListWide + 8.0f) * u;
    const float text = column.w - wide - 4.0f * u;
    if (Im::IsWindowHovered() && Im::IsMouseHoveringRect(Im::ImVec2{column.x, column.y},
                                                         Im::ImVec2{column.x + column.w, column.y + h}))
    {
        Fade(column.x, column.y, column.w, h, kWash, kWashOut);
        Tip(tip);
    }
    Text(column.x, mid, label, kBody, kInk, text);
    listX_ = column.x + column.w - wide + 8.0f * u;
    listY_ = column.y;
    column.y += h;
}

bool Page::BeginList(const char *id, const char *shown)
{
    const float u = unit_, w = kListWide * u, h = kRow * u, in = 4.0f * u;
    Im::SetCursorScreenPos(Im::ImVec2{listX_, listY_});
    Im::SetNextItemWidth(w);
    const bool open = Im::BeginCombo(id, "", Im::ImGuiComboFlags_NoArrowButton);
    // The list may have opened a window of its own: this is drawn into the page's.
    Draw::AddRectFilled(draw_, Im::ImVec2{listX_, listY_ + in}, Im::ImVec2{listX_ + w, listY_ + h - in}, kDark, 0.0f, 0);
    Draw::AddRect(draw_, Im::ImVec2{listX_, listY_ + in}, Im::ImVec2{listX_ + w, listY_ + h - in},
                  open ? kGold : kLineLit, 0.0f, 0, 1.5f * u);
    const float most = w - 12.0f * u;
    Text(listX_ + (w - (std::min)(most, Width(shown, kBody))) * 0.5f, listY_ + h * 0.5f, shown, kBody, kInk, most);
    listX_ += w + 8.0f * u;
    return open;
}

void Page::EndList()
{
    Im::EndCombo();
}

void Page::Fold(const char *label, std::string_view right, bool lit, bool &open)
{
    const float u = unit_, h = 38.0f * u;
    all.y += 12.0f * u;
    Im::SetCursorScreenPos(Im::ImVec2{all.x, all.y});
    Im::PushID(label);
    if (Im::Button("##fold", Im::ImVec2{all.w, h}))
        open = !open;
    const bool over = Im::IsItemHovered();
    Im::PopID();
    Plate(all.x, all.y, all.w, h, 8.0f, kDark, over ? kLineLit : kLine, 1.5f * u);
    const float mid = all.y + h * 0.5f;
    Icon(all.x + 25.0f * u, mid, icon::kSliders, 18.0f, kGold);
    Text(all.x + 46.0f * u, mid, label, kBody, kInk);
    Icon(all.x + all.w - 22.0f * u, mid, open ? icon::kUp : icon::kDown, 15.0f, kGold);
    Text(all.x + all.w - 42.0f * u - Width(right, kSmall), mid, right, kSmall, lit ? kGold : kSoft);
    all.y += h + 8.0f * u;
}

bool Page::Button(const char *label)
{
    const float u = unit_, h = 36.0f * u, w = Width(label, kBody) + 40.0f * u;
    all.y += 8.0f * u;
    Im::SetCursorScreenPos(Im::ImVec2{all.x, all.y});
    Im::PushID(label);
    const bool clicked = Im::Button("##button", Im::ImVec2{w, h});
    Plate(all.x, all.y, w, h, 8.0f, kDark, Im::IsItemHovered() ? kGold : kLineLit, 1.5f * u);
    Im::PopID();
    Text(all.x + 20.0f * u, all.y + h * 0.5f, label, kBody, kInk);
    all.y += h;
    return clicked;
}

void Page::Status(std::string_view name, std::string_view how, bool well, std::string_view note)
{
    const float u = unit_, h = kRow * u, mid = all.y + h * 0.5f, wide = Width(how, kBody);
    Text(all.x, mid, name, kBody, kInk, all.w - wide - 20.0f * u);
    Text(all.x + all.w - wide, mid, how, kBody, well ? kGreen : kGold);
    all.y += h;
    if (!note.empty())
        Words(all, note);
    Fade(all.x, all.y, all.w, (std::max)(1.0f, u), kLine, kWashOut);
    all.y += 6.0f * u;
}

} // namespace fhu::game::paint
