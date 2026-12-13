#pragma once

#include <wx/splitter.h>
#include <wx/dc.h>
#include "Theme.h"

// wxSplitterWindow paints its sash through wxRendererNative, which ignores
// SetBackgroundColour and stays light in dark mode. Draw the sash ourselves
// with the theme border colour so the divider matches the rest of the UI.
class ThemedSplitter : public wxSplitterWindow
{
public:
    ThemedSplitter(wxWindow* parent, long style = wxSP_LIVE_UPDATE)
        : wxSplitterWindow(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, style)
    {
    }

protected:
    void DrawSash(wxDC& dc) override
    {
        if (!IsSplit() || IsSashInvisible())
        {
            wxSplitterWindow::DrawSash(dc);
            return;
        }

        const wxSize client = GetClientSize();
        const int pos = GetSashPosition();
        const int width = GetSashSize();
        if (width <= 0) return;

        const wxColour sash = Theme::Get(UiColor::Border);
        if (GetSplitMode() == wxSPLIT_VERTICAL)
        {
            dc.SetPen(*wxTRANSPARENT_PEN);
            dc.SetBrush(wxBrush(sash));
            dc.DrawRectangle(pos, 0, width, client.y);
        }
        else
        {
            dc.SetPen(*wxTRANSPARENT_PEN);
            dc.SetBrush(wxBrush(sash));
            dc.DrawRectangle(0, pos, client.x, width);
        }
    }
};
