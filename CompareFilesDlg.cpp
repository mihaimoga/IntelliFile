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

// CompareFilesDlg.cpp : implementation file
//

#include "stdafx.h"
#include "IntelliFile.h"
#include "CompareFilesDlg.h"
#include <charconv>

namespace
{
	constexpr ULONGLONG BytesPerMegabyte = 1024 * 1024;
	constexpr ULONGLONG MaxFileSize = 32 * BytesPerMegabyte;
	constexpr int DefaultSizePercent = 80;
	constexpr int ContextRows = 3;	// the rows shown above a difference when it is selected

	constexpr int NoMarker = -1;
	constexpr int MarkerChanged = 0;
	constexpr int MarkerLeftOnly = 1;
	constexpr int MarkerRightOnly = 2;
	constexpr int MarkerFiller = 3;
	constexpr int MarkerCurrent = 4;

	constexpr int MarginCurrent = 0;
	constexpr int MarginLineNumbers = 1;
	constexpr int MarginUnused = 2;
	constexpr int CurrentMarginWidth = 8;
	constexpr int LineNumberPadding = 12;
	constexpr int ScrollPadding = 32;
	constexpr size_t MaxScrollColumns = 1 << 20;
	constexpr int TabWidth = 4;
	constexpr size_t ControlCharColumns = 6;

	constexpr int StyleDefault = static_cast<int>(Scintilla::StylesCommon::Default);
	constexpr int StyleLineNumber = static_cast<int>(Scintilla::StylesCommon::LineNumber);
	constexpr int IndicatorChangedWord = static_cast<int>(Scintilla::IndicatorNumbers::Container);

	constexpr char FontName[] = "Consolas";
	constexpr int FontSize = 10;

	constexpr COLORREF TextColor = RGB(0, 0, 0);
	constexpr COLORREF PaneBackColor = RGB(255, 255, 255);
	constexpr COLORREF LineNumberColor = RGB(110, 110, 110);
	constexpr COLORREF LineNumberBackColor = RGB(240, 240, 240);
	constexpr COLORREF ChangedColor = RGB(255, 243, 190);
	constexpr COLORREF LeftOnlyColor = RGB(255, 222, 222);
	constexpr COLORREF RightOnlyColor = RGB(220, 245, 220);
	constexpr COLORREF FillerColor = RGB(232, 232, 232);
	constexpr COLORREF CurrentColor = RGB(0, 90, 180);
	constexpr COLORREF ChangedWordColor = RGB(255, 140, 0);
	constexpr int ChangedWordFillAlpha = 90;
	constexpr int ChangedWordOutlineAlpha = 170;

	bool HasUpdate(Scintilla::Update updated, Scintilla::Update flag)
	{
		return (static_cast<int>(updated) & static_cast<int>(flag)) != 0;
	}

	int CountDigits(size_t nValue)
	{
		int nDigits = 1;
		while (nValue >= 10)
		{
			nValue /= 10;
			++nDigits;
		}
		return nDigits;
	}

	// An upper bound of the width of the widest line, measured in characters of the fixed pitch font.
	size_t CountMaxColumns(const std::string& strText)
	{
		size_t nMaxColumns = 0;
		size_t nColumns = 0;
		for (const char chValue : strText)
		{
			if (chValue == '\n')
			{
				nMaxColumns = (std::max)(nMaxColumns, nColumns);
				nColumns = 0;
			}
			else if (chValue == '\t')
			{
				nColumns += static_cast<size_t>(TabWidth);
			}
			else if ((static_cast<unsigned char>(chValue) < ' ') || (chValue == '\x7F'))
			{
				nColumns += ControlCharColumns;
			}
			else
			{
				++nColumns;
			}
		}
		return (std::max)(nMaxColumns, nColumns);
	}

	int MarkerForRow(FileDiff::RowKind kind, bool bRightSide)
	{
		switch (kind)
		{
			case FileDiff::RowKind::Changed:
			{
				return MarkerChanged;
			}
			case FileDiff::RowKind::LeftOnly:
			{
				return bRightSide ? MarkerFiller : MarkerLeftOnly;
			}
			case FileDiff::RowKind::RightOnly:
			{
				return bRightSide ? MarkerRightOnly : MarkerFiller;
			}
			case FileDiff::RowKind::Equal:
				break;
		}
		return NoMarker;
	}

