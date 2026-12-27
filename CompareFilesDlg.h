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

#include "ScintillaCtrl.h"
#include "FileDiff.h"

// CCompareFilesDlg dialog

class CCompareFilesDlg : public CDialogEx
{
	DECLARE_DYNAMIC(CCompareFilesDlg)

public:
	CCompareFilesDlg(CWnd* pParent = nullptr);   // standard constructor
	virtual ~CCompareFilesDlg();

// Dialog Data
#ifdef AFX_DESIGN_TIME
	enum { IDD = IDD_CompareFilesDlg };
#endif

public:
	CString m_strLeftPath;
	CString m_strRightPath;

public:
	// Compares the files before showing the dialog; nothing is shown when the files cannot be compared or have no differences.
	virtual INT_PTR DoModal();

protected:
	enum class HorizontalAnchor
	{
		Fixed,
		Stretch,
		Move,
		StretchLeftHalf,	// the left pane takes half of the extra width
		StretchRightHalf	// the right pane takes the other half
	};

	enum class VerticalAnchor
	{
		Fixed,
		Stretch,
		Move
	};

	struct ControlLayout
	{
		UINT nID;
		HorizontalAnchor horizontal;
		VerticalAnchor vertical;
		CRect rect;		// the position in the dialog template
	};

	static constexpr size_t NoBlock = static_cast<size_t>(-1);

protected:
	Scintilla::CScintillaCtrl m_ctrlLeft;
	Scintilla::CScintillaCtrl m_ctrlRight;
	CStatic m_ctrlLeftPath;
	CStatic m_ctrlRightPath;
	CStatic m_ctrlStatus;
	CButton m_ctrlPrevious;
	CButton m_ctrlNext;

	FileDiff::TextComparison m_comparison;
	FileDiff::PaneText m_leftPane;
	FileDiff::PaneText m_rightPane;
	FileDiff::Encoding m_leftEncoding;
	FileDiff::Encoding m_rightEncoding;
	size_t m_nMaxLineNumber;	// the width of the line numbers margin
	size_t m_nMaxColumns;		// the width of the horizontal scroll bar
	size_t m_nCurrentBlock;
	size_t m_nCaretRow;
	Scintilla::Line m_nFirstLine;						// the scroll position the two panes agree on
	Scintilla::CScintillaCtrl::pixels m_nXOffset;
	bool m_bSynchronizing;
	CString m_strStatus;

	std::vector<ControlLayout> m_arrLayout;
	CSize m_sizeClient;
	CSize m_sizeMinTrack;

protected:
	virtual void DoDataExchange(CDataExchange* pDX);    // DDX/DDV support
	virtual BOOL OnInitDialog();
	virtual BOOL PreTranslateMessage(MSG* pMsg);
	afx_msg void OnSize(UINT nType, int cx, int cy);
	afx_msg void OnGetMinMaxInfo(MINMAXINFO* pMinMaxInfo);
	afx_msg void OnDestroy();
	afx_msg void OnLeftUpdateUI(NMHDR* pNMHDR, LRESULT* pResult);
	afx_msg void OnRightUpdateUI(NMHDR* pNMHDR, LRESULT* pResult);
	afx_msg void OnLeftZoom(NMHDR* pNMHDR, LRESULT* pResult);
	afx_msg void OnRightZoom(NMHDR* pNMHDR, LRESULT* pResult);
	afx_msg void OnPreviousDifference();
	afx_msg void OnNextDifference();

	bool Prepare(CString& strMessage, UINT& nIcon);
	void CaptureLayout();
	void RestoreWindowSize();
	void InitializePane(Scintilla::CScintillaCtrl& ctrlPane, FileDiff::PaneText& pane, bool bRightSide);
	void UpdateMetrics();
	void SynchronizePanes(const Scintilla::NotificationData& notification, Scintilla::CScintillaCtrl& ctrlSource, Scintilla::CScintillaCtrl& ctrlOther);
	void SynchronizeZoom(Scintilla::CScintillaCtrl& ctrlSource, Scintilla::CScintillaCtrl& ctrlOther);
	size_t FindBlockAt(size_t nRow) const;
	size_t FindNextBlock(size_t nRow) const;
	size_t FindPreviousBlock(size_t nRow) const;
	void GotoBlock(size_t nBlock);
	void UpdateCurrentBlock();
	void MarkCurrentBlock();
	void UpdateStatus();
	void EnableButton(CButton& ctrlButton, bool bEnable);

	DECLARE_MESSAGE_MAP()
};
