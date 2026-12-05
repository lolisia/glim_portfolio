#pragma once

#ifndef __AFXWIN_H__
#error "PCH에 대해 이 파일을 포함하기 전에 'pch.h'를 포함합니다."
#endif

#include "Resource.h"

class CMyPaintApp : public CWinApp
{
public:
    CMyPaintApp();

    BOOL InitInstance() override;
    int ExitInstance() override;

    DECLARE_MESSAGE_MAP()

private:
    bool m_comInitialized = false;
};

extern CMyPaintApp theApp;