	void DefineMarker(Scintilla::CScintillaCtrl& ctrlPane, int nMarker, Scintilla::MarkerSymbol symbol, COLORREF color)
	{
		ctrlPane.MarkerDefine(nMarker, symbol);
		ctrlPane.MarkerSetFore(nMarker, color);
		ctrlPane.MarkerSetBack(nMarker, color);
	}

	bool ReadFileContent(const CString& strPath, std::string& strContent, CString& strMessage)
	{
		try
		{
			CFile file(strPath, CFile::modeRead | CFile::shareDenyNone);
			const ULONGLONG nLength = file.GetLength();
			if (nLength > MaxFileSize)
			{
				strMessage.Format(_T("The file is too large to be compared (the limit is %llu MB):\n\n%s"), MaxFileSize / BytesPerMegabyte, strPath.GetString());
				return false;
			}
			strContent.resize(static_cast<size_t>(nLength));
			const UINT nRead = file.Read(strContent.data(), static_cast<UINT>(nLength));
			strContent.resize(nRead);
			return true;
		}
		catch (CFileException* pException)
		{
			TCHAR szCause[256] = { 0 };
			pException->GetErrorMessage(szCause, static_cast<UINT>(std::size(szCause)));
			pException->Delete();
			strMessage.Format(_T("Cannot read the file:\n\n%s\n\n%s"), strPath.GetString(), szCause);
			return false;
		}
	}
}

// CCompareFilesDlg dialog

IMPLEMENT_DYNAMIC(CCompareFilesDlg, CDialogEx)

CCompareFilesDlg::CCompareFilesDlg(CWnd* pParent /*=nullptr*/)
	: CDialogEx(IDD_CompareFilesDlg, pParent)
	, m_leftEncoding{ FileDiff::Encoding::Utf8 }
	, m_rightEncoding{ FileDiff::Encoding::Utf8 }
	, m_nMaxLineNumber{ 0 }
	, m_nMaxColumns{ 0 }
	, m_nCurrentBlock{ NoBlock }
	, m_nCaretRow{ 0 }
	, m_nFirstLine{ 0 }
	, m_nXOffset{ 0 }
	, m_bSynchronizing{ false }
	, m_sizeClient{ 0, 0 }
	, m_sizeMinTrack{ 0, 0 }
{
}

CCompareFilesDlg::~CCompareFilesDlg()
{
}

void CCompareFilesDlg::DoDataExchange(CDataExchange* pDX)
{
	CDialogEx::DoDataExchange(pDX);
	DDX_Control(pDX, IDC_COMPARE_LEFT_PATH, m_ctrlLeftPath);
	DDX_Control(pDX, IDC_COMPARE_RIGHT_PATH, m_ctrlRightPath);
	DDX_Control(pDX, IDC_COMPARE_LEFT, m_ctrlLeft);
	DDX_Control(pDX, IDC_COMPARE_RIGHT, m_ctrlRight);
	DDX_Control(pDX, IDC_COMPARE_STATUS, m_ctrlStatus);
	DDX_Control(pDX, IDC_COMPARE_PREVIOUS, m_ctrlPrevious);
	DDX_Control(pDX, IDC_COMPARE_NEXT, m_ctrlNext);
}

BEGIN_MESSAGE_MAP(CCompareFilesDlg, CDialogEx)
	ON_WM_SIZE()
	ON_WM_GETMINMAXINFO()
	ON_WM_DESTROY()
	ON_NOTIFY(SCN_UPDATEUI, IDC_COMPARE_LEFT, &CCompareFilesDlg::OnLeftUpdateUI)
	ON_NOTIFY(SCN_UPDATEUI, IDC_COMPARE_RIGHT, &CCompareFilesDlg::OnRightUpdateUI)
	ON_NOTIFY(SCN_ZOOM, IDC_COMPARE_LEFT, &CCompareFilesDlg::OnLeftZoom)
	ON_NOTIFY(SCN_ZOOM, IDC_COMPARE_RIGHT, &CCompareFilesDlg::OnRightZoom)
	ON_BN_CLICKED(IDC_COMPARE_PREVIOUS, &CCompareFilesDlg::OnPreviousDifference)
	ON_BN_CLICKED(IDC_COMPARE_NEXT, &CCompareFilesDlg::OnNextDifference)
