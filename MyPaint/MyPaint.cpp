#include "pch.h"
#include "MyPaint.h"
#include "MyPaintDlg.h"

#include <objbase.h>

#ifdef _DEBUG
#define new DEBUG_NEW
#endif

BEGIN_MESSAGE_MAP(CMyPaintApp, CWinApp)
END_MESSAGE_MAP()

CMyPaintApp theApp;

CMyPaintApp::CMyPaintApp()
{
}

BOOL CMyPaintApp::InitInstance()
{
    const HRESULT hrCom = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    if (SUCCEEDED(hrCom))
    {
        m_comInitialized = true;
    }

    INITCOMMONCONTROLSEX icc{};
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_WIN95_CLASSES;
    ::InitCommonControlsEx(&icc);

    CWinApp::InitInstance();

    CMyPaintDlg dlg;
    m_pMainWnd = &dlg;
    dlg.DoModal();
    m_pMainWnd = nullptr;

    return FALSE;
}

int CMyPaintApp::ExitInstance()
{
    const int result = CWinApp::ExitInstance();
    if (m_comInitialized)
    {
        ::CoUninitialize();
        m_comInitialized = false;
    }
    return result;
}
