#include "Theme.h"

#include <wx/config.h>
#include <wx/display.h>
#include <algorithm>
#include <wx/app.h>
#include <array>
#include <functional>

wxDEFINE_EVENT(wxEVT_THEME_CHANGED, wxCommandEvent);

bool Theme::s_dark = false;

void Theme::FitWindow(wxTopLevelWindow* window, const wxSize& minimum)
{
    const wxDisplay display(window->GetParent() ? window->GetParent() : window);
    const wxRect area = display.IsOk() ? display.GetClientArea() : wxGetClientDisplayRect();
    const auto cap = [&](const wxSize& size) {
        return wxSize(std::min(size.x, area.width), std::min(size.y, area.height));
    };
    window->SetMinSize(cap(window->FromDIP(minimum)));
    window->SetSize(cap(window->GetSize()));
}

namespace
{
    struct Palette
    {
        std::array<wxColour, static_cast<std::size_t>(UiColor::Count)> colors;
    };

    // Light palette: the project's original colours, kept pixel-identical so
    // switching back to light mode reproduces the previous appearance.
    const Palette& LightPalette()
    {
        static const Palette p = {{
            wxColour(243, 246, 251), // WindowBg
            wxColour(255, 255, 255), // Surface
            wxColour(251, 252, 254), // CanvasBg
            wxColour(36, 50, 71),    // Text
            wxColour(100, 116, 139), // TextSecondary
            wxColour(111, 126, 148), // TextMuted
            wxColour(220, 228, 239), // Border
            wxColour(229, 235, 244), // GridMinor
            wxColour(198, 211, 228), // GridMajor
            wxColour(53, 120, 229),  // Accent
            wxColour(235, 243, 255), // AccentSoft
            wxColour(35, 91, 160),   // AccentText
            wxColour(53, 120, 229),  // InputPin
            wxColour(225, 92, 99),   // OutputPin
            wxColour(22, 139, 88),   // High
            wxColour(232, 247, 238), // HighSoft
            wxColour(100, 116, 139), // Low
            wxColour(119, 133, 153), // WireLow
            wxColour(244, 248, 255), // ComponentFill
            wxColour(36, 50, 71),    // ComponentBorder
            wxColour(198, 65, 72),   // Error
            wxColour(203, 112, 30),  // Warning
            wxColour(22, 139, 88),   // Success
            wxColour(243, 246, 251), // HeaderBg
            wxColour(255, 255, 255), // CardBg

            wxColour(255, 255, 255), // WfBg
            wxColour(243, 246, 251), // WfHeader
            wxColour(229, 235, 244), // WfGrid
            wxColour(220, 228, 239), // WfGridStrong
            wxColour(238, 242, 248), // WfAlt
            wxColour(22, 139, 88),   // WfSignal
            wxColour(53, 120, 229),  // WfCursorA
            wxColour(203, 112, 30),  // WfCursorB

            wxColour(36, 50, 71),    // CodeText
            wxColour(95, 135, 100),  // CodeComment
            wxColour(52, 92, 198),   // CodeKeyword
            wxColour(151, 83, 177),  // CodeNumber
            wxColour(161, 91, 42),   // CodeString
            wxColour(166, 65, 111),  // CodePreproc
            wxColour(40, 90, 120),   // CodeOperator
            wxColour(130, 143, 162), // CodeLineNo
            wxColour(245, 248, 252), // CodeLineBg
            wxColour(220, 235, 255), // CodeBraceBg
            wxColour(255, 230, 230), // CodeMarkerBg
            wxColour(247, 250, 255), // CodeCaretLine
            wxColour(110, 130, 155), // CodeIndent

            wxColour(30, 75, 174),   // BrandTop
            wxColour(53, 123, 225),  // BrandBottom
            wxColour(72, 125, 211),  // BrandLine
            wxColour(54, 111, 207),  // BrandAccent
            wxColour(198, 225, 255), // BrandSoft
            wxColour(202, 224, 255), // BrandText

            wxColour(225, 239, 255), // TutorialBg
            wxColour(25, 65, 130),   // TutorialText
            wxColour(35, 55, 85),    // TutorialBorder
            wxColour(65, 90, 130),   // TutorialSub
            wxColour(255, 205, 40),  // Spotlight

            wxColour(22, 29, 40),    // PcbBg
            wxColour(190, 200, 216), // PcbText
            wxColour(40, 49, 63),    // PcbGrid
            wxColour(169, 184, 204)  // PcbDim
        }};
        return p;
    }

