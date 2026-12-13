#pragma once

#include "MainFrame.h"
#include "MenuBar.h"
#include "Canvas.h"
#include "AndGate.h"
#include <wx/toolbar.h>
#include <wx/log.h>
#include <memory>
#include <stdexcept>

// Verifies that the toolbar exposes working clockwise/counter-clockwise
// rotation buttons and that clicking them actually rotates the selected
// component on the canvas.
struct RotationButtonRegressionAccess
{
    static void Require(bool value, const char* message)
    {
        if (!value) throw std::runtime_error(std::string("rotation buttons: ") + message);
    }

    static void Run()
    {
        wxLogNull quiet;
        auto frame = std::make_unique<MainFrame>();
        wxToolBar* toolbar = frame->GetToolBar();
        Require(toolbar != nullptr, "main window has a toolbar");

        const int ids[2] = { ID_COMPONENT_ROTATE_CW, ID_COMPONENT_ROTATE_CCW };
        for (int id : ids)
        {
            auto* tool = toolbar->FindById(id);
            Require(tool != nullptr, "toolbar has a rotation tool");
            Require(tool->GetBitmap().IsOk(), "rotation tool has a valid icon");
        }

        auto* canvas = frame->GetCanvas();
        Require(canvas != nullptr, "main window exposes the canvas");

        // Place one gate and select it so rotation buttons are enabled.
        canvas->ClearDocument();
        std::unique_ptr<Component> gate(new AndGate(2));
        canvas->m_components.push_back({ gate.release(), 300, 140, 1 });
        canvas->m_selectedIndex = 0;
        Require(canvas->HasSelectedComponent(), "placed gate is selected");

        // wxEVT_TOOL is defined as wxEVT_MENU in wxWidgets, so a menu command
        // event with the toolbar id reaches the very handler the toolbar click
        // uses. This exercises the same code path as an actual button click.
        const auto fire = [&](int id) {
            wxCommandEvent event(wxEVT_MENU, id);
            event.SetEventObject(frame.get());
            frame->GetEventHandler()->ProcessEvent(event);
        };

        Require(canvas->GetSelectedRotation() == 0, "gate starts at 0 degrees");
        fire(ID_COMPONENT_ROTATE_CW);
        Require(canvas->GetSelectedRotation() == 90, "clockwise button rotates 90 degrees");
        fire(ID_COMPONENT_ROTATE_CW);
        Require(canvas->GetSelectedRotation() == 180, "clockwise button keeps rotating forward");
        fire(ID_COMPONENT_ROTATE_CCW);
        Require(canvas->GetSelectedRotation() == 90, "counter-clockwise button rotates back");
        fire(ID_COMPONENT_ROTATE_CCW);
        fire(ID_COMPONENT_ROTATE_CCW);
        Require(canvas->GetSelectedRotation() == 270, "counter-clockwise button wraps through 0");
    }
};
