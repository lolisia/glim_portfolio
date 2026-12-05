#include "pch.h"
#include "MyPaint.h"
#include "MyPaintDlg.h"
#include "core/ImageIO.h"
#include "ui/LayoutMetrics.h"

#include <dwmapi.h>
#include <shlwapi.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif

#ifdef _DEBUG
#define new DEBUG_NEW
#endif

namespace {

constexpr UINT kCanvasViewId = 2001;

bool IsFocusInEditControl() noexcept
{
    HWND hFocus = ::GetFocus();
    if (!hFocus)
    {
        return false;
    }
    wchar_t clsName[32]{};
    if (::GetClassNameW(hFocus, clsName, 32) > 0)
    {
        return ::_wcsicmp(clsName, L"Edit") == 0;
    }
    return false;
}

mypaint::core::ImageFormat FormatFromFilterIndex(DWORD filterIndex) noexcept
{
    switch (filterIndex)
    {
    case 1: return mypaint::core::ImageFormat::Png;
    case 2: return mypaint::core::ImageFormat::Jpeg;
    case 3: return mypaint::core::ImageFormat::Bmp;
    case 4: return mypaint::core::ImageFormat::Gif;
    case 5: return mypaint::core::ImageFormat::Tiff;
    default: return mypaint::core::ImageFormat::Png;
    }
}

const wchar_t* ExtensionForFormat(mypaint::core::ImageFormat fmt) noexcept
{
    switch (fmt)
    {
    case mypaint::core::ImageFormat::Jpeg: return L".jpg";
    case mypaint::core::ImageFormat::Bmp:  return L".bmp";
    case mypaint::core::ImageFormat::Gif:  return L".gif";
    case mypaint::core::ImageFormat::Tiff: return L".tif";
    case mypaint::core::ImageFormat::Png:
    default:
        return L".png";
    }
}

} // namespace

BEGIN_MESSAGE_MAP(CMyPaintDlg, CDialog)
    ON_WM_CLOSE()
    ON_WM_DESTROY()
    ON_WM_SIZE()
    ON_MESSAGE(WM_DPICHANGED, &CMyPaintDlg::OnDpiChanged)
    ON_WM_DROPFILES()
    ON_COMMAND(ID_CMD_FILE_NEW, &CMyPaintDlg::OnCmdFileNew)
    ON_COMMAND(ID_CMD_FILE_OPEN, &CMyPaintDlg::OnCmdFileOpen)
    ON_COMMAND(ID_CMD_FILE_SAVE, &CMyPaintDlg::OnCmdFileSave)
    ON_COMMAND(ID_CMD_FILE_SAVE_AS, &CMyPaintDlg::OnCmdFileSaveAs)
    ON_COMMAND(ID_CMD_EDIT_UNDO, &CMyPaintDlg::OnCmdEditUndo)
    ON_COMMAND(ID_CMD_EDIT_REDO, &CMyPaintDlg::OnCmdEditRedo)
    ON_COMMAND(ID_CMD_VIEW_THEME, &CMyPaintDlg::OnCmdViewTheme)
    ON_COMMAND(ID_CMD_VIEW_GRID, &CMyPaintDlg::OnCmdViewGrid)
    ON_COMMAND(ID_CMD_VIEW_RULER, &CMyPaintDlg::OnCmdViewRuler)
    ON_COMMAND(ID_CMD_VIEW_ZOOM_FIT, &CMyPaintDlg::OnCmdViewZoomFit)
    ON_COMMAND(ID_CMD_VIEW_ZOOM_100, &CMyPaintDlg::OnCmdViewZoom100)
END_MESSAGE_MAP()

CMyPaintDlg::CMyPaintDlg(CWnd* pParent)
    : CDialog(IDD_MYPAINT_DIALOG, pParent)
{
    m_hIconBig = AfxGetApp()->LoadStandardIcon(IDI_APPLICATION);
    m_hIconSmall = AfxGetApp()->LoadStandardIcon(IDI_APPLICATION);
}

void CMyPaintDlg::DoDataExchange(CDataExchange* pDX)
{
    CDialog::DoDataExchange(pDX);
}

BOOL CMyPaintDlg::PreTranslateMessage(MSG* pMsg)
{
    if (pMsg && m_hAccel && !IsFocusInEditControl())
    {
        if (::TranslateAccelerator(m_hWnd, m_hAccel, pMsg))
        {
            return TRUE;
        }
    }
    return CDialog::PreTranslateMessage(pMsg);
}