END_MESSAGE_MAP()

// CCompareFilesDlg message handlers

INT_PTR CCompareFilesDlg::DoModal()
{
	CString strMessage;
	UINT nIcon = MB_ICONINFORMATION;
	bool bReady = false;
	{
		CWaitCursor waitCursor;
		bReady = Prepare(strMessage, nIcon);
	}
	if (!bReady)
	{
		AfxMessageBox(strMessage, nIcon);
		return IDCANCEL;
	}
	return CDialogEx::DoModal();
}

bool CCompareFilesDlg::Prepare(CString& strMessage, UINT& nIcon)
{
	nIcon = MB_ICONWARNING;
	try
	{
		std::string strLeftContent;
		std::string strRightContent;
		if (!ReadFileContent(m_strLeftPath, strLeftContent, strMessage) || !ReadFileContent(m_strRightPath, strRightContent, strMessage))
		{
			return false;
		}

		nIcon = MB_ICONINFORMATION;
		if (strLeftContent == strRightContent)
		{
			strMessage = _T("The files are identical.");
			return false;
		}

		FileDiff::DecodedText leftText = FileDiff::DecodeText(strLeftContent);
		FileDiff::DecodedText rightText = FileDiff::DecodeText(strRightContent);
		if (leftText.binary || rightText.binary)
		{
			const auto position = std::mismatch(strLeftContent.begin(), strLeftContent.end(), strRightContent.begin(), strRightContent.end());
			const ULONGLONG nOffset = static_cast<ULONGLONG>(position.first - strLeftContent.begin());
			strMessage.Format(_T("The files are different, but they cannot be compared as text because at least one of them is a binary file.\n\nThe first difference is at offset %llu (0x%llX)."), nOffset, nOffset);
			return false;
		}
		std::string().swap(strLeftContent);
		std::string().swap(strRightContent);

		m_leftEncoding = leftText.encoding;
		m_rightEncoding = rightText.encoding;
		m_comparison = FileDiff::CompareTexts(std::move(leftText.text), std::move(rightText.text));
		if (m_comparison.blocks.empty())
		{
			strMessage.Format(_T("The files contain the same text; they differ only in the line endings or in the encoding.\n\nLeft file: %s\nRight file: %s"), FileDiff::EncodingName(m_leftEncoding), FileDiff::EncodingName(m_rightEncoding));
			return false;
		}

		m_nMaxLineNumber = (std::max)(m_comparison.leftLines.size(), m_comparison.rightLines.size());
		m_leftPane = FileDiff::BuildPaneText(m_comparison, false);
		m_rightPane = FileDiff::BuildPaneText(m_comparison, true);

		// the editors keep their own copy of the text; only the rows and the blocks are needed from now on
		std::wstring().swap(m_comparison.leftText);
		std::wstring().swap(m_comparison.rightText);
		std::vector<FileDiff::Range>().swap(m_comparison.leftLines);
		std::vector<FileDiff::Range>().swap(m_comparison.rightLines);
		std::vector<FileDiff::Highlight>().swap(m_comparison.highlights);
		return true;
	}
	catch (const std::bad_alloc&)
	{
		nIcon = MB_ICONWARNING;
		strMessage = _T("There is not enough memory to compare the files.");
		return false;
	}
}

BOOL CCompareFilesDlg::OnInitDialog()
{
	CDialogEx::OnInitDialog();

	CWaitCursor waitCursor;
	CaptureLayout();
	InitializePane(m_ctrlLeft, m_leftPane, false);
	InitializePane(m_ctrlRight, m_rightPane, true);
	UpdateMetrics();

	m_ctrlLeftPath.SetWindowText(m_strLeftPath + _T("  (") + FileDiff::EncodingName(m_leftEncoding) + _T(")"));
	m_ctrlRightPath.SetWindowText(m_strRightPath + _T("  (") + FileDiff::EncodingName(m_rightEncoding) + _T(")"));

	RestoreWindowSize();
	GotoBlock(0);
	m_ctrlLeft.SetFocus();
	return FALSE;  // the focus is set on the left pane
}