    // Dark palette: deep navy surfaces, muted grid, bright-but-not-neon accents.
    const Palette& DarkPalette()
    {
        static const Palette p = {{
            wxColour(30, 37, 51),    // WindowBg
            wxColour(41, 50, 68),    // Surface
            wxColour(24, 30, 43),    // CanvasBg
            wxColour(226, 233, 245), // Text
            wxColour(152, 166, 188), // TextSecondary
            wxColour(130, 146, 170), // TextMuted
            wxColour(58, 71, 94),    // Border
            wxColour(44, 55, 74),    // GridMinor
            wxColour(63, 79, 104),   // GridMajor
            wxColour(96, 165, 250),  // Accent
            wxColour(38, 62, 96),    // AccentSoft
            wxColour(130, 188, 255), // AccentText
            wxColour(96, 165, 250),  // InputPin
            wxColour(240, 130, 138), // OutputPin
            wxColour(63, 185, 122),  // High
            wxColour(30, 74, 58),    // HighSoft
            wxColour(138, 153, 176), // Low
            wxColour(126, 142, 166), // WireLow
            wxColour(38, 50, 71),    // ComponentFill
            wxColour(214, 226, 244), // ComponentBorder
            wxColour(235, 108, 116), // Error
            wxColour(226, 155, 76),  // Warning
            wxColour(63, 185, 122),  // Success
            wxColour(36, 45, 62),    // HeaderBg
            wxColour(41, 50, 68),    // CardBg

            wxColour(24, 30, 43),    // WfBg
            wxColour(36, 45, 62),    // WfHeader
            wxColour(44, 55, 74),    // WfGrid
            wxColour(63, 79, 104),   // WfGridStrong
            wxColour(29, 37, 52),    // WfAlt
            wxColour(63, 185, 122),  // WfSignal
            wxColour(96, 165, 250),  // WfCursorA
            wxColour(226, 155, 76),  // WfCursorB

            wxColour(226, 233, 245), // CodeText
            wxColour(126, 166, 132), // CodeComment
            wxColour(122, 176, 255), // CodeKeyword
            wxColour(199, 146, 234), // CodeNumber
            wxColour(224, 160, 104), // CodeString
            wxColour(224, 138, 186), // CodePreproc
            wxColour(133, 193, 220), // CodeOperator
            wxColour(120, 136, 160), // CodeLineNo
            wxColour(36, 45, 62),    // CodeLineBg
            wxColour(48, 76, 116),   // CodeBraceBg
            wxColour(110, 56, 60),   // CodeMarkerBg
            wxColour(35, 48, 70),    // CodeCaretLine
            wxColour(90, 108, 134),  // CodeIndent

            wxColour(28, 52, 104),   // BrandTop
            wxColour(38, 78, 150),   // BrandBottom
            wxColour(86, 138, 220),  // BrandLine
            wxColour(70, 124, 214),  // BrandAccent
            wxColour(70, 104, 156),  // BrandSoft
            wxColour(206, 224, 252), // BrandText

            wxColour(38, 58, 92),    // TutorialBg
            wxColour(176, 208, 255), // TutorialText
            wxColour(58, 82, 120),   // TutorialBorder
            wxColour(140, 174, 222), // TutorialSub
            wxColour(255, 205, 40),  // Spotlight

            wxColour(22, 29, 40),    // PcbBg
            wxColour(190, 200, 216), // PcbText
            wxColour(40, 49, 63),    // PcbGrid
            wxColour(169, 184, 204)  // PcbDim
        }};
        return p;
    }
}

void Theme::Initialize()
{
    bool dark = false;
    if (wxConfigBase* config = wxConfigBase::Get(false))
        config->Read("UI/DarkMode", &dark, false);
    s_dark = dark;
}

bool Theme::IsDark()
{
    return s_dark;
}

void Theme::SetDark(bool dark, bool persist)
{
    if (s_dark == dark)
        return;
    s_dark = dark;
    if (persist)
    {
        if (wxConfigBase* config = wxConfigBase::Get(false))
            config->Write("UI/DarkMode", s_dark);
    }
    NotifyChanged();
}

void Theme::Toggle()
{
    SetDark(!s_dark);
}

wxColour Theme::Get(UiColor id)
{
    const std::size_t index = static_cast<std::size_t>(id);
    const Palette& palette = s_dark ? DarkPalette() : LightPalette();
    return palette.colors[index];
}

std::vector<Theme::Binding>& Theme::Bindings()
{
    static std::vector<Binding> bindings;
    return bindings;
}

void Theme::BindColour(wxWindow* window, UiColor id, bool background)
{
    if (!window) return;
    if (background) window->SetBackgroundColour(Get(id));
    else window->SetForegroundColour(Get(id));
    // Property rows are recycled on every drag and simulation tick.
    auto& bindings = Bindings();
    std::erase_if(bindings, [](const Binding& b) { return !b.window; });
    for (auto& binding : bindings)
    {
        if (binding.window.get() == window && binding.background == background)
        {
            binding.color = id;
            return;
        }
    }
    bindings.push_back({window, id, background});
}

void Theme::BindBg(wxWindow* window, UiColor id)
{
    BindColour(window, id, true);
}

void Theme::BindFg(wxWindow* window, UiColor id)
{
    BindColour(window, id, false);
}

void Theme::NotifyChanged()
{
    for (auto& binding : Bindings())
    {
        wxWindow* window = binding.window;
        if (!window) continue;
        const wxColour color = Get(binding.color);
        if (binding.background)
            window->SetBackgroundColour(color);
        else
            window->SetForegroundColour(color);
        window->Refresh();
    }

    // Repaint every top-level window and its children so custom-drawn canvases
    // pick up the new palette on their next OnPaint, and notify widgets that
    // need an explicit restyle (styled text control, tree control, ...).
    std::function<void(wxWindow*)> refreshTree = [&](wxWindow* window)
    {
        if (!window) return;
        window->Refresh();
        wxCommandEvent event(wxEVT_THEME_CHANGED);
        wxPostEvent(window, event);
        for (wxWindow* child : window->GetChildren())
            refreshTree(child);
    };
    for (wxWindow* top : wxTopLevelWindows)
        refreshTree(top);
}
