#pragma once

#include <afxcmn.h>

#include <deque>
#include <string>

namespace mypaint::ui::controls {

// Registers native Windows tooltips for the rectangles of owner-drawn
// buttons.  Layouts change frequently (DPI changes, tool changes, responsive
// reflow), so callers rebuild the tool list with BeginUpdate()/Add()/EndUpdate()
// whenever the button layout is rebuilt.  The tip is shown only after a
// deliberate hover (see kInitialDelayMs).
class ButtonToolTips
{
public:
    ButtonToolTips() = default;
    ~ButtonToolTips();

    ButtonToolTips(const ButtonToolTips&) = delete;
    ButtonToolTips& operator=(const ButtonToolTips&) = delete;

    void Create(CWnd* owner);
    void Destroy();

    void BeginUpdate();
    void Add(const RECT& rect, const std::wstring& text);
    void EndUpdate();

private:
    struct TipEntry {
        TOOLINFO info{};
        std::wstring text;
    };

    void RemoveAllTools();

    CToolTipCtrl m_tip;
    HWND m_owner = nullptr;
    std::deque<TipEntry> m_entries;
    UINT_PTR m_nextId = 1;
    bool m_updating = false;
};

} // namespace mypaint::ui::controls