void CCompareFilesDlg::CaptureLayout()
{
	CRect rectClient;
	GetClientRect(rectClient);
	m_sizeClient = rectClient.Size();

	m_arrLayout =
	{
		{ IDC_COMPARE_LEFT_PATH, HorizontalAnchor::StretchLeftHalf, VerticalAnchor::Fixed, CRect() },
		{ IDC_COMPARE_RIGHT_PATH, HorizontalAnchor::StretchRightHalf, VerticalAnchor::Fixed, CRect() },
		{ IDC_COMPARE_LEFT, HorizontalAnchor::StretchLeftHalf, VerticalAnchor::Stretch, CRect() },
		{ IDC_COMPARE_RIGHT, HorizontalAnchor::StretchRightHalf, VerticalAnchor::Stretch, CRect() },
		{ IDC_COMPARE_STATUS, HorizontalAnchor::Stretch, VerticalAnchor::Move, CRect() },
		{ IDC_COMPARE_PREVIOUS, HorizontalAnchor::Move, VerticalAnchor::Move, CRect() },
		{ IDC_COMPARE_NEXT, HorizontalAnchor::Move, VerticalAnchor::Move, CRect() },
		{ IDOK, HorizontalAnchor::Move, VerticalAnchor::Move, CRect() }
	};
	for (ControlLayout& layout : m_arrLayout)
	{
		CWnd* pControl = GetDlgItem(layout.nID);
		ASSERT(pControl != nullptr);
		pControl->GetWindowRect(layout.rect);
		ScreenToClient(layout.rect);
	}
}

void CCompareFilesDlg::RestoreWindowSize()
{
	CRect rectWindow;
	GetWindowRect(rectWindow);
	m_sizeMinTrack = rectWindow.Size();

	MONITORINFO monitorInfo{};
	monitorInfo.cbSize = sizeof(MONITORINFO);
	if (!::GetMonitorInfo(::MonitorFromWindow(GetSafeHwnd(), MONITOR_DEFAULTTONEAREST), &monitorInfo))
	{
		return;
	}

	const CRect rectWork(monitorInfo.rcWork);
	const int nMinWidth = static_cast<int>(m_sizeMinTrack.cx);
	const int nMinHeight = static_cast<int>(m_sizeMinTrack.cy);
	int nWidth = theApp.GetInt(_T("CompareWidth"), -1);
	int nHeight = theApp.GetInt(_T("CompareHeight"), -1);
	if ((nWidth <= 0) || (nHeight <= 0))
	{
		nWidth = rectWork.Width() * DefaultSizePercent / 100;
		nHeight = rectWork.Height() * DefaultSizePercent / 100;
	}
	nWidth = std::clamp(nWidth, nMinWidth, (std::max)(nMinWidth, static_cast<int>(rectWork.Width())));
	nHeight = std::clamp(nHeight, nMinHeight, (std::max)(nMinHeight, static_cast<int>(rectWork.Height())));
	MoveWindow(0, 0, nWidth, nHeight, FALSE);
	CenterWindow();
}

