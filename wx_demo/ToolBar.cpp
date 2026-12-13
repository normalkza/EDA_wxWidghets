
#include "Theme.h"
#include "SelectionState.h" 
#include "ToolBar.h"
#include "MenuBar.h"
#include <wx/stdpaths.h>
#include <wx/filename.h>
#include <wx/dcmemory.h>
#include <algorithm>
#include <vector>
#include <cmath>


// 自定义工具 ID
enum {
    ID_TB_SELECT = wxID_HIGHEST + 1,
    ID_TB_WIRE,
    ID_TB_TEXT,
    ID_TB_INPUT,
    ID_TB_OUTPUT,
    ID_TB_AND,
    ID_TB_OR,
    ID_TB_NOT,
    ID_TB_NAND,
    ID_TB_NOR,
    ID_TB_XOR,
    ID_TB_DELETE
};

//用一个函数来获取资源文件的路径
namespace
{
    wxString ResPath(const wxString& file)
    {
        wxFileName fn(wxStandardPaths::Get().GetExecutablePath());
        fn.AppendDir("res");
        fn.SetFullName(file);
        return fn.GetFullPath();
    }

    // The monochrome PNG icons are black strokes on white. Recolour the
    // strokes with the active theme's text colour and make the white paper
    // transparent, so the icon stays legible on both light and dark bars.
    wxImage TintMonoIcon(wxImage image, const wxColour& ink)
    {
        if (!image.HasAlpha()) image.InitAlpha();
        const int w = image.GetWidth();
        const int h = image.GetHeight();
        for (int y = 0; y < h; ++y)
        {
            for (int x = 0; x < w; ++x)
            {
                const int lightness = (image.GetRed(x, y) + image.GetGreen(x, y) + image.GetBlue(x, y)) / 3;
                image.SetRGB(x, y, ink.Red(), ink.Green(), ink.Blue());
                image.SetAlpha(x, y, static_cast<unsigned char>(255 - lightness));
            }
        }
        return image;
    }