BOOL CMyPaintDlg::OnInitDialog()
{
    CDialog::OnInitDialog();

    SetIcon(m_hIconBig, TRUE);
    SetIcon(m_hIconSmall, FALSE);
    DragAcceptFiles(TRUE);

    m_hAccel = ::LoadAcceleratorsW(AfxGetInstanceHandle(), MAKEINTRESOURCEW(IDR_MAIN_ACCEL));

    const UINT winDpi = ::GetDpiForWindow(m_hWnd);
    m_dpi = (winDpi == 0) ? 96u : winDpi;

    const int initW = mypaint::ui::LayoutMetrics::ScaleDip(1200, m_dpi);
    const int initH = mypaint::ui::LayoutMetrics::ScaleDip(780, m_dpi);
    SetWindowPos(nullptr, 0, 0, initW, initH, SWP_NOMOVE | SWP_NOZORDER);
    CenterWindow();

    m_document.NewDocument(1280, 720, mypaint::core::ColorBGRA{ 255, 255, 255, 255 });

    CRect rcClient;
    GetClientRect(&rcClient);
    m_canvasView.CreateView(this, rcClient, kCanvasViewId);
    m_canvasView.SetThemeMode(m_themeMode);
    m_canvasView.OnDpiChanged(m_dpi);
    m_canvasView.BindDocument(&m_document, &m_history);
    m_canvasView.SetOnDocumentChanged([this]() { UpdateWindowTitle(); });
    m_canvasView.SetOnViewportChanged([this]() { UpdateWindowTitle(); });

    UpdateLayout();
    UpdateDwmTheme();
    UpdateWindowTitle();

    m_canvasView.SetFocus();
    return FALSE;
}

void CMyPaintDlg::OnOK()
{
    // Intentional no-op: Enter must not close the application.
}

void CMyPaintDlg::OnCancel()
{
    // Intentional no-op: Escape must not close the application.
}

void CMyPaintDlg::OnClose()
{
    if (!ConfirmDiscardOrSave())
    {
        return;
    }
    EndDialog(IDCANCEL);
}

void CMyPaintDlg::OnDestroy()
{
    CDialog::OnDestroy();
}

void CMyPaintDlg::OnSize(UINT nType, int cx, int cy)
{
    CDialog::OnSize(nType, cx, cy);
    if (nType == SIZE_MINIMIZED || cx <= 0 || cy <= 0)
    {
        return;
    }
    UpdateLayout();
}

LRESULT CMyPaintDlg::OnDpiChanged(WPARAM wParam, LPARAM lParam)
{
    const UINT newDpi = HIWORD(wParam);
    m_dpi = (newDpi == 0) ? 96u : newDpi;

    const RECT* suggested = reinterpret_cast<const RECT*>(lParam);
    if (suggested)
    {
        ::SetWindowPos(
            m_hWnd,
            nullptr,
            suggested->left,
            suggested->top,
            suggested->right - suggested->left,
            suggested->bottom - suggested->top,
            SWP_NOZORDER | SWP_NOACTIVATE);
    }

    UpdateLayout();
    UpdateDwmTheme();
    if (m_canvasView.GetSafeHwnd())
    {
        m_canvasView.OnDpiChanged(m_dpi);
    }
    return 0;
}

void CMyPaintDlg::OnDropFiles(HDROP hDropInfo)
{
    wchar_t filePath[MAX_PATH]{};
    const UINT count = ::DragQueryFileW(hDropInfo, 0xFFFFFFFFu, nullptr, 0);
    bool hasFile = false;
    if (count > 0)
    {
        if (::DragQueryFileW(hDropInfo, 0, filePath, MAX_PATH) > 0)
        {
            hasFile = true;
        }
    }
    ::DragFinish(hDropInfo);

    if (hasFile && ConfirmDiscardOrSave())
    {
        OpenDocumentFromPath(filePath);
    }
}

void CMyPaintDlg::OnCmdFileNew()
{
    if (!ConfirmDiscardOrSave())
    {
        return;
    }
    m_document.NewDocument(1280, 720, mypaint::core::ColorBGRA{ 255, 255, 255, 255 });
    m_history.Clear();
    m_currentFilePath.clear();
    m_canvasView.BindDocument(&m_document, &m_history);
    m_canvasView.ResetZoomAndCenter();
    UpdateWindowTitle();
}