void CCompareFilesDlg::InitializePane(Scintilla::CScintillaCtrl& ctrlPane, FileDiff::PaneText& pane, bool bRightSide)
{
	ctrlPane.SetCodePage(Scintilla::CpUtf8);
	ctrlPane.SetUndoCollection(FALSE);

	ctrlPane.StyleSetFont(StyleDefault, FontName);
	ctrlPane.StyleSetSize(StyleDefault, FontSize);
	ctrlPane.StyleSetFore(StyleDefault, TextColor);
	ctrlPane.StyleSetBack(StyleDefault, PaneBackColor);
	ctrlPane.StyleClearAll();
	ctrlPane.StyleSetFore(StyleLineNumber, LineNumberColor);
	ctrlPane.StyleSetBack(StyleLineNumber, LineNumberBackColor);
	ctrlPane.SetWrapMode(Scintilla::Wrap::None);
	ctrlPane.SetTabWidth(TabWidth);
	ctrlPane.SetScrollWidthTracking(FALSE);

	// the bar that marks the current difference
	ctrlPane.SetMarginTypeN(MarginCurrent, Scintilla::MarginType::Symbol);
	ctrlPane.SetMarginMaskN(MarginCurrent, 1 << MarkerCurrent);
	ctrlPane.SetMarginWidthN(MarginCurrent, CurrentMarginWidth);

	// the numbers of the lines of the file; the filler rows have no number, so the line numbers of the editor cannot be used
	ctrlPane.SetMarginTypeN(MarginLineNumbers, Scintilla::MarginType::RText);
	ctrlPane.SetMarginMaskN(MarginLineNumbers, 0);
	ctrlPane.MarginSetStyleOffset(StyleLineNumber);
	ctrlPane.SetMarginWidthN(MarginUnused, 0);

	DefineMarker(ctrlPane, MarkerChanged, Scintilla::MarkerSymbol::Background, ChangedColor);
	DefineMarker(ctrlPane, MarkerLeftOnly, Scintilla::MarkerSymbol::Background, LeftOnlyColor);
	DefineMarker(ctrlPane, MarkerRightOnly, Scintilla::MarkerSymbol::Background, RightOnlyColor);
	DefineMarker(ctrlPane, MarkerFiller, Scintilla::MarkerSymbol::Background, FillerColor);
	DefineMarker(ctrlPane, MarkerCurrent, Scintilla::MarkerSymbol::LeftRect, CurrentColor);

	ctrlPane.IndicSetStyle(IndicatorChangedWord, Scintilla::IndicatorStyle::StraightBox);
	ctrlPane.IndicSetFore(IndicatorChangedWord, ChangedWordColor);
	ctrlPane.IndicSetAlpha(IndicatorChangedWord, static_cast<Scintilla::Alpha>(ChangedWordFillAlpha));
	ctrlPane.IndicSetOutlineAlpha(IndicatorChangedWord, static_cast<Scintilla::Alpha>(ChangedWordOutlineAlpha));
	ctrlPane.IndicSetUnder(IndicatorChangedWord, TRUE);

	ctrlPane.AddText(static_cast<Scintilla::Position>(pane.utf8.size()), pane.utf8.data());
	ctrlPane.EmptyUndoBuffer();
	m_nMaxColumns = (std::max)(m_nMaxColumns, CountMaxColumns(pane.utf8));

	ctrlPane.SetIndicatorCurrent(IndicatorChangedWord);
	for (const FileDiff::Range& range : pane.highlights)
	{
		ctrlPane.IndicatorFillRange(static_cast<Scintilla::Position>(range.start), static_cast<Scintilla::Position>(range.length));
	}

	std::array<char, 24> szNumber{};
	for (size_t nRow = 0; nRow < m_comparison.rows.size(); ++nRow)
	{
		const FileDiff::Row& row = m_comparison.rows[nRow];
		const Scintilla::Line nLine = static_cast<Scintilla::Line>(nRow);
		const int nMarker = MarkerForRow(row.kind, bRightSide);
		if (nMarker != NoMarker)
		{
			ctrlPane.MarkerAdd(nLine, nMarker);
		}

		const size_t nFileLine = bRightSide ? row.right : row.left;
		if (nFileLine != FileDiff::NoLine)
		{
			const std::to_chars_result result = std::to_chars(szNumber.data(), szNumber.data() + szNumber.size() - 1, nFileLine + 1);
			*result.ptr = '\0';
			ctrlPane.MarginSetText(nLine, szNumber.data());
		}
	}

	ctrlPane.SetReadOnly(TRUE);
	pane = FileDiff::PaneText{};
}

void CCompareFilesDlg::UpdateMetrics()
{
	const std::string strDigits(static_cast<size_t>(CountDigits(m_nMaxLineNumber)), '9');
	const int nNumbersWidth = static_cast<int>(m_ctrlLeft.TextWidth(StyleLineNumber, strDigits.c_str())) + LineNumberPadding;
	const int nCharWidth = static_cast<int>(m_ctrlLeft.TextWidth(StyleDefault, "X"));
	const int nScrollWidth = static_cast<int>((std::min)(m_nMaxColumns, MaxScrollColumns)) * nCharWidth + ScrollPadding;

	// both panes have the same range, so that they can be scrolled together
	for (Scintilla::CScintillaCtrl* pPane : { &m_ctrlLeft, &m_ctrlRight })
	{
		pPane->SetMarginWidthN(MarginLineNumbers, nNumbersWidth);
		pPane->SetScrollWidth(nScrollWidth);
	}
}

