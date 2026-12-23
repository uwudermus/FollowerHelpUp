#pragma once
// How the menu's pages look: cut corners, thin gold lines, the see-through
// window of SKSE Menu Framework behind. What is clicked are ImGui's own
// buttons, sliders and lists, drawn over with ours, so that the keyboard and
// a gamepad work on them as on any other page. What the page says and does is
// game/Menu.cpp's.
//
// Every size goes by the framework's font, which the player may have made
// larger or smaller.

#include <SKSEMenuFramework.h>

#include <initializer_list>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace fhu::game::paint
{

namespace Im = ImGuiMCP;

// Of Font Awesome's solid set, which comes with the framework.
namespace icon
{
inline constexpr const char *kGauge = "\uf624";
inline constexpr const char *kHands = "\uf4c4";
inline constexpr const char *kRunner = "\uf70c";
inline constexpr const char *kEye = "\uf06e";
inline constexpr const char *kSliders = "\uf1de";
inline constexpr const char *kPuzzle = "\uf12e";
inline constexpr const char *kFeather = "\uf52d";
inline constexpr const char *kScales = "\uf24e";
inline constexpr const char *kSkull = "\uf54c";
inline constexpr const char *kCheck = "\uf00c";
inline constexpr const char *kDown = "\uf078";
inline constexpr const char *kUp = "\uf077";
} // namespace icon

// A column of the page: what is put into it goes at `y`, which moves down.
struct Column
{
    float x{0.0f};
    float y{0.0f};
    float w{0.0f};
};

// Whether a slider was moved this frame, and whether it was let go after a
// change.
struct Slid
{
    bool moved{false};
    bool done{false};
};

// One page being drawn, from its making to its end: the look is put on in the
// one and taken off in the other.
class Page
{
  public:
    Page();
    ~Page();
    Page(const Page &) = delete;
    Page &operator=(const Page &) = delete;

    // The whole width of the page.
    Column all;

    // Two columns from where `all` stands; one under the other in a narrow
    // window (the second is then of no width, and Second gives the first).
    [[nodiscard]] std::pair<Column, Column> Halves() const;
    [[nodiscard]] static Column &Second(std::pair<Column, Column> &halves);
    // `all` goes on under both.
    void Under(const std::pair<Column, Column> &halves);
    void Space(Column &column, float units) const;

    void Title(std::string_view text, std::string_view right);
    void Section(Column &column, const char *icon, std::string_view text);
    // A few words on their own, wrapped.
    void Words(Column &column, std::string_view text);

    struct Card
    {
        const char *icon;
        std::string_view name;
        std::string_view line;
    };
    // Side by side, the one at `picked` lit (-1: none). The one clicked, or -1.
    int Cards(std::span<const Card> cards, int picked);
    // A number and what it is, side by side.
    void Figures(std::span<const std::pair<std::string, std::string>> figures);

    // A row that is clicked anywhere. True once it is.
    bool Switch(Column &column, const char *label, const char *tip, bool &on, bool can = true);
    Slid Slider(Column &column, const char *label, const char *tip, int &stop, int least, int most,
                const std::string &shown);
    // A row with `lists` drop-down lists at its right end: true from
    // BeginList means its choices are to be given, then EndList.
    void ListRow(Column &column, const char *label, const char *tip, int lists);
    bool BeginList(const char *id, const char *shown);
    void EndList();
    // A bar that opens and closes what is under it.
    void Fold(const char *label, std::string_view right, bool lit, bool &open);
    bool Button(const char *label);
    // A name and how it is with it, green when all is well.
    void Status(std::string_view name, std::string_view how, bool well, std::string_view note = {});

  private:
    // The font's own size, and one unit of the page: 32 units are a row.
    float font_;
    float unit_;
    Im::ImDrawList *draw_;
    // Where the next list of a ListRow goes.
    float listX_{0.0f};
    float listY_{0.0f};

    [[nodiscard]] float Width(std::string_view text, float size) const;
    // Drawn with its middle at `midY`; made smaller where wider than `most`.
    float Text(float x, float midY, std::string_view text, float size, Im::ImU32 colour, float most = 0.0f) const;
    void Icon(float midX, float midY, const char *icon, float size, Im::ImU32 colour) const;
    void Plate(float x, float y, float w, float h, float cut, Im::ImU32 fill, Im::ImU32 line, float thick) const;
    void Fade(float x, float y, float w, float h, Im::ImU32 from, Im::ImU32 to) const;
    // Whether the mouse is over it, or the keyboard is on the last item.
    [[nodiscard]] bool Over(float x, float y, float w, float h) const;
    void Tip(const char *text) const;
};

} // namespace fhu::game::paint