void CMyPaintDlg::OnCmdFileOpen()
{
    if (!ConfirmDiscardOrSave())
    {
        return;
    }

    static constexpr wchar_t kFilter[] =
        L"Image Files (*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.tif;*.tiff)|*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.tif;*.tiff|"
        L"PNG (*.png)|*.png|"
        L"JPEG (*.jpg;*.jpeg)|*.jpg;*.jpeg|"
        L"Bitmap (*.bmp)|*.bmp|"
        L"GIF (*.gif)|*.gif|"
        L"TIFF (*.tif;*.tiff)|*.tif;*.tiff|"
        L"All Files (*.*)|*.*||";

    CFileDialog dlg(TRUE, nullptr, nullptr, OFN_FILEMUSTEXIST | OFN_HIDEREADONLY, kFilter, this);
    if (dlg.DoModal() == IDOK)
    {
        OpenDocumentFromPath(dlg.GetPathName().GetString());
    }
}

void CMyPaintDlg::OnCmdFileSave()
{
    SaveDocument(false);
}

void CMyPaintDlg::OnCmdFileSaveAs()
{
    SaveDocument(true);
}

void CMyPaintDlg::OnCmdEditUndo()
{
    if (m_history.Undo(m_document))
    {
        m_canvasView.InvalidateFullDocument();
        UpdateWindowTitle();
    }
}

void CMyPaintDlg::OnCmdEditRedo()
{
    if (m_history.Redo(m_document))
    {
        m_canvasView.InvalidateFullDocument();
        UpdateWindowTitle();
    }
}

void CMyPaintDlg::OnCmdViewTheme()
{
    m_themeMode = (m_themeMode == mypaint::ui::ThemeMode::Light)
        ? mypaint::ui::ThemeMode::Dark
        : mypaint::ui::ThemeMode::Light;
    m_canvasView.SetThemeMode(m_themeMode);
    UpdateDwmTheme();
}

void CMyPaintDlg::OnCmdViewGrid()
{
    m_canvasView.SetShowGridlines(!m_canvasView.ShowGridlines());
}

void CMyPaintDlg::OnCmdViewRuler()
{
    m_canvasView.SetShowRulers(!m_canvasView.ShowRulers());
}

void CMyPaintDlg::OnCmdViewZoomFit()
{
    m_canvasView.ZoomToFit();
    UpdateWindowTitle();
}

void CMyPaintDlg::OnCmdViewZoom100()
{
    m_canvasView.ResetZoomAndCenter();
    UpdateWindowTitle();
}

bool CMyPaintDlg::ConfirmDiscardOrSave()
{
    if (!m_document.IsModified())
    {
        return true;
    }

    const int choice = ::MessageBoxW(
        m_hWnd,
        L"You have unsaved changes. Save before continuing?",
        L"MyPaint",
        MB_YESNOCANCEL | MB_ICONWARNING);

    if (choice == IDYES)
    {
        return SaveDocument(false);
    }
    return choice == IDNO;
}

bool CMyPaintDlg::OpenDocumentFromPath(const std::wstring& path)
{
    mypaint::core::PixelBuffer loaded;
    std::wstring err;
    if (!mypaint::core::ImageIO::LoadFromFile(path, loaded, &err))
    {
        const std::wstring msg = err.empty() ? (L"Failed to open image:\n" + path) : err;
        ::MessageBoxW(m_hWnd, msg.c_str(), L"MyPaint - Open Error", MB_OK | MB_ICONERROR);
        return false;
    }

    if (!m_document.NewDocument(loaded.Width(), loaded.Height(), mypaint::core::ColorBGRA{ 0, 0, 0, 0 }))
    {
        ::MessageBoxW(m_hWnd, L"Failed to allocate document buffer.", L"MyPaint - Open Error", MB_OK | MB_ICONERROR);
        return false;
    }

    if (mypaint::core::Layer* active = m_document.ActiveLayer())
    {
        active->buffer = std::move(loaded);
        active->buffer.ClearDirty();
    }
    m_document.SetModified(false);
    m_document.Composite();
    m_history.Clear();
    m_currentFilePath = path;

    m_canvasView.BindDocument(&m_document, &m_history);
    m_canvasView.ZoomToFit();
    UpdateWindowTitle();
    return true;
}