BOOL CCompareFilesDlg::PreTranslateMessage(MSG* pMsg)
{
	// a pane wants all the keys, so the dialog never sees the Tab and Escape keys of the pane
	if (pMsg->message == WM_SYSKEYDOWN)
	{
		if (pMsg->wParam == VK_DOWN)
		{
			OnNextDifference();
			return TRUE;
		}
		if (pMsg->wParam == VK_UP)
		{
			OnPreviousDifference();
			return TRUE;
		}
	}
	else if (pMsg->message == WM_KEYDOWN)
	{
		if (pMsg->wParam == VK_ESCAPE)
		{
			OnCancel();
			return TRUE;
		}
		if ((pMsg->wParam == VK_TAB) && ((pMsg->hwnd == m_ctrlLeft.GetSafeHwnd()) || (pMsg->hwnd == m_ctrlRight.GetSafeHwnd())))
		{
			const bool bBackwards = (::GetKeyState(VK_SHIFT) & 0x8000) != 0;
			GotoDlgCtrl(GetNextDlgTabItem(CWnd::FromHandle(pMsg->hwnd), bBackwards ? TRUE : FALSE));
			return TRUE;
		}
	}
	return CDialogEx::PreTranslateMessage(pMsg);
}

void CCompareFilesDlg::OnSize(UINT nType, int cx, int cy)
{
	CDialogEx::OnSize(nType, cx, cy);

	if (m_arrLayout.empty() || (nType == SIZE_MINIMIZED))
	{
		return;
	}

	const int nDeltaWidth = cx - static_cast<int>(m_sizeClient.cx);
	const int nDeltaHeight = cy - static_cast<int>(m_sizeClient.cy);
	const int nLeftShare = nDeltaWidth / 2;
	for (const ControlLayout& layout : m_arrLayout)
	{
		CRect rect = layout.rect;
		switch (layout.horizontal)
		{
			case HorizontalAnchor::Stretch:
			{
				rect.right += nDeltaWidth;
				break;
			}
			case HorizontalAnchor::Move:
			{
				rect.OffsetRect(nDeltaWidth, 0);
				break;
			}
			case HorizontalAnchor::StretchLeftHalf:
			{
				rect.right += nLeftShare;
				break;
			}
			case HorizontalAnchor::StretchRightHalf:
			{
				rect.left += nLeftShare;
				rect.right += nDeltaWidth;
				break;
			}
			case HorizontalAnchor::Fixed:
				break;
		}
		switch (layout.vertical)
		{
			case VerticalAnchor::Stretch:
			{
				rect.bottom += nDeltaHeight;
				break;
			}
			case VerticalAnchor::Move:
			{
				rect.OffsetRect(0, nDeltaHeight);
				break;
			}
			case VerticalAnchor::Fixed:
				break;
		}

		CWnd* pControl = GetDlgItem(layout.nID);
		if (pControl != nullptr)
		{
			pControl->SetWindowPos(nullptr, rect.left, rect.top, rect.Width(), rect.Height(), SWP_NOZORDER | SWP_NOACTIVATE);
		}
	}
}

void CCompareFilesDlg::OnGetMinMaxInfo(MINMAXINFO* pMinMaxInfo)
{
	// the message is also sent while the dialog is being created
	if (m_sizeMinTrack.cx > 0)
	{
		pMinMaxInfo->ptMinTrackSize.x = m_sizeMinTrack.cx;
		pMinMaxInfo->ptMinTrackSize.y = m_sizeMinTrack.cy;
	}
	CDialogEx::OnGetMinMaxInfo(pMinMaxInfo);
}

void CCompareFilesDlg::OnDestroy()
{
	WINDOWPLACEMENT placement{};
	placement.length = sizeof(WINDOWPLACEMENT);
	if (GetWindowPlacement(&placement))
	{
		const CRect rectNormal(placement.rcNormalPosition);
		theApp.WriteInt(_T("CompareWidth"), rectNormal.Width());
		theApp.WriteInt(_T("CompareHeight"), rectNormal.Height());
	}

	CDialogEx::OnDestroy();
}

void CCompareFilesDlg::OnLeftUpdateUI(NMHDR* pNMHDR, LRESULT* pResult)
{
	SynchronizePanes(*reinterpret_cast<const Scintilla::NotificationData*>(pNMHDR), m_ctrlLeft, m_ctrlRight);
	*pResult = 0;
}

