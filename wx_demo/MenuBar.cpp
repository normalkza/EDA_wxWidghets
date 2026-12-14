
#include "MenuBar.h"

wxMenuBar* CreateMainMenuBar()
{
    wxMenuBar* menuBar = new wxMenuBar();

    wxMenu* fileMenu = new wxMenu();
    fileMenu->Append(wxID_NEW, wxT("新建\tCtrl+N"));
    fileMenu->Append(wxID_OPEN, wxT("打开...\tCtrl+O"));
    fileMenu->Append(wxID_SAVE, wxT("保存\tCtrl+S"));
    fileMenu->Append(wxID_SAVEAS, wxT("另存为…\tCtrl+Shift+S"));
    fileMenu->AppendSeparator();
    fileMenu->Append(ID_FILE_IMPORT_KICAD_PCB, wxT("打开 KiCad PCB…"));
    auto* exportMenu = new wxMenu;
    exportMenu->Append(ID_EXPORT_KICAD_SCHEMATIC, wxS("原理图…"));
    exportMenu->Append(ID_EXPORT_KICAD_NETLIST, wxS("全加器网表…"));
    exportMenu->Append(ID_FILE_EXPORT_KICAD_PCB, wxS("PCB 初始布局…"));
    fileMenu->AppendSubMenu(exportMenu, wxS("导出到 KiCad"));
    fileMenu->AppendSeparator();
    fileMenu->Append(wxID_EXIT, wxT("退出"));
    menuBar->Append(fileMenu, wxT("文件"));

    wxMenu* editMenu = new wxMenu();
    editMenu->Append(wxID_UNDO, wxT("撤销\tCtrl+Z"));
    editMenu->Append(wxID_REDO, wxT("重做\tCtrl+Y"));
    editMenu->AppendSeparator();
    editMenu->Append(wxID_CUT, wxT("剪切\tCtrl+X"));
    editMenu->Append(wxID_COPY, wxT("复制\tCtrl+C"));
    editMenu->Append(wxID_PASTE, wxT("粘贴\tCtrl+V"));
    editMenu->Append(wxID_DELETE, wxT("删除\tCtrl+D"));
    editMenu->AppendSeparator();
    editMenu->AppendCheckItem(ID_TOOL_SELECT, wxT("选择工具"));
    editMenu->AppendCheckItem(ID_TOOL_DELETE, wxT("删除工具"));
    editMenu->Append(ID_EDIT_DESELECT, wxT("取消选择"));
    menuBar->Append(editMenu, wxT("编辑"));

    auto* viewMenu = new wxMenu();
    viewMenu->AppendCheckItem(ID_VIEW_GRID, wxT("网格"));
    viewMenu->AppendCheckItem(ID_VIEW_SNAP, wxT("吸附到网格"));
    viewMenu->AppendSeparator();
    viewMenu->AppendCheckItem(ID_VIEW_TOOLBOX, wxT("元件库"));
    viewMenu->AppendCheckItem(ID_VIEW_PROPERTIES, wxT("属性栏"));
    viewMenu->AppendSeparator();
    viewMenu->AppendCheckItem(ID_VIEW_DARK_MODE, wxT("夜间模式"));
    viewMenu->AppendSeparator();
    viewMenu->AppendCheckItem(ID_HELP_COMPANION, wxT("AI 悬浮插件"));
    menuBar->Append(viewMenu, wxT("视图"));

    auto* componentMenu = new wxMenu();
    componentMenu->Append(ID_TOOL_FIND, wxS("搜索元件\tCtrl+F"));
    componentMenu->AppendSeparator();
    auto* io = new wxMenu;
    io->AppendCheckItem(ID_TOOL_INPUT, wxS("输入引脚"));
    io->AppendCheckItem(ID_TOOL_OUTPUT, wxS("输出引脚"));
    io->AppendCheckItem(ID_TOOL_BUTTON, wxS("按钮"));
    io->AppendCheckItem(ID_TOOL_LED, wxS("数字指示灯"));
    componentMenu->AppendSubMenu(io, wxS("输入 / 输出"));
    auto* gates = new wxMenu;
    gates->AppendCheckItem(ID_TOOL_AND, wxS("与门"));
    gates->AppendCheckItem(ID_TOOL_OR, wxS("或门"));
    gates->AppendCheckItem(ID_TOOL_NOT, wxS("非门"));
    gates->AppendCheckItem(ID_TOOL_NAND, wxS("与非门"));
    gates->AppendCheckItem(ID_TOOL_NOR, wxS("或非门"));
    gates->AppendCheckItem(ID_TOOL_XOR, wxS("异或门"));
    componentMenu->AppendSubMenu(gates, wxS("逻辑门"));
    auto* signals = new wxMenu;
    signals->AppendCheckItem(ID_TOOL_CLOCK, wxS("时钟"));
    signals->AppendCheckItem(ID_TOOL_PROBE, wxS("探针"));
    signals->AppendCheckItem(ID_TOOL_SPLITTER, wxS("分线器"));
    signals->AppendCheckItem(ID_TOOL_MUX, wxS("数据选择器"));
    signals->AppendCheckItem(ID_TOOL_DEMUX, wxS("解复用器"));
    componentMenu->AppendSubMenu(signals, wxS("信号与复用"));
    auto* arithmetic = new wxMenu;
    arithmetic->AppendCheckItem(ID_TOOL_ADDER, wxS("加法器"));
    arithmetic->AppendCheckItem(ID_TOOL_SUBTRACTOR, wxS("减法器"));
    arithmetic->AppendCheckItem(ID_TOOL_COMPARATOR, wxS("比较器"));
    componentMenu->AppendSubMenu(arithmetic, wxS("运算器"));
    auto* storage = new wxMenu;
    storage->AppendCheckItem(ID_TOOL_CONSTANT, wxS("常量"));
    storage->AppendCheckItem(ID_TOOL_DFF, wxS("D 触发器"));
    storage->AppendCheckItem(ID_TOOL_REGISTER, wxS("寄存器"));
    storage->AppendCheckItem(ID_TOOL_COUNTER, wxS("计数器"));
    componentMenu->AppendSubMenu(storage, wxS("存储"));
    componentMenu->AppendSeparator();
    componentMenu->Append(ID_COMPONENT_TIMING, wxT("编辑时序参数…"));
    componentMenu->AppendSeparator();
    componentMenu->AppendCheckItem(ID_TOOL_TEXT, wxT("文本工具"));
    componentMenu->AppendSeparator();
    componentMenu->Append(ID_COMPONENT_ROTATE_CW, wxT("顺时针旋转 90°"));
    componentMenu->Append(ID_COMPONENT_ROTATE_CCW, wxT("逆时针旋转 90°"));
    menuBar->Append(componentMenu, wxT("元件"));

    auto* wireMenu = new wxMenu();
    wireMenu->AppendCheckItem(ID_TOOL_WIRE, wxT("连线工具"));
    wireMenu->AppendSeparator();
    wireMenu->Append(ID_WIRE_RESET_ROUTE, wxT("恢复自动走线"));
    wireMenu->Append(ID_WIRE_DELETE, wxT("删除选中线路"));
    menuBar->Append(wireMenu, wxT("连线"));

    auto* simulationMenu = new wxMenu();
    simulationMenu->Append(ID_SIMULATE_RUN, wxT("运行\tF8"));
    simulationMenu->Append(ID_SIMULATE_PAUSE, wxT("暂停"));
    simulationMenu->Append(ID_SIMULATE_STOP, wxT("停止"));
    simulationMenu->Append(ID_SIMULATE_EVALUATE, wxT("复位\tF5"));
    simulationMenu->Append(ID_SIMULATE_STEP, wxT("下一事件\tF7"));
    simulationMenu->Append(ID_SIMULATE_PERIOD, wxT("一个时钟周期"));
    simulationMenu->AppendSeparator();
    simulationMenu->Append(ID_SIMULATE_TOGGLE_INPUT, wxT("切换输入电平\tF6"));
    simulationMenu->Append(ID_SIMULATE_EXAMPLE, wxT("二分频示例"));
    simulationMenu->AppendSeparator();
    simulationMenu->Append(ID_SIMULATE_WINDOW, wxT("仿真窗口"));
    menuBar->Append(simulationMenu, wxT("仿真"));

    auto* verilogMenu = new wxMenu();
    verilogMenu->Append(ID_VERILOG_EDITOR, wxS("代码编辑器…\tCtrl+Alt+V"));
    verilogMenu->Append(ID_VERILOG_FROM_CANVAS, wxS("从画布生成代码…"));
    menuBar->Append(verilogMenu, "Verilog");

    // 帮助菜单
    auto* helpMenu = new wxMenu();
    helpMenu->Append(ID_HELP_AI_ASSISTANT, wxT("AI 助手…"));
    helpMenu->Append(ID_HELP_REPAIR_PET, wxS("修复桌宠…"));
    helpMenu->Append(ID_START_TUTORIAL, wxT("新手教程\tCtrl+T"));
    helpMenu->AppendSeparator();
    helpMenu->Append(wxID_HELP, wxT("快捷键\tF1"));
    helpMenu->Append(wxID_ABOUT, wxT("关于"));
    menuBar->Append(helpMenu, wxT("帮助"));

    return menuBar;
}
