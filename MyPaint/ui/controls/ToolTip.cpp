#include "pch.h"
#include "ToolTip.h"

namespace mypaint::ui::controls {

namespace {

constexpr int kInitialDelayMs = 800;   // require a deliberate hover
constexpr int kReshowDelayMs = 120;
constexpr int kAutoPopMs = 12000;
constexpr int kMaxTipWidth = 420;

} // namespace

ButtonToolTips::~ButtonToolTips()
{
    Destroy();
}

void ButtonToolTips::Create(CWnd* owner)
{
    if (!owner || !::IsWindow(owner->GetSafeHwnd()) || m_tip.GetSafeHwnd())
    {
        return;
    }
    m_owner = owner->GetSafeHwnd();
    if (!m_tip.Create(owner, TTS_ALWAYSTIP | TTS_NOPREFIX))
    {
        m_owner = nullptr;
        return;
    }
    m_tip.Activate(TRUE);
    m_tip.SetDelayTime(TTDT_INITIAL, kInitialDelayMs);
    m_tip.SetDelayTime(TTDT_RESHOW, kReshowDelayMs);
    m_tip.SetDelayTime(TTDT_AUTOPOP, kAutoPopMs);
    ::SendMessage(m_tip.GetSafeHwnd(), TTM_SETMAXTIPWIDTH, 0, kMaxTipWidth);
}

void ButtonToolTips::Destroy()
{
    RemoveAllTools();
    if (m_tip.GetSafeHwnd())
    {
        m_tip.DestroyWindow();
    }
    m_owner = nullptr;
}

void ButtonToolTips::BeginUpdate()
{
    RemoveAllTools();
    m_updating = true;
}

void ButtonToolTips::Add(const RECT& rect, const std::wstring& text)
{
    if (!m_updating || text.empty() || m_owner == nullptr || !m_tip.GetSafeHwnd())
    {
        return;
    }
    if (rect.right <= rect.left || rect.bottom <= rect.top)
    {
        return;
    }

    m_entries.emplace_back();
    TipEntry& entry = m_entries.back();
    entry.text = text;
    entry.info.cbSize = sizeof(TOOLINFO);
    entry.info.uFlags = TTF_SUBCLASS;
    entry.info.hwnd = m_owner;
    entry.info.uId = m_nextId++;
    entry.info.rect = rect;
    entry.info.lpszText = entry.text.data();
    ::SendMessage(m_tip.GetSafeHwnd(), TTM_ADDTOOL, 0, reinterpret_cast<LPARAM>(&entry.info));
}

void ButtonToolTips::EndUpdate()
{
    m_updating = false;
}

void ButtonToolTips::RemoveAllTools()
{
    if (m_tip.GetSafeHwnd())
    {
        for (TipEntry& entry : m_entries)
        {
            ::SendMessage(m_tip.GetSafeHwnd(), TTM_DELTOOL, 0, reinterpret_cast<LPARAM>(&entry.info));
        }
        if (!m_entries.empty())
        {
            m_tip.Pop();
        }
    }
    m_entries.clear();
}

} // namespace mypaint::ui::controls