    // 绘制顺时针/逆时针旋转图标：加粗的圆环形箭头，缺口留在右侧，
    // 箭头指向旋转方向。按“黑墨白底”绘制后再交给 TintMonoIcon 上色，
    // 这样线条深浅和现有 delete.png 等工具图标保持一致。
    wxBitmap CreateRotateIcon(const wxSize& size, bool clockwise, const wxColour& ink)
    {
        constexpr int scale = 4;
        const wxSize renderSize(std::max(1, size.x) * scale, std::max(1, size.y) * scale);
        wxBitmap bitmap(renderSize);
        {
            wxMemoryDC dc(bitmap);
            dc.SetBackground(*wxWHITE_BRUSH);
            dc.Clear();
            dc.SetPen(wxPen(*wxBLACK, 1));
            dc.SetBrush(*wxBLACK_BRUSH);

            const double cx = renderSize.x / 2.0;
            const double cy = renderSize.y / 2.0;
            const double extent = std::min(renderSize.x, renderSize.y);
            const double radius = extent * 0.29;
            const double halfWidth = extent * 0.056;

            // 屏幕坐标 y 向下，角度顺时针递增。顺时针从 35° 走到 315°，
            // 逆时针从 145° 反向走到 -135°，二者互为镜像。
            const double startDeg = clockwise ? 35.0 : 145.0;
            const double arrowDeg = clockwise ? 315.0 : -135.0;
            // 圆弧在箭头前提前收住，留一点白边让箭头形状更清楚。
            const double arcEndDeg = arrowDeg - (clockwise ? 12.0 : -12.0);
            const double sweepDeg = arcEndDeg - startDeg;
            const double rad = 3.141592653589793 / 180.0;
            const int steps = 72;

            std::vector<wxPoint> outline;
            outline.reserve((steps + 1) * 2);
            for (int i = 0; i <= steps; ++i)
            {
                const double a = (startDeg + sweepDeg * i / steps) * rad;
                outline.push_back(wxPoint(
                    static_cast<int>(cx + (radius + halfWidth) * std::cos(a)),
                    static_cast<int>(cy + (radius + halfWidth) * std::sin(a))));
            }
            for (int i = steps; i >= 0; --i)
            {
                const double a = (startDeg + sweepDeg * i / steps) * rad;
                outline.push_back(wxPoint(
                    static_cast<int>(cx + (radius - halfWidth) * std::cos(a)),
                    static_cast<int>(cy + (radius - halfWidth) * std::sin(a))));
            }
            dc.DrawPolygon(static_cast<int>(outline.size()), outline.data());

            // 圆弧起点做圆头收尾，比平口更耐看。
            const double startRad = startDeg * rad;
            dc.DrawCircle(static_cast<int>(cx + radius * std::cos(startRad)),
                static_cast<int>(cy + radius * std::sin(startRad)),
                static_cast<int>(halfWidth));

            // 终点接一个实心三角箭头，尖端沿圆弧切线方向。
            const double endRad = arrowDeg * rad;
            const double bx = cx + radius * std::cos(endRad);
            const double by = cy + radius * std::sin(endRad);
            const double tx = clockwise ? -std::sin(endRad) : std::sin(endRad);
            const double ty = clockwise ? std::cos(endRad) : -std::cos(endRad);
            const double px = -ty;
            const double py = tx;
            const double arrowHalf = halfWidth * 2.15;
            const wxPoint arrow[3] = {
                wxPoint(static_cast<int>(bx + tx * halfWidth * 3.0),
                        static_cast<int>(by + ty * halfWidth * 3.0)),
                wxPoint(static_cast<int>(bx - tx * halfWidth * 0.6 + px * arrowHalf),
                        static_cast<int>(by - ty * halfWidth * 0.6 + py * arrowHalf)),
                wxPoint(static_cast<int>(bx - tx * halfWidth * 0.6 - px * arrowHalf),
                        static_cast<int>(by - ty * halfWidth * 0.6 - py * arrowHalf))
            };
            dc.DrawPolygon(3, arrow);
        }
        wxImage image = TintMonoIcon(bitmap.ConvertToImage(), ink);
        image.Rescale(std::max(1, size.x), std::max(1, size.y), wxIMAGE_QUALITY_HIGH);
        return wxBitmap(image);
    }

}

wxBitmap CreatePortToolBitmap(const wxSize& size, bool input)
{
    // 同一组几何比例同时用于工具栏和树状元件库；输入为方框、输出为圆形，节点贴在轮廓边上。
    constexpr int scale = 3;
    const wxSize renderSize(std::max(1, size.x) * scale, std::max(1, size.y) * scale);
    wxBitmap bitmap(renderSize);
    const wxColour paper = Theme::Get(UiColor::Surface);
    {
        wxMemoryDC dc(bitmap);
        dc.SetBackground(wxBrush(paper));
        dc.Clear();
        const int side = std::max(8, std::min(renderSize.x, renderSize.y) * 3 / 4);
        const int left = (renderSize.x - side) / 2;
        const int top = (renderSize.y - side) / 2;
        const wxColour terminal = input ? Theme::Get(UiColor::InputPin) : Theme::Get(UiColor::OutputPin);
        dc.SetPen(wxPen(terminal, std::max(2, side / 20)));
        dc.SetBrush(wxBrush(paper));
        if (input)
            dc.DrawRoundedRectangle(left, top, side, side, std::max(3, side * 6 / 40));
        else
            dc.DrawCircle(left + side / 2, top + side / 2, side / 2);
        dc.SetTextForeground(Theme::Get(UiColor::Text));
        dc.SetFont(wxFont(wxFontInfo(wxSize(0, side * 19 / 40))
            .FaceName(wxT("Microsoft YaHei UI")).Bold()));
        dc.DrawLabel(wxT("0"), wxRect(left, top, side, side), wxALIGN_CENTER);
        dc.SetPen(wxPen(terminal, 1));
        dc.SetBrush(wxBrush(terminal));
        dc.DrawCircle(input ? left + side : left, top + side / 2, std::max(3, side * 3 / 40));
    }
    wxImage image = bitmap.ConvertToImage();
    image.Rescale(std::max(1, size.x), std::max(1, size.y), wxIMAGE_QUALITY_HIGH);
    return wxBitmap(image);
}

