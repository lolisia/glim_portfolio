#pragma once

#include "core/Document.h"
#include "core/HistoryManager.h"
#include "tools/MagicWandTool.h"
#include "ui/CanvasView.h"
#include "ui/LayerPanel.h"
#include "ui/RibbonBar.h"
#include "ui/StatusBarEx.h"
#include "ui/Theme.h"
#include "vision/RemoveBgWorker.h"

#include <string>
#include <vector>

class CMyPaintDlg : public CDialog
{
public:
    explicit CMyPaintDlg(CWnd* pParent = nullptr);

    void SetInitialFilePath(const std::wstring& path) { m_initialFilePath = path; }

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
    afx_msg void OnGetMinMaxInfo(MINMAXINFO* lpMMI);
    afx_msg void OnTimer(UINT_PTR nIDEvent);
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
    afx_msg void OnCmdDeselect();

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

    void StartGrabCut(bool refine);
    void OnCmdGrabCutApply();
    void OnCmdGrabCutExtract();
    void OnCmdGrabCutToMask();
    void OnCmdGrabCutCancelOrClear();
    void ResetGrabCutSession(bool cancelRunningWorker = true);
    void EnsureGrabCutSessionMatchesDoc();
    bool HasGrabCutUserStrokes() const noexcept;
    void SyncGrabCutUiState();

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

    mypaint::vision::RemoveBgWorker m_removeBgWorker;
    mypaint::vision::GrabCutSessionState m_grabCutState;
    mypaint::core::PixelBuffer m_grabCutSourceCopy;
    std::vector<mypaint::vision::TrimapLabel> m_grabCutTrimap;
    std::vector<uint8_t> m_grabCutAlpha;
    int32_t m_grabCutDocW = 0;
    int32_t m_grabCutDocH = 0;
    bool m_grabCutTimerRunning = false;
    static constexpr UINT_PTR kRemoveBgPollTimerId = 101;

    mypaint::ui::RibbonBar m_ribbonBar;
    mypaint::ui::LayerPanel m_layerPanel;
    mypaint::ui::StatusBarEx m_statusBar;
    mypaint::ui::CanvasView m_canvasView;

    mypaint::ui::ThemeMode m_themeMode = mypaint::ui::ThemeMode::Light;
    std::wstring m_initialFilePath;
    std::wstring m_currentFilePath;
    int m_lastJpegQuality = 90;
};
