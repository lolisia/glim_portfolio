#pragma once

#include "ITool.h"

#include <cstdint>
#include <string>

namespace mypaint::tools {

class TextTool final : public ITool {
public:
    TextTool() = default;

    ToolId Id() const noexcept override { return ToolId::Text; }
    const wchar_t* Name() const noexcept override { return L"Text"; }

    void OnPointerDown(ToolContext& ctx, const PointerEvent& ev) override;
    void OnPointerMove(ToolContext& ctx, const PointerEvent& ev) override;
    void OnPointerUp(ToolContext& ctx, const PointerEvent& ev) override;
    bool OnKeyDown(ToolContext& ctx, uint32_t vkCode, bool shift, bool ctrl, bool alt) override;
    bool OnChar(ToolContext& ctx, wchar_t ch) override;
    void Commit(ToolContext& ctx) override;
    void Cancel(ToolContext& ctx) override;
    void BuildOverlay(OverlayDrawList& out) const override;
    bool IsActive() const noexcept override { return m_editing; }

    void SetText(std::wstring text) { m_text = std::move(text); }
    const std::wstring& Text() const noexcept { return m_text; }

    void SetFontFamily(std::wstring family);
    const std::wstring& FontFamily() const noexcept { return m_fontFamily; }

    void SetFontSizePt(float sizePt) noexcept;
    float FontSizePt() const noexcept { return m_fontSizePt; }

    void SetBold(bool bold) noexcept { m_bold = bold; }
    bool Bold() const noexcept { return m_bold; }

    void SetItalic(bool italic) noexcept { m_italic = italic; }
    bool Italic() const noexcept { return m_italic; }

    void SetUnderline(bool underline) noexcept { m_underline = underline; }
    bool Underline() const noexcept { return m_underline; }

    void SetEditBox(core::RectI box) noexcept { m_editBox = box; }
    const core::RectI& EditBox() const noexcept { return m_editBox; }

private:
    core::RectI MakeDefaultBox(const ToolContext& ctx, core::PointF pos) const noexcept;

    bool m_editing = false;
    bool m_draggingBox = false;
    core::PointF m_dragStart{};
    core::RectI m_editBox{};
    core::ColorBGRA m_textColor{0, 0, 0, 255};

    std::wstring m_text;
    std::wstring m_fontFamily = L"Segoe UI";
    float m_fontSizePt = 24.0f;
    bool m_bold = false;
    bool m_italic = false;
    bool m_underline = false;
};

} // namespace mypaint::tools