bool CMyPaintDlg::SaveDocument(bool saveAs)
{
    std::wstring targetPath = m_currentFilePath;
    mypaint::core::ImageFormat chosenFormat = mypaint::core::ImageFormat::Unknown;

    if (saveAs || targetPath.empty())
    {
        static constexpr wchar_t kSaveFilter[] =
            L"PNG (*.png)|*.png|"
            L"JPEG (*.jpg;*.jpeg)|*.jpg;*.jpeg|"
            L"Bitmap (*.bmp)|*.bmp|"
            L"GIF (*.gif)|*.gif|"
            L"TIFF (*.tif;*.tiff)|*.tif;*.tiff||";

        const wchar_t* initialName = targetPath.empty() ? L"Untitled.png" : targetPath.c_str();
        CFileDialog dlg(FALSE, L"png", initialName, OFN_HIDEREADONLY | OFN_OVERWRITEPROMPT, kSaveFilter, this);
        if (dlg.DoModal() != IDOK)
        {
            return false;
        }
        targetPath = dlg.GetPathName().GetString();
        chosenFormat = mypaint::core::ImageIO::DetectFormatFromExtension(targetPath);
        if (chosenFormat == mypaint::core::ImageFormat::Unknown)
        {
            chosenFormat = FormatFromFilterIndex(dlg.m_ofn.nFilterIndex);
            targetPath += ExtensionForFormat(chosenFormat);
        }
    }
    else
    {
        chosenFormat = mypaint::core::ImageIO::DetectFormatFromExtension(targetPath);
        if (chosenFormat == mypaint::core::ImageFormat::Unknown)
        {
            chosenFormat = mypaint::core::ImageFormat::Png;
        }
    }

    m_document.Composite();
    mypaint::core::SaveOptions opts;
    opts.format = chosenFormat;
    opts.jpegQuality = 90;

    std::wstring err;
    if (!mypaint::core::ImageIO::SaveToFile(targetPath, m_document.CompositeBuffer(), opts, &err))
    {
        const std::wstring msg = err.empty() ? (L"Failed to save image:\n" + targetPath) : err;
        ::MessageBoxW(m_hWnd, msg.c_str(), L"MyPaint - Save Error", MB_OK | MB_ICONERROR);
        return false;
    }

    m_currentFilePath = targetPath;
    m_document.SetModified(false);
    UpdateWindowTitle();
    return true;
}

void CMyPaintDlg::UpdateLayout()
{
    if (!m_canvasView.GetSafeHwnd())
    {
        return;
    }
    CRect rcClient;
    GetClientRect(&rcClient);
    const auto layout = mypaint::ui::LayoutMetrics::Compute(
        rcClient.Width(),
        rcClient.Height(),
        m_dpi,
        false);
    (void)layout;

    // Phase 1 hosts CanvasView across the full client rect until Ribbon/Layer/Status bars are wired in Phase 2.
    m_canvasView.MoveWindow(0, 0, rcClient.Width(), rcClient.Height(), FALSE);
    m_canvasView.Invalidate(FALSE);
}

void CMyPaintDlg::UpdateDwmTheme()
{
    if (!m_hWnd)
    {
        return;
    }
    const BOOL dark = (m_themeMode == mypaint::ui::ThemeMode::Dark) ? TRUE : FALSE;
    const HRESULT hr = ::DwmSetWindowAttribute(
        m_hWnd,
        DWMWA_USE_IMMERSIVE_DARK_MODE,
        &dark,
        sizeof(dark));
    if (FAILED(hr))
    {
        constexpr DWORD kLegacyImmersiveDarkMode = 19;
        ::DwmSetWindowAttribute(m_hWnd, kLegacyImmersiveDarkMode, &dark, sizeof(dark));
    }
}

void CMyPaintDlg::UpdateWindowTitle()
{
    if (!m_hWnd)
    {
        return;
    }
    std::wstring name = L"Untitled";
    if (!m_currentFilePath.empty())
    {
        const wchar_t* fileName = ::PathFindFileNameW(m_currentFilePath.c_str());
        if (fileName && *fileName)
        {
            name = fileName;
        }
    }
    const int zoomPct = static_cast<int>(std::lround(m_canvasView.GetZoom() * 100.0f));
    wchar_t buf[512]{};
    std::swprintf(
        buf,
        512,
        L"MyPaint - %ls%ls (%dx%d, %d%%)",
        name.c_str(),
        m_document.IsModified() ? L"*" : L"",
        m_document.Width(),
        m_document.Height(),
        zoomPct);
    SetWindowTextW(buf);
}
