#include "pch.h"
#include "MyPaint.h"
#include "MyPaintDlg.h"

#include <objbase.h>
#include <shellapi.h>

#include <string>
#include <utility>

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

    std::wstring initialFilePath;
    int argc = 0;
    if (LPWSTR* argv = ::CommandLineToArgvW(::GetCommandLineW(), &argc))
    {
        if (argc >= 2 && argv[1] && argv[1][0] != L'\0')
        {
            const DWORD needed = ::GetFullPathNameW(argv[1], 0, nullptr, nullptr);
            if (needed > 0)
            {
                std::wstring resolved(static_cast<size_t>(needed), L'\0');
                const DWORD written = ::GetFullPathNameW(argv[1], needed, resolved.data(), nullptr);
                if (written > 0 && written < needed)
                {
                    resolved.resize(static_cast<size_t>(written));
                    initialFilePath = std::move(resolved);
                }
                else
                {
                    initialFilePath = argv[1];
                }
            }
            else
            {
                initialFilePath = argv[1];
            }
        }
        ::LocalFree(argv);
    }

    CMyPaintDlg dlg;
    if (!initialFilePath.empty())
    {
        dlg.SetInitialFilePath(initialFilePath);
    }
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
