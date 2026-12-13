#pragma once

#include <wx/wx.h>
#include <functional>

wxToolBar* CreateMainToolBar(wxFrame* frame, std::function<void(const wxString&)> selectionCallback = {});
void UpdateMainToolBarSelection(wxToolBar* toolbar, const wxString& type);
void UpdateMainToolBarSelectionHighlight(wxToolBar* toolbar, bool highlight);
wxBitmap CreatePortToolBitmap(const wxSize& size, bool input);
