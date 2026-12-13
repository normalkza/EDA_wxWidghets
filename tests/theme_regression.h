#pragma once

#include "Theme.h"
#include <wx/config.h>
#include <stdexcept>
#include <string>

namespace ThemeRegression
{
inline void Require(bool condition, const char* message)
{
    if (!condition) throw std::runtime_error(std::string("theme: ") + message);
}

inline void Run()
{
    // Every semantic slot must resolve to a usable colour in both palettes.
    for (int i = 0; i < static_cast<int>(UiColor::Count); ++i)
    {
        const UiColor id = static_cast<UiColor>(i);
        Require(Theme::Get(id).IsOk(), "all semantic colours are valid");
    }

    const bool original = Theme::IsDark();

    Theme::SetDark(false, false);
    Require(!Theme::IsDark(), "light mode toggles off");
    const wxColour lightBg = Theme::Get(UiColor::WindowBg);
    const wxColour lightText = Theme::Get(UiColor::Text);
    const wxColour lightHigh = Theme::Get(UiColor::High);
    const wxColour lightCanvas = Theme::Get(UiColor::CanvasBg);

    Theme::SetDark(true, false);
    Require(Theme::IsDark(), "dark mode toggles on");
    const wxColour darkBg = Theme::Get(UiColor::WindowBg);
    const wxColour darkText = Theme::Get(UiColor::Text);
    const wxColour darkHigh = Theme::Get(UiColor::High);
    const wxColour darkCanvas = Theme::Get(UiColor::CanvasBg);

    // Core palette roles must visibly differ between the two modes.
    Require(lightBg != darkBg, "window background differs across modes");
    Require(lightText != darkText, "text colour differs across modes");
    Require(lightHigh != darkHigh, "logic-high colour differs across modes");
    Require(lightCanvas != darkCanvas, "canvas background differs across modes");
    Require(darkBg.Red() < darkText.Red(), "dark mode uses light text on dark background");

    // Persistence: writing the preference is visible through wxConfig.
    Theme::SetDark(true, true);
    if (wxConfigBase* config = wxConfigBase::Get(false))
    {
        bool stored = false;
        config->Read("UI/DarkMode", &stored, false);
        Require(stored, "dark mode preference is persisted");
    }

    // Toggle() flips the current mode.
    Theme::SetDark(false, false);
    Theme::Toggle();
    Require(Theme::IsDark(), "Toggle flips to dark");
    Theme::Toggle();
    Require(!Theme::IsDark(), "Toggle flips back to light");

    // Restore the caller's original state without touching persistence.
    Theme::SetDark(original, false);
}
}