// wxMSW 原生工具栏的文字颜色不受 SetForegroundColour 控制，因此把标签
// 直接画进位图：图标与文字都从 Theme 取色，切换主题时整批重建。
class ActiveToolBar : public wxToolBar
{
public:
    explicit ActiveToolBar(wxFrame* frame)
        : wxToolBar(frame, wxID_ANY, wxDefaultPosition, wxDefaultSize,
            wxTB_HORIZONTAL | wxTB_FLAT | wxTB_NODIVIDER | wxBORDER_NONE)
    {
        Theme::BindBg(this, UiColor::Surface);
        Theme::BindFg(this, UiColor::Text);
        SetFont(wxFont(wxFontInfo(9).FaceName(wxT("Microsoft YaHei UI"))));
        SetToolBitmapSize(FromDIP(wxSize(44, 50)));
        SetMargins(FromDIP(6), FromDIP(4));
        SetToolPacking(FromDIP(2));
        SetToolSeparation(FromDIP(6));
        Bind(wxEVT_THEME_CHANGED, [this](wxCommandEvent&) { RebuildIcons(); });
    }

    void AddChoice(int id, const wxString& label, const wxString& file,
        const wxString& type)
    {
        Choice choice{ id, label, file, type, wxNullBitmap, wxNullBitmap, false };
        choice.normal = BuildBitmap(choice, false);
        choice.active = BuildBitmap(choice, true);
        AddCheckTool(id, label, choice.normal, wxNullBitmap, label);
        m_choices.push_back(choice);
    }

    // 旋转是即时动作按钮（不是可选工具），用普通 tool 而非 check tool。
    void AddAction(int id, const wxString& label, bool clockwise)
    {
        Action action{ id, label, clockwise, wxNullBitmap, false };
        action.bitmap = BuildActionBitmap(action);
        AddTool(id, label, action.bitmap, label);
        m_actions.push_back(action);
    }

    // 有元件被选中时，旋转/删除按钮用强调色显示“当前可用”。
    void SetSelectionHighlight(bool highlight)
    {
        bool changed = false;
        for (auto& action : m_actions)
        {
            if (action.highlighted == highlight) continue;
            action.highlighted = highlight;
            action.bitmap = BuildActionBitmap(action);
            SetToolNormalBitmap(action.id, action.bitmap);
            changed = true;
        }
        for (auto& choice : m_choices)
        {
            if (choice.type != "DELETE" || choice.highlighted == highlight) continue;
            choice.highlighted = highlight;
            choice.normal = BuildBitmap(choice, false);
            choice.active = BuildBitmap(choice, true);
            const bool selected = choice.type == m_selectedType;
            SetToolNormalBitmap(choice.id, selected ? choice.active : choice.normal);
            changed = true;
        }
        if (changed) Refresh(false);
    }

    void SelectTool(const wxString& type)
    {
        m_selectedType = type;
        for (const auto& choice : m_choices)
        {
            const bool selected = choice.type == type;
            // 点击 check tool 会先切换原生状态，所以每次重新统一状态及位图。
            ToggleTool(choice.id, selected);
            SetToolNormalBitmap(choice.id, selected ? choice.active : choice.normal);
        }
        Refresh(false);
    }

private:
    struct Choice
    {
        int id;
        wxString label;
        wxString file;
        wxString type;
        wxBitmap normal;
        wxBitmap active;
        bool highlighted;
    };

