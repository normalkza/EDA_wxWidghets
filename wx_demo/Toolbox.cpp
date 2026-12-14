#include "Theme.h"
#include "Toolbox.h"
#include "SelectionState.h"
#include "ToolBar.h"
#include "ComponentRegistry.h"

#include <wx/stdpaths.h>
#include <wx/filename.h>
#ifdef __WXMSW__
#include <wx/msw/wrapwin.h>
#include <commctrl.h>
#endif

// 活动工具独立于键盘焦点；画布获得焦点后仍然保留粗边框。
class ActiveToolTree : public wxTreeCtrl
{
public:
    explicit ActiveToolTree(wxWindow* parent)
        : wxTreeCtrl(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize,
            wxTR_HAS_BUTTONS | wxTR_HIDE_ROOT | wxTR_NO_LINES | wxTR_LINES_AT_ROOT | wxTR_SINGLE | wxBORDER_NONE)
    {
        Theme::BindBg(this, UiColor::Surface);
        Theme::BindFg(this, UiColor::Text);
        SetFont(wxFont(wxFontInfo(9).FaceName(wxT("Microsoft YaHei UI"))));
        SetIndent(FromDIP(16));
        SetSpacing(FromDIP(6));
    }

    void SetActiveItem(const wxTreeItemId& item)
    {
        if (m_activeItem == item) return;
        if (m_activeItem.IsOk())
        {
            SetItemBold(m_activeItem, false);
            SetItemBackgroundColour(m_activeItem, GetBackgroundColour());
            SetItemTextColour(m_activeItem, GetForegroundColour());
        }
        m_activeItem = item;
        if (item.IsOk())
        {
            SetItemBold(item, true);
            SetItemBackgroundColour(item, Theme::Get(UiColor::AccentSoft));
            SetItemTextColour(item, Theme::Get(UiColor::Accent));
        }
        Refresh(false);
    }

#ifdef __WXMSW__
    bool MSWOnNotify(int idCtrl, WXLPARAM lParam, WXLPARAM* result) override
    {
        const bool handled = wxTreeCtrl::MSWOnNotify(idCtrl, lParam, result);
        const auto* header = reinterpret_cast<const NMHDR*>(lParam);
        if (header->code != NM_CUSTOMDRAW) return handled;
        const auto* draw = reinterpret_cast<const NMTVCUSTOMDRAW*>(lParam);
        if (draw->nmcd.dwDrawStage == CDDS_PREPAINT)
        {
            *result |= CDRF_NOTIFYPOSTPAINT;
            return true;
        }
        if (draw->nmcd.dwDrawStage == CDDS_POSTPAINT && m_activeItem.IsOk())
        {
            wxRect rect;
            if (GetBoundingRect(m_activeItem, rect, true))
            {
                rect.Inflate(FromDIP(4), 0);
                const HDC hdc = draw->nmcd.hdc;
                const int saved = SaveDC(hdc);
                const HPEN pen = CreatePen(PS_SOLID, FromDIP(2), RGB(53, 120, 229));
                SelectObject(hdc, pen);
                SelectObject(hdc, GetStockObject(HOLLOW_BRUSH));
                Rectangle(hdc, rect.x, rect.y + 1, rect.GetRight() + 1, rect.GetBottom());
                RestoreDC(hdc, saved);
                DeleteObject(pen);
            }
            *result = CDRF_DODEFAULT;
            return true;
        }
        return handled;
    }
#endif

private:
    wxTreeItemId m_activeItem;
};

namespace
{
    wxString ResPath(const wxString& file)
    {
        wxFileName fn(wxStandardPaths::Get().GetExecutablePath());
        fn.AppendDir("res");
        fn.SetFullName(file);
        return fn.GetFullPath();
    }
}

