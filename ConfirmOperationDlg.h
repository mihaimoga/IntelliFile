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

#pragma once

// CConfirmOperationDlg dialog

class CConfirmOperationDlg : public CDialogEx
{
	DECLARE_DYNAMIC(CConfirmOperationDlg)

public:
	enum class Operation
	{
		Copy,
		Move,
		Delete
	};

public:
	CConfirmOperationDlg(CWnd* pParent = nullptr);   // standard constructor
	virtual ~CConfirmOperationDlg();

// Dialog Data
#ifdef AFX_DESIGN_TIME
	enum { IDD = IDD_ConfirmOperationDlg };
#endif

public:
	Operation m_nOperation;
	CString m_strSource;
	CString m_strDestination;
	CStringArray m_arrItems;
	bool m_bDoNotAskAgain;

protected:
	CStatic m_ctrlPrompt;
	CEdit m_ctrlSource;
	CStatic m_ctrlDestinationLabel;
	CEdit m_ctrlDestination;
	CListBox m_listItems;
	CButton m_ctrlDoNotAskAgain;

protected:
	virtual void DoDataExchange(CDataExchange* pDX);    // DDX/DDV support
	virtual BOOL OnInitDialog();
	virtual void OnOK();
	void HideDestination();

	DECLARE_MESSAGE_MAP()
};
