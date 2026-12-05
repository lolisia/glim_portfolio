#pragma once

#include "core/Document.h"
#include "core/HistoryManager.h"
#include "tools/MagicWandTool.h"
#include "ui/CanvasView.h"
#include "ui/LayerPanel.h"
#include "ui/RibbonBar.h"
#include "ui/StatusBarEx.h"
#include "ui/Theme.h"

#include <string>

class CMyPaintDlg : public CDialog
{
public:
    explicit CMyPaintDlg(CWnd* pParent = nullptr);

#ifdef AFX_DESIGN_TIME
    enum { IDD = IDD_MYPAINT_DIALOG };
#endif

    BOOL PreTranslateMessage(MSG* pMsg) override;

protected:
    void DoDataExchange(CDataExchange* pDX) override;
    BOOL OnInitDialog() override;
    void OnOK() override;
    void OnCancel() override;

    afx_msg void OnClose();
    afx_msg void OnDestroy();
    afx_msg void OnSize(UINT nType, int cx, int cy);
    afx_msg LRESULT OnDpiChanged(WPARAM wParam, LPARAM lParam);
    afx_msg void OnDropFiles(HDROP hDropInfo);

    afx_msg void OnCmdFileNew();
    afx_msg void OnCmdFileOpen();
    afx_msg void OnCmdFileSave();
    afx_msg void OnCmdFileSaveAs();
    afx_msg void OnCmdEditUndo();
    afx_msg void OnCmdEditRedo();
    afx_msg void OnCmdViewTheme();
    afx_msg void OnCmdViewGrid();
    afx_msg void OnCmdViewRuler();
    afx_msg void OnCmdViewZoomFit();
    afx_msg void OnCmdViewZoom100();

    DECLARE_MESSAGE_MAP()

private:
    bool ConfirmDiscardOrSave();
    bool OpenDocumentFromPath(const std::wstring& path);
    bool SaveDocument(bool saveAs);

    void OnCmdSelectAll();
    void OnCmdSelectInvert();
    void OnCmdEditCopy();
    void OnCmdEditCut();
    void OnCmdEditPaste();
    void OnCmdDeleteSelection();
    void OnCmdCropToSelection();
    void OnCmdTransform(mypaint::ui::RibbonCommand cmd);
    void OnCmdResizeDialog();
    void OnCmdSwapColors();
    void SelectActiveTool(mypaint::tools::ToolId id);

    void WireUiCallbacks();
    void SyncAllUiFromDocument();
    void UpdateLayout();
    void UpdateDwmTheme();
    void UpdateWindowTitle();

    HICON m_hIconBig = nullptr;
    HICON m_hIconSmall = nullptr;
    HACCEL m_hAccel = nullptr;
    UINT m_dpi = 96;

    mypaint::core::Document m_document;
    mypaint::core::HistoryManager m_history;
    mypaint::tools::MagicWandTool m_magicWandTool;

    mypaint::ui::RibbonBar m_ribbonBar;
    mypaint::ui::LayerPanel m_layerPanel;
    mypaint::ui::StatusBarEx m_statusBar;
    mypaint::ui::CanvasView m_canvasView;

    mypaint::ui::ThemeMode m_themeMode = mypaint::ui::ThemeMode::Light;
    std::wstring m_currentFilePath;
    int m_lastJpegQuality = 90;
};