Toolbox::Toolbox(wxWindow* parent)
    : wxPanel(parent, wxID_ANY)
{
    Theme::BindBg(this, UiColor::Surface);
    Theme::BindFg(this, UiColor::Text);
    SetFont(wxFont(wxFontInfo(9).FaceName(wxT("Microsoft YaHei UI"))));

    m_imageList = new wxImageList(16, 16, true);
    LoadIcons();

    m_treeCtrl = new ActiveToolTree(this);

    m_treeCtrl->AssignImageList(m_imageList);
    m_filter = new wxTextCtrl(this, wxID_ANY, wxEmptyString, wxDefaultPosition, wxDefaultSize, wxTE_PROCESS_ENTER);
    m_filter->SetHint(wxS("搜索元件    Ctrl+F"));
    Theme::BindBg(m_filter, UiColor::Surface);
    Theme::BindFg(m_filter, UiColor::Text);
    m_filter->Bind(wxEVT_TEXT, [this](wxCommandEvent&) { BuildTree(); });
    m_filter->Bind(wxEVT_TEXT_ENTER, [this](wxCommandEvent&) {
        if (m_tools.empty()) return;
        auto first = m_tools.front();
        const auto name = m_filter->GetValue().Trim().Trim(false).Upper();
        for (const auto& tool : m_tools)
            if (tool.first == name || m_treeCtrl->GetItemText(tool.second) == name)
            { first = tool; break; }
        g_selectedType = first.first;
        SelectTool(first.first);
        if (m_selectionCallback) m_selectionCallback(first.first);
        m_treeCtrl->SetFocus();
    });
    m_filter->Bind(wxEVT_CHAR_HOOK, [this](wxKeyEvent& event) {
        if (event.GetKeyCode() == WXK_ESCAPE) m_filter->Clear();
        else event.Skip();
    });
    m_treeCtrl->Bind(wxEVT_TREE_SEL_CHANGED, &Toolbox::OnTreeSelect, this);
    Bind(wxEVT_THEME_CHANGED, [this](wxCommandEvent&) { BuildTree(); });
    BuildTree();

    auto* title = new wxStaticText(this, wxID_ANY, wxT("元件库"));
    title->SetFont(wxFont(wxFontInfo(10).FaceName(wxT("Microsoft YaHei UI")).Bold()));
    auto* divider = new wxPanel(this, wxID_ANY,
        wxDefaultPosition, wxSize(-1, FromDIP(1)));
    Theme::BindBg(divider, UiColor::Border);

    wxBoxSizer* sizer = new wxBoxSizer(wxVERTICAL);
    auto* header = new wxBoxSizer(wxHORIZONTAL);
    header->Add(title, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(12));
    header->Add(m_filter, 1, wxALIGN_CENTER_VERTICAL);
    sizer->Add(header, 0, wxEXPAND | wxALL, FromDIP(10));
    sizer->Add(divider, 0, wxEXPAND);
    sizer->Add(m_treeCtrl, 1, wxEXPAND | wxALL, FromDIP(8));
    this->SetSizer(sizer);
}

void Toolbox::SelectTool(const wxString& type)
{
    if (!IsToolAvailable(type)) return;
    m_selectedType = type;
    wxTreeItemId item;
    for (const auto& tool : m_tools)
    {
        if (tool.first != type) continue;
        if (!item.IsOk()) item = tool.second;
        if (tool.second == m_treeCtrl->GetSelection())
        {
            item = tool.second;
            break;
        }
    }
    m_treeCtrl->SetActiveItem(item);
    if (!item.IsOk()) { m_treeCtrl->Unselect(); return; }
    m_syncingSelection = true;
    if (m_treeCtrl->GetSelection() != item) m_treeCtrl->SelectItem(item);
    m_treeCtrl->EnsureVisible(item);
    m_syncingSelection = false;
}

bool Toolbox::IsToolAvailable(const wxString& type) const
{
    if (type.IsEmpty() || type == "TEXT" || type == "DELETE" || type == "WIRE") return true;
    const auto* definition = ComponentRegistry::Find(type.ToStdString(wxConvUTF8));
    return definition && definition->IsAvailable();
}

void Toolbox::OnTreeSelect(wxTreeEvent& event)
{
    if (m_syncingSelection) return;
    const wxTreeItemId item = event.GetItem();
    for (const auto& tool : m_tools)
    {
        if (tool.second != item) continue;
        if (!IsToolAvailable(tool.first)) return;
        g_selectedType = tool.first;
        SelectTool(g_selectedType);
        if (m_selectionCallback) m_selectionCallback(g_selectedType);
        return;
    }
    // 浏览分类时保留当前工具，只有点击工具节点才切换模式。
}

