#include "sidepanel.h"

#include "ui.h"
#include "splitview.h"

#include <algorithm>

namespace
{
struct Panel
{
    std::wstring id;
    HWND hwnd = nullptr;
    int widthPct = 45;
    HMODULE owner = nullptr;
    bool visible = false;
};

std::vector<Panel> g_panels;
std::wstring g_visibleId;

Panel *Find(const std::wstring &id)
{
    for (Panel &p : g_panels)
        if (p.id == id)
            return &p;
    return nullptr;
}

void SyncAll()
{
    for (Panel &p : g_panels)
    {
        const bool show = p.visible && IsWindow(p.hwnd);
        if (p.hwnd && IsWindow(p.hwnd))
            ShowWindow(p.hwnd, show ? SW_SHOW : SW_HIDE);
    }
}
} // namespace

bool SidePanelRegister(const std::wstring &id, HWND hwnd, int widthPct, HMODULE owner)
{
    if (id.empty() || !hwnd || !IsWindow(hwnd))
        return false;
    Panel *old = Find(id);
    if (old)
    {
        // 重复注册（插件重新启用）：换窗口，保留可见状态
        const bool wasVisible = old->visible;
        old->hwnd = hwnd;
        old->owner = owner;
        old->widthPct = (widthPct >= 20 && widthPct <= 90) ? widthPct : 45;
        old->visible = wasVisible;
        SyncAll();
        ResizeControls();
        return true;
    }
    Panel p;
    p.id = id;
    p.hwnd = hwnd;
    p.widthPct = (widthPct >= 20 && widthPct <= 90) ? widthPct : 45;
    p.owner = owner;
    p.visible = false;
    g_panels.push_back(p);
    return true;
}

bool SidePanelToggle(const std::wstring &id)
{
    Panel *p = Find(id);
    if (!p || !p->hwnd || !IsWindow(p->hwnd))
        return false;
    const bool on = !p->visible;
    for (Panel &q : g_panels)
        q.visible = false;
    p->visible = on;
    g_visibleId = on ? p->id : std::wstring();
    SyncAll();
    ResizeControls();
    if (on)
    {
        SetFocus(p->hwnd);
        p->visible = true;
    }
    return p->visible;
}

bool SidePanelIsVisible(const std::wstring &id)
{
    Panel *p = Find(id);
    return p && p->visible && p->hwnd && IsWindow(p->hwnd);
}

HWND SidePanelVisibleHwnd()
{
    Panel *p = Find(g_visibleId);
    return (p && p->visible) ? p->hwnd : nullptr;
}

int SidePanelWidthPct()
{
    Panel *p = Find(g_visibleId);
    return (p && p->visible) ? p->widthPct : 0;
}

void SidePanelLayout(int x, int y, int w, int h)
{
    HWND hwnd = SidePanelVisibleHwnd();
    if (hwnd && IsWindow(hwnd))
        MoveWindow(hwnd, x, y, (std::max)(0, w), (std::max)(0, h), TRUE);
}

void SidePanelHideAll()
{
    for (Panel &p : g_panels)
        p.visible = false;
    g_visibleId.clear();
    SyncAll();
}

void SidePanelUnregisterOwner(HMODULE owner)
{
    for (size_t i = g_panels.size(); i-- > 0;)
    {
        Panel &p = g_panels[i];
        if (p.owner != owner)
            continue;
        if (p.hwnd && IsWindow(p.hwnd))
            DestroyWindow(p.hwnd);
        if (g_visibleId == p.id)
            g_visibleId.clear();
        g_panels.erase(g_panels.begin() + static_cast<long long>(i));
    }
    ResizeControls();
}
