/* Copyright (C) 2022-2027 Stefan-Mihai MOGA
This file is part of IntelliFile application developed by Stefan-Mihai MOGA.
IntelliFile is an alternative Windows version to the famous Total Commander!

IntelliFile is free software: you can redistribute it and/or modify it
under the terms of the GNU General Public License as published by the Open
Source Initiative, either version 3 of the License, or any later version.

IntelliFile is distributed in the hope that it will be useful, but
WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY
or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.

You should have received a copy of the GNU General Public License along with
IntelliFile. If not, see <http://www.opensource.org/licenses/gpl-3.0.html>*/

// ConfirmOperationDlg.cpp : implementation file
//

#include "stdafx.h"
#include "IntelliFile.h"
#include "ConfirmOperationDlg.h"

// CConfirmOperationDlg dialog

IMPLEMENT_DYNAMIC(CConfirmOperationDlg, CDialogEx)

CConfirmOperationDlg::CConfirmOperationDlg(CWnd* pParent /*=nullptr*/)
	: CDialogEx(IDD_ConfirmOperationDlg, pParent)
	, m_nOperation{ Operation::Copy }
	, m_bDoNotAskAgain{ false }
{
}

CConfirmOperationDlg::~CConfirmOperationDlg()
{
}

void CConfirmOperationDlg::DoDataExchange(CDataExchange* pDX)
{
	CDialogEx::DoDataExchange(pDX);
	DDX_Control(pDX, IDC_CONFIRM_PROMPT, m_ctrlPrompt);
	DDX_Control(pDX, IDC_CONFIRM_SOURCE, m_ctrlSource);
	DDX_Control(pDX, IDC_CONFIRM_DESTINATION_LABEL, m_ctrlDestinationLabel);
	DDX_Control(pDX, IDC_CONFIRM_DESTINATION, m_ctrlDestination);
	DDX_Control(pDX, IDC_CONFIRM_ITEMS, m_listItems);
	DDX_Control(pDX, IDC_CONFIRM_DO_NOT_ASK_AGAIN, m_ctrlDoNotAskAgain);
}

BEGIN_MESSAGE_MAP(CConfirmOperationDlg, CDialogEx)
END_MESSAGE_MAP()

// CConfirmOperationDlg message handlers

BOOL CConfirmOperationDlg::OnInitDialog()
{
	CDialogEx::OnInitDialog();

	CString strCaption;
	CString strButton;
	CString strVerb;
	switch (m_nOperation)
	{
		case Operation::Copy:
		{
			strCaption = _T("Confirm Copy");
			strButton = _T("Copy");
			strVerb = _T("copy");
			break;
		}
		case Operation::Move:
		{
			strCaption = _T("Confirm Move");
			strButton = _T("Move");
			strVerb = _T("move");
			break;
		}
		case Operation::Delete:
		{
			strCaption = _T("Confirm Delete");
			strButton = _T("Delete");
			strVerb = _T("permanently delete");
			break;
		}
	}

	const int nCount = static_cast<int>(m_arrItems.GetCount());
	CString strPrompt;
	if (nCount == 1)
	{
		strPrompt.Format(_T("Do you want to %s the selected item?"), strVerb.GetString());
	}
	else
	{
		strPrompt.Format(_T("Do you want to %s the %d selected items?"), strVerb.GetString(), nCount);
	}

	SetWindowText(strCaption);
	SetDlgItemText(IDOK, strButton);
	m_ctrlPrompt.SetWindowText(strPrompt);
	m_ctrlSource.SetWindowText(m_strSource);
	for (int nIndex = 0; nIndex < nCount; ++nIndex)
	{
		m_listItems.AddString(m_arrItems.GetAt(nIndex));
	}

	if (m_nOperation == Operation::Delete)
	{
		HideDestination(); // a deletion has no destination
	}
	else
	{
		m_ctrlDestination.SetWindowText(m_strDestination);
	}

	GotoDlgCtrl(GetDlgItem(IDOK));
	return FALSE;  // the focus is set on the default button
}

void CConfirmOperationDlg::OnOK()
{
	m_bDoNotAskAgain = (m_ctrlDoNotAskAgain.GetCheck() == BST_CHECKED);
	CDialogEx::OnOK();
}

void CConfirmOperationDlg::HideDestination()
{
	CRect rectSource;
	CRect rectDestination;
	CRect rectItems;
	m_ctrlSource.GetWindowRect(rectSource);
	m_ctrlDestination.GetWindowRect(rectDestination);
	m_listItems.GetWindowRect(rectItems);
	ScreenToClient(rectItems);

	// the list of items takes over the room left by the destination row
	const int nRowHeight = rectDestination.top - rectSource.top;
	m_ctrlDestinationLabel.ShowWindow(SW_HIDE);
	m_ctrlDestination.ShowWindow(SW_HIDE);
	m_listItems.SetWindowPos(nullptr, rectItems.left, rectItems.top - nRowHeight, rectItems.Width(), rectItems.Height() + nRowHeight, SWP_NOZORDER);
}