void Toolbox::AppendTool(const wxTreeItemId& parent, const wxString& label,
    int image, const wxString& type)
{
    const auto item = m_treeCtrl->AppendItem(parent, label, image, image);
    m_tools.emplace_back(type, item);
}
void Toolbox::LoadIcons()
{
    auto Load = [&](const wxString& name) -> int {
        wxString path = ResPath(wxString::Format(wxT("%s.png"), name));
        wxImage img;
        if (img.LoadFile(path, wxBITMAP_TYPE_PNG)) {
            img.Rescale(16, 16, wxIMAGE_QUALITY_HIGH);
            return m_imageList->Add(wxBitmap(img));
        }
        return -1;
        };

    m_imgFolder = Load("folder");
    m_imgDelete = Load("delete");
    m_imgSelect = Load("select");
    m_imgText = Load("text");
    m_imgWire = Load("wire");
    for (const auto& definition : ComponentRegistry::All())
    {
        const int image = definition.type == "INPUT" || definition.type == "OUTPUT" ?
            m_imageList->Add(CreatePortToolBitmap(wxSize(16, 16), definition.type == "INPUT")) :
            Load(wxString::FromUTF8(definition.icon.data(), definition.icon.size()));
        m_componentIcons.emplace(std::string(definition.type), image);
    }
}

void Toolbox::BuildTree()
{
    m_treeCtrl->Freeze();
    m_syncingSelection = true;
    m_treeCtrl->SetActiveItem({});
    m_treeCtrl->DeleteAllItems();
    m_tools.clear();
    const auto root = m_treeCtrl->AddRoot(wxS("电路元件"));
    const auto query = m_filter->GetValue().Trim().Trim(false).Upper();
    for (const wxString& category : {wxS("编辑工具"), wxS("输入 / 输出"), wxS("逻辑门"),
        wxS("线路"), wxS("复用器"), wxS("运算器"), wxS("存储")})
    {
        wxTreeItemId parent;
        const auto append = [&](const wxString& label, int image, const wxString& type) {
            if (!query.empty() && !category.Contains(query) && !label.Upper().Contains(query) &&
                !type.Contains(query)) return;
            if (!parent.IsOk())
            {
                parent = m_treeCtrl->AppendItem(root, category, m_imgFolder, m_imgFolder);
                m_treeCtrl->SetItemBold(parent, true);
                m_treeCtrl->SetItemTextColour(parent, Theme::Get(UiColor::TextSecondary));
            }
            AppendTool(parent, label, image, type);
        };
        if (category == wxS("编辑工具"))
        {
            append(wxS("选择"), m_imgSelect, "");
            append(wxS("文本"), m_imgText, "TEXT");
            append(wxS("删除"), m_imgDelete, "DELETE");
        }
        if (category == wxS("线路")) append(wxS("导线"), m_imgWire, "WIRE");
        for (const auto& definition : ComponentRegistry::All())
        {
            if (!definition.IsAvailable() || category != wxString::FromUTF8(definition.category.data(), definition.category.size())) continue;
            const std::string type(definition.type);
            append(wxString::FromUTF8(definition.displayName.data(), definition.displayName.size()),
                m_componentIcons.at(type), wxString::FromUTF8(type));
        }
        if (parent.IsOk() && (!query.empty() || category == wxS("输入 / 输出") || category == wxS("逻辑门")))
            m_treeCtrl->Expand(parent);
    }
    if (m_tools.empty())
    {
        const auto item = m_treeCtrl->AppendItem(root, wxS("未找到元件"));
        m_treeCtrl->SetItemTextColour(item, Theme::Get(UiColor::TextMuted));
    }
    m_syncingSelection = false;
    SelectTool(m_selectedType);
    m_treeCtrl->Thaw();
}

wxRect Toolbox::GetToolRect(const wxString& type)
{
    if (!m_filter->IsEmpty()) m_filter->Clear();
    for (const auto& tool : m_tools)
    {
        if (tool.first != type)
            continue;

        wxTreeItemId parent = m_treeCtrl->GetItemParent(tool.second);

        if (parent.IsOk())
            m_treeCtrl->Expand(parent);

        m_treeCtrl->EnsureVisible(tool.second);

        wxRect rect;

        if (m_treeCtrl->GetBoundingRect(tool.second, rect, true))
        {
            wxPoint screenPos =
                m_treeCtrl->ClientToScreen(rect.GetPosition());

            return wxRect(screenPos, rect.GetSize());
        }
    }

    return wxRect();
}