void CCompareFilesDlg::OnRightUpdateUI(NMHDR* pNMHDR, LRESULT* pResult)
{
	SynchronizePanes(*reinterpret_cast<const Scintilla::NotificationData*>(pNMHDR), m_ctrlRight, m_ctrlLeft);
	*pResult = 0;
}

void CCompareFilesDlg::OnLeftZoom(NMHDR* /*pNMHDR*/, LRESULT* pResult)
{
	SynchronizeZoom(m_ctrlLeft, m_ctrlRight);
	*pResult = 0;
}

void CCompareFilesDlg::OnRightZoom(NMHDR* /*pNMHDR*/, LRESULT* pResult)
{
	SynchronizeZoom(m_ctrlRight, m_ctrlLeft);
	*pResult = 0;
}

void CCompareFilesDlg::OnPreviousDifference()
{
	const size_t nBlock = FindPreviousBlock(m_nCaretRow);
	if (nBlock != NoBlock)
	{
		GotoBlock(nBlock);
	}
}

void CCompareFilesDlg::OnNextDifference()
{
	const size_t nBlock = FindNextBlock(m_nCaretRow);
	if (nBlock != NoBlock)
	{
		GotoBlock(nBlock);
	}
}

void CCompareFilesDlg::SynchronizePanes(const Scintilla::NotificationData& notification, Scintilla::CScintillaCtrl& ctrlSource, Scintilla::CScintillaCtrl& ctrlOther)
{
	if (m_bSynchronizing)
	{
		return;
	}

	// The pane that reports a position other than the agreed one has been scrolled by the user, so it drives the other pane.
	// The other pane reports the agreed position when it is repainted, which keeps it from undoing a newer scroll of the first pane.
	const Scintilla::Line nFirstLine = ctrlSource.GetFirstVisibleLine();
	const Scintilla::CScintillaCtrl::pixels nXOffset = ctrlSource.GetXOffset();
	if ((nFirstLine != m_nFirstLine) || (nXOffset != m_nXOffset))
	{
		m_nFirstLine = nFirstLine;
		m_nXOffset = nXOffset;
		m_bSynchronizing = true;
		ctrlOther.SetFirstVisibleLine(nFirstLine);
		ctrlOther.SetXOffset(nXOffset);
		m_bSynchronizing = false;
	}

	if (HasUpdate(notification.updated, Scintilla::Update::Selection))
	{
		m_nCaretRow = static_cast<size_t>(ctrlSource.LineFromPosition(ctrlSource.GetCurrentPos()));
		UpdateCurrentBlock();
	}
}

void CCompareFilesDlg::SynchronizeZoom(Scintilla::CScintillaCtrl& ctrlSource, Scintilla::CScintillaCtrl& ctrlOther)
{
	if (m_bSynchronizing)
	{
		return;
	}

	m_bSynchronizing = true;
	ctrlOther.SetZoom(ctrlSource.GetZoom());
	m_bSynchronizing = false;
	UpdateMetrics();
}

size_t CCompareFilesDlg::FindBlockAt(size_t nRow) const
{
	const std::vector<FileDiff::Block>& arrBlocks = m_comparison.blocks;
	const auto itNext = std::upper_bound(arrBlocks.begin(), arrBlocks.end(), nRow, [](size_t nValue, const FileDiff::Block& block)
		{
			return nValue < block.firstRow;
		});
	if (itNext == arrBlocks.begin())
	{
		return NoBlock;
	}
	const auto itBlock = itNext - 1;
	return (nRow < (itBlock->firstRow + itBlock->rowCount)) ? static_cast<size_t>(itBlock - arrBlocks.begin()) : NoBlock;
}

size_t CCompareFilesDlg::FindNextBlock(size_t nRow) const
{
	const std::vector<FileDiff::Block>& arrBlocks = m_comparison.blocks;
	const auto itNext = std::upper_bound(arrBlocks.begin(), arrBlocks.end(), nRow, [](size_t nValue, const FileDiff::Block& block)
		{
			return nValue < block.firstRow;
		});
	return (itNext == arrBlocks.end()) ? NoBlock : static_cast<size_t>(itNext - arrBlocks.begin());
}