    struct Action
    {
        int id;
        wxString label;
        bool clockwise;
        wxBitmap bitmap;
        bool highlighted;
    };

    void DrawToolLabel(wxDC& dc, const wxString& label, const wxSize& size) const
    {
        // 所有工具按钮共用同一套字体和位置，避免旋转按钮文字看起来不一致。
        dc.SetTextForeground(Theme::Get(UiColor::Text));
        dc.SetFont(wxFont(wxFontInfo(9).FaceName(wxT("Microsoft YaHei UI"))));
        dc.DrawLabel(label, wxRect(0, FromDIP(30), size.x, FromDIP(18)), wxALIGN_CENTER);
    }

    wxBitmap BuildBitmap(const Choice& choice, bool active) const
    {
        const wxSize size = GetToolBitmapSize();
        const int iconSize = FromDIP(24);
        const int iconX = (size.x - iconSize) / 2;
        const int iconY = FromDIP(2);
        const bool port = choice.type == "INPUT" || choice.type == "OUTPUT";
        // 删除图标始终用红色；选中元件时其余工具图标变强调色。
        const wxColour ink = choice.type == "DELETE"
            ? Theme::Get(UiColor::Error)
            : (choice.highlighted ? Theme::Get(UiColor::Accent)
                                  : Theme::Get(UiColor::Text));

        wxImage icon;
        if (port)
            icon = CreatePortToolBitmap(wxSize(iconSize, iconSize),
                choice.type == "INPUT").ConvertToImage();
        else
            icon.LoadFile(ResPath(choice.file), wxBITMAP_TYPE_PNG);
        if (icon.IsOk())
        {
            icon.Rescale(iconSize, iconSize, wxIMAGE_QUALITY_HIGH);
            if (!port) icon = TintMonoIcon(icon, ink);
        }

        wxBitmap bitmap(size);
        {
            wxMemoryDC dc(bitmap);
            dc.SetBackground(wxBrush(active ? Theme::Get(UiColor::AccentSoft)
                                            : Theme::Get(UiColor::Surface)));
            dc.Clear();
            if (active)
            {
                dc.SetPen(wxPen(Theme::Get(UiColor::Accent), FromDIP(2)));
                dc.SetBrush(wxBrush(Theme::Get(UiColor::AccentSoft)));
                const int border = FromDIP(2);
                dc.DrawRoundedRectangle(border, border,
                    size.x - border * 2, size.y - border * 2, FromDIP(5));
            }
            if (icon.IsOk()) dc.DrawBitmap(wxBitmap(icon), iconX, iconY, true);
            DrawToolLabel(dc, choice.label, size);
        }
        return bitmap;
    }

    wxBitmap BuildActionBitmap(const Action& action) const
    {
        const wxSize size = GetToolBitmapSize();
        const int iconSize = FromDIP(24);
        const int iconX = (size.x - iconSize) / 2;
        const int iconY = FromDIP(2);
        const wxColour ink = action.highlighted ? Theme::Get(UiColor::Accent)
                                                : Theme::Get(UiColor::Text);

        wxBitmap bitmap(size);
        {
            wxMemoryDC dc(bitmap);
            dc.SetBackground(wxBrush(Theme::Get(UiColor::Surface)));
            dc.Clear();
            // 有选中元件时只把箭头染成强调色，不加底色或边框。
            dc.DrawBitmap(CreateRotateIcon(wxSize(iconSize, iconSize), action.clockwise, ink),
                iconX, iconY, true);
            DrawToolLabel(dc, action.label, size);
        }
        return bitmap;
    }

    void RebuildIcons()
    {
        for (auto& choice : m_choices)
        {
            choice.normal = BuildBitmap(choice, false);
            choice.active = BuildBitmap(choice, true);
            SetToolNormalBitmap(choice.id, choice.normal);
        }
        for (auto& action : m_actions)
        {
            action.bitmap = BuildActionBitmap(action);
            SetToolNormalBitmap(action.id, action.bitmap);
        }
        SelectTool(m_selectedType);
    }

