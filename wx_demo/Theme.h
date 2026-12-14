#pragma once

#include <wx/wx.h>
#include <wx/weakref.h>
#include <vector>
#include <utility>

wxDECLARE_EVENT(wxEVT_THEME_CHANGED, wxCommandEvent);

// Semantic colour identifiers. Every panel asks the Theme for these instead of
// hard-coding RGB triples, so a single toggle can switch the whole application.
enum class UiColor
{
    WindowBg,
    Surface,
    CanvasBg,
    Text,
    TextSecondary,
    TextMuted,
    Border,
    GridMinor,
    GridMajor,
    Accent,
    AccentSoft,
    AccentText,
    InputPin,
    OutputPin,
    High,
    HighSoft,
    Low,
    WireLow,
    ComponentFill,
    ComponentBorder,
    Error,
    Warning,
    Success,
    HeaderBg,
    CardBg,

    WfBg,
    WfHeader,
    WfGrid,
    WfGridStrong,
    WfAlt,
    WfSignal,
    WfCursorA,
    WfCursorB,

    CodeText,
    CodeComment,
    CodeKeyword,
    CodeNumber,
    CodeString,
    CodePreproc,
    CodeOperator,
    CodeLineNo,
    CodeLineBg,
    CodeBraceBg,
    CodeMarkerBg,
    CodeCaretLine,
    CodeIndent,

    BrandTop,
    BrandBottom,
    BrandLine,
    BrandAccent,
    BrandSoft,
    BrandText,

    TutorialBg,
    TutorialText,
    TutorialBorder,
    TutorialSub,
    Spotlight,

    PcbBg,
    PcbText,
    PcbGrid,
    PcbDim,

    Count
};

class Theme
{
public:
    // Load the persisted preference. Call once from the application's OnInit.
    static void Initialize();

    static void FitWindow(wxTopLevelWindow* window, const wxSize& minimum);
    static bool IsDark();
    static void SetDark(bool dark, bool persist = true);
    static void Toggle();

    // Resolve a semantic colour under the active palette.
    static wxColour Get(UiColor id);

    // Remember a window's background/foreground so the palette switch can
    // re-apply it automatically without every panel implementing its own handler.
    static void BindBg(wxWindow* window, UiColor id);
    static void BindFg(wxWindow* window, UiColor id);

    // Re-apply every bound colour, refresh all windows, and broadcast the
    // change so special widgets (e.g. the Verilog editor) can restyle themselves.
    static void NotifyChanged();

private:
    struct Binding
    {
        wxWeakRef<wxWindow> window;
        UiColor color;
        bool background;
    };

    static std::vector<Binding>& Bindings();
    static void BindColour(wxWindow* window, UiColor id, bool background);
    static bool s_dark;
};