size_t CCompareFilesDlg::FindPreviousBlock(size_t nRow) const
{
	const std::vector<FileDiff::Block>& arrBlocks = m_comparison.blocks;
	// the blocks that end before the row come first
	const auto itEnd = std::partition_point(arrBlocks.begin(), arrBlocks.end(), [nRow](const FileDiff::Block& block)
		{
			return (block.firstRow + block.rowCount) <= nRow;
		});
	return (itEnd == arrBlocks.begin()) ? NoBlock : static_cast<size_t>(itEnd - arrBlocks.begin()) - 1;
}

void CCompareFilesDlg::GotoBlock(size_t nBlock)
{
	ASSERT(nBlock < m_comparison.blocks.size());
	const Scintilla::Line nRow = static_cast<Scintilla::Line>(m_comparison.blocks[nBlock].firstRow);
	const Scintilla::Line nFirstLine = (std::max)(nRow - ContextRows, static_cast<Scintilla::Line>(0));

	m_bSynchronizing = true;
	for (Scintilla::CScintillaCtrl* pPane : { &m_ctrlLeft, &m_ctrlRight })
	{
		pPane->SetEmptySelection(pPane->PositionFromLine(nRow));
		pPane->SetFirstVisibleLine(nFirstLine);
		pPane->SetXOffset(0);
	}
	m_bSynchronizing = false;

	m_nFirstLine = m_ctrlLeft.GetFirstVisibleLine();
	m_nXOffset = m_ctrlLeft.GetXOffset();
	m_nCaretRow = static_cast<size_t>(nRow);
	UpdateCurrentBlock();
}

void CCompareFilesDlg::UpdateCurrentBlock()
{
	const size_t nBlock = FindBlockAt(m_nCaretRow);
	if (nBlock != m_nCurrentBlock)
	{
		m_nCurrentBlock = nBlock;
		MarkCurrentBlock();
	}
	UpdateStatus();
}

void CCompareFilesDlg::MarkCurrentBlock()
{
	m_ctrlLeft.MarkerDeleteAll(MarkerCurrent);
	m_ctrlRight.MarkerDeleteAll(MarkerCurrent);
	if (m_nCurrentBlock != NoBlock)
	{
		const FileDiff::Block& block = m_comparison.blocks[m_nCurrentBlock];
		for (size_t nRow = block.firstRow; nRow < block.firstRow + block.rowCount; ++nRow)
		{
			m_ctrlLeft.MarkerAdd(static_cast<Scintilla::Line>(nRow), MarkerCurrent);
			m_ctrlRight.MarkerAdd(static_cast<Scintilla::Line>(nRow), MarkerCurrent);
		}
	}
}

void CCompareFilesDlg::UpdateStatus()
{
	const size_t nBlocks = m_comparison.blocks.size();
	CString strStatus;
	if (m_nCurrentBlock != NoBlock)
	{
		strStatus.Format(_T("Difference %zu of %zu"), m_nCurrentBlock + 1, nBlocks);
	}
	else if (nBlocks == 1)
	{
		strStatus = _T("1 difference");
	}
	else
	{
		strStatus.Format(_T("%zu differences"), nBlocks);
	}
	CString strCounts;
	strCounts.Format(_T("   |   Changed lines: %zu   |   Only in left: %zu   |   Only in right: %zu"), m_comparison.changedRows, m_comparison.leftOnlyRows, m_comparison.rightOnlyRows);
	strStatus += strCounts;
	if (m_comparison.truncated)
	{
		strStatus += _T("   |   The files are too different to be compared in detail");
	}

	if (strStatus != m_strStatus)
	{
		m_strStatus = strStatus;
		m_ctrlStatus.SetWindowText(m_strStatus);
	}
	EnableButton(m_ctrlPrevious, FindPreviousBlock(m_nCaretRow) != NoBlock);
	EnableButton(m_ctrlNext, FindNextBlock(m_nCaretRow) != NoBlock);
}

void CCompareFilesDlg::EnableButton(CButton& ctrlButton, bool bEnable)
{
	if ((ctrlButton.IsWindowEnabled() != FALSE) == bEnable)
	{
		return;
	}
	if (!bEnable && (::GetFocus() == ctrlButton.GetSafeHwnd()))
	{
		GotoDlgCtrl(GetDlgItem(IDOK)); // a disabled button cannot keep the focus
	}
	ctrlButton.EnableWindow(bEnable ? TRUE : FALSE);
}