    std::vector<Choice> m_choices;
    std::vector<Action> m_actions;
    wxString m_selectedType;
};

void UpdateMainToolBarSelection(wxToolBar* toolbar, const wxString& type)
{
    if (toolbar) static_cast<ActiveToolBar*>(toolbar)->SelectTool(type);
}

void UpdateMainToolBarSelectionHighlight(wxToolBar* toolbar, bool highlight)
{
    if (toolbar) static_cast<ActiveToolBar*>(toolbar)->SetSelectionHighlight(highlight);
}

wxToolBar* CreateMainToolBar(wxFrame* frame, std::function<void(const wxString&)> selectionCallback)
{
    auto* toolBar = new ActiveToolBar(frame);
    toolBar->AddChoice(ID_TB_SELECT, wxT("选择"), "select.png", "");
    toolBar->AddChoice(ID_TB_WIRE, wxT("连线"), "wire.png", "WIRE");
    toolBar->AddChoice(ID_TB_TEXT, wxT("文字"), "text.png", "TEXT");
    toolBar->AddSeparator();
    toolBar->AddChoice(ID_TB_INPUT, wxT("输入"), "input.png", "INPUT");
    toolBar->AddChoice(ID_TB_OUTPUT, wxT("输出"), "output.png", "OUTPUT");
    toolBar->AddSeparator();
    toolBar->AddChoice(ID_TB_AND, wxT("与门"), "and.png", "AND");
    toolBar->AddChoice(ID_TB_OR, wxT("或门"), "or.png", "OR");
    toolBar->AddChoice(ID_TB_NOT, wxT("非门"), "not.png", "NOT");
    toolBar->AddChoice(ID_TB_NAND, wxT("与非"), "nand.png", "NAND");
    toolBar->AddChoice(ID_TB_NOR, wxT("或非"), "nor.png", "NOR");
    toolBar->AddChoice(ID_TB_XOR, wxT("异或"), "xor.png", "XOR");
    toolBar->AddSeparator();
    toolBar->AddAction(ID_COMPONENT_ROTATE_CW, wxT("顺时针"), true);
    toolBar->AddAction(ID_COMPONENT_ROTATE_CCW, wxT("逆时针"), false);
    toolBar->AddSeparator();
    toolBar->AddChoice(ID_TB_DELETE, wxT("删除"), "delete.png", "DELETE");
    toolBar->Realize();
    toolBar->SelectTool(g_selectedType);

    frame->Bind(wxEVT_TOOL, [toolBar, selectionCallback](wxCommandEvent& e) {
        switch (e.GetId()) {
        case ID_TB_SELECT: g_selectedType = "";       break;
        case ID_TB_WIRE:   g_selectedType = "WIRE";   break;
        case ID_TB_TEXT:   g_selectedType = "TEXT";   break;
        case ID_TB_INPUT:  g_selectedType = "INPUT";  break;
        case ID_TB_OUTPUT: g_selectedType = "OUTPUT"; break;
        case ID_TB_AND:    g_selectedType = "AND";    break;
        case ID_TB_OR:     g_selectedType = "OR";     break;
        case ID_TB_NOT:    g_selectedType = "NOT";    break;
        case ID_TB_NAND:   g_selectedType = "NAND";   break;
        case ID_TB_NOR:    g_selectedType = "NOR";    break;
        case ID_TB_XOR:    g_selectedType = "XOR";    break;
        case ID_TB_DELETE: g_selectedType = "DELETE"; break;
        default: e.Skip(); return;
        }
        toolBar->SelectTool(g_selectedType);
        if (selectionCallback) selectionCallback(g_selectedType);
    });
    return toolBar;
}
