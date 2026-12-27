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

// FileView.cpp : implementation file
//

#include "stdafx.h"
#include "IntelliFile.h"
#include "FileView.h"
#include "MainFrame.h"
#include "ChangeDriveDlg.h"
#include "SelectFileDlg.h"
#include "SearchFileDlg.h"
#include "QuickAccessDlg.h"
#include "NewFolderDlg.h"
#include "ViewRichFileDlg.h"
#include "ViewTextFileDlg.h"
#include "ViewAudioFileDlg.h"
#include "ViewImageFileDlg.h"
#include "ViewBinaryFileDlg.h"
#include "CompareFilesDlg.h"
#include "Messages.h"

#include <Shobjidl.h>
#include <ShlObj.h>
#include <windowsx.h>

// CFileView

IMPLEMENT_DYNCREATE(CFileView, CMFCListView)

	CFileView::CFileView()
{
	m_bInitialized = false;
	m_pMainFrame = nullptr;
	m_bIsLeftPane = true;

	m_bShiftPressed = false;
	m_bCtrlPressed = false;
	m_bMenuPressed = false;

	GetListCtrl().m_pFileSystem = &m_pFileSystem;
}

CFileView::~CFileView()
{
}

BEGIN_MESSAGE_MAP(CFileView, CMFCListView)
	ON_WM_SIZE()
	ON_WM_SETFOCUS()
	ON_WM_DESTROY()
	ON_NOTIFY(NM_DBLCLK, ID_MFCLISTCTRL, OnDblClickEntry)
	ON_NOTIFY(NM_RCLICK, ID_MFCLISTCTRL, OnContextMenu)
	ON_NOTIFY(LVN_ENDLABELEDIT, ID_MFCLISTCTRL, OnEndLabelEdit)
	ON_NOTIFY(LVN_BEGINDRAG, ID_MFCLISTCTRL, OnBeginDrag)
	ON_NOTIFY(LVN_BEGINRDRAG, ID_MFCLISTCTRL, OnBeginDrag)
	ON_MESSAGE(MSG_DROP_FILES, OnDropFiles)
END_MESSAGE_MAP()

// CFileView diagnostics

#ifdef _DEBUG
void CFileView::AssertValid() const
{
	CMFCListView::AssertValid();
}

#ifndef _WIN32_WCE
void CFileView::Dump(CDumpContext& dc) const
{
	CMFCListView::Dump(dc);
}
#endif
#endif //_DEBUG

// CFileView message handlers

class CItemIdListReleaser {
public:
	explicit CItemIdListReleaser(ITEMIDLIST * idList) : _idList(idList) {}
	~CItemIdListReleaser() { if (_idList) CoTaskMemFree(_idList); }
private:
	ITEMIDLIST * _idList;
};

class CComInterfaceReleaser {
public:
	explicit CComInterfaceReleaser(IUnknown * i) : _i(i) {}
	~CComInterfaceReleaser() { if (_i) _i->Release(); }
private:
	IUnknown * _i;
};

class CItemIdArrayReleaser {
public:
	explicit CItemIdArrayReleaser(const std::vector<ITEMIDLIST*>& idArray) : _array(idArray) {}
	~CItemIdArrayReleaser() {
		for (ITEMIDLIST* item : _array)
			CoTaskMemFree(item);
	}

	CItemIdArrayReleaser& operator=(const CItemIdArrayReleaser&) = delete;
private:
	const std::vector<ITEMIDLIST*>& _array;
};

bool openShellContextMenuForObject(const std::wstring &path, int xPos, int yPos, void* parentWindow)
{
	ITEMIDLIST * id = 0;
	std::wstring windowsPath = path;
	std::replace(windowsPath.begin(), windowsPath.end(), '/', '\\');
	HRESULT result = SHParseDisplayName(windowsPath.c_str(), 0, &id, 0, 0);
	if (!SUCCEEDED(result) || !id)
		return false;
	CItemIdListReleaser idReleaser(id);

	IShellFolder* ifolder = 0;

	LPCITEMIDLIST idChild = 0;
	result = SHBindToParent(id, IID_IShellFolder, (void**)&ifolder, &idChild);
	if (!SUCCEEDED(result) || !ifolder)
		return false;
	CComInterfaceReleaser ifolderReleaser(ifolder);

	IContextMenu* imenu = 0;
	result = ifolder->GetUIObjectOf((HWND)parentWindow, 1, (const ITEMIDLIST **)&idChild, IID_IContextMenu, 0, (void**)&imenu);
	if (!SUCCEEDED(result) || !ifolder)
		return false;
	CComInterfaceReleaser menuReleaser(imenu);

	HMENU hMenu = CreatePopupMenu();
	if (!hMenu)
		return false;
	if (SUCCEEDED(imenu->QueryContextMenu(hMenu, 0, 1, 0x7FFF, CMF_NORMAL)))
	{
		int iCmd = TrackPopupMenuEx(hMenu, TPM_RETURNCMD, xPos, yPos, (HWND)parentWindow, nullptr);
		if (iCmd > 0)
		{
			CMINVOKECOMMANDINFOEX info = { 0 };
			info.cbSize = sizeof(info);
			info.fMask = CMIC_MASK_UNICODE;
			info.hwnd = (HWND)parentWindow;
			info.lpVerb = MAKEINTRESOURCEA(iCmd - 1);
			info.lpVerbW = MAKEINTRESOURCEW(iCmd - 1);
			info.nShow = SW_SHOWNORMAL;
			imenu->InvokeCommand((LPCMINVOKECOMMANDINFO)&info);
		}
	}
	DestroyMenu(hMenu);

	return true;
}

void CFileView::OnInitialUpdate()
{
	CMFCListView::OnInitialUpdate();

	if (!m_bInitialized)
	{
		m_bInitialized = true;

		m_pFileSystem.SetParent(this->m_hWnd);

		GetListCtrl().SetExtendedStyle(GetListCtrl().GetExtendedStyle()
			| LVS_EX_DOUBLEBUFFER | LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);

		CRect rectClient;
		GetListCtrl().GetClientRect(&rectClient);

		// const int nSize = theApp.GetInt(_T("Size"), SIZE_COLUMN_LENGTH);
		// const int nDate = theApp.GetInt(_T("Date"), DATE_COLUMN_LENGTH);
		// const int nAttr = theApp.GetInt(_T("Attr"), ATTR_COLUMN_LENGTH);
		// const int nName = rectClient.Width() - (nSize + nDate + nAttr);
		const int nName = rectClient.Width() - (SIZE_COLUMN_LENGTH + DATE_COLUMN_LENGTH + ATTR_COLUMN_LENGTH);

		GetListCtrl().InsertColumn(0, _T("Name"), LVCFMT_LEFT, nName);
		GetListCtrl().InsertColumn(1, _T("Size"), LVCFMT_CENTER, SIZE_COLUMN_LENGTH);
		GetListCtrl().InsertColumn(2, _T("Date"), LVCFMT_CENTER, DATE_COLUMN_LENGTH);
		GetListCtrl().InsertColumn(3, _T("Attr"), LVCFMT_CENTER, ATTR_COLUMN_LENGTH);

		RegisterDropTargets();
	}
}

void CFileView::OnSize(UINT nType, int cx, int cy)
{
	CMFCListView::OnSize(nType, cx, cy);
	ResizeListCtrl();
}

void CFileView::OnDblClickEntry(NMHDR *pNMHDR, LRESULT *pResult)
{
	LPNMITEMACTIVATE pItemActivate = reinterpret_cast<LPNMITEMACTIVATE>(pNMHDR);
	if (pResult != nullptr) *pResult = 0;
	if (pItemActivate->iItem != -1)
	{
		DoubleClickEntry(pItemActivate->iItem);
	}
}

void CFileView::OnContextMenu(NMHDR *pNMHDR, LRESULT *pResult)
{
	LPNMITEMACTIVATE pItemActivate = reinterpret_cast<LPNMITEMACTIVATE>(pNMHDR);
	CPoint pt(pItemActivate->ptAction);
	POINT p;
	p.x = pt.x;
	p.y = pt.y;
	::ClientToScreen(pNMHDR->hwndFrom, &p);
	if (pResult != nullptr) *pResult = 0;
	if (pItemActivate->iItem != -1)
	{
		// DoubleClickEntry(pItemActivate->iItem);
		ASSERT(GetListCtrl().m_hWnd != nullptr);
		CFileData* pFileData = m_pFileSystem.GetAt((int)GetListCtrl().GetItemData(pItemActivate->iItem));
		ASSERT(pFileData != nullptr);
		if (pFileData->IsFolder())
		{
			if (pFileData->GetFileName().CompareNoCase(_T("..")) != 0)
			{
				std::wstring strFilePath(m_pFileSystem.GetCurrentFolder());
				strFilePath += pFileData->GetFileName();
				strFilePath += _T("\\");
				openShellContextMenuForObject(strFilePath, p.x, p.y, this->m_hWnd);
			}
		}
		else
		{
			CString strFolder = m_pFileSystem.GetCurrentFolder();
			std::wstring strFilePath(strFolder);
			strFilePath += pFileData->GetFileName();
			openShellContextMenuForObject(strFilePath, p.x, p.y, this->m_hWnd);
		}
	}
}

void CFileView::OnEndLabelEdit(NMHDR *pNMHDR, LRESULT *pResult)
{
	NMLVDISPINFO *pDispInfo = reinterpret_cast<NMLVDISPINFO*>(pNMHDR);
	if (pResult != nullptr) *pResult = 0;
	if (pDispInfo->item.iItem != -1)
	{
		RenameClickEntry(pDispInfo->item.iItem, pDispInfo->item.pszText);
	}
}

void CFileView::OnSetFocus(CWnd* /*pOldWnd*/)
{
	ASSERT_VALID(m_pMainFrame);
	CString strCurrentFolder = m_pFileSystem.GetCurrentFolder();
	// m_pMainFrame->SetStatusBar(strCurrentFolder);
	m_pMainFrame->SetWindowText(strCurrentFolder + _T(" - IntelliFile"));
}

void CFileView::OnDestroy()
{
	RevokeDropTargets();
	CMFCListView::OnDestroy();
}

void CFileView::OnBeginDrag(NMHDR* /*pNMHDR*/, LRESULT* pResult)
{
	if (pResult != nullptr) *pResult = 0;
	DragFiles();
}

LRESULT CFileView::OnDropFiles(WPARAM /*wParam*/, LPARAM /*lParam*/)
{
	std::unique_ptr<CDropRequest> pRequest = std::move(m_pDropRequest);
	if ((pRequest == nullptr) || pRequest->m_arrSources.IsEmpty())
	{
		return 0;
	}

	ASSERT_VALID(m_pMainFrame);
	DWORD dwEffect = pRequest->m_dwEffect;
	if (pRequest->m_bRightButton)
	{
		dwEffect = ChooseDropEffect(*pRequest);
	}
	else if (theApp.GetConfirmOperations() && !ConfirmDrop(*pRequest))
	{
		dwEffect = DROPEFFECT_NONE; // canceled by the user
	}
	if (dwEffect == DROPEFFECT_NONE)
	{
		return 0;
	}

	const bool bTransferred = m_pFileSystem.TransferFiles(dwEffect == DROPEFFECT_MOVE, pRequest->m_arrSources, pRequest->m_strDestination);
	const bool bRefreshed = m_pMainFrame->RefreshViews();
	if (bTransferred && bRefreshed)
	{
		m_pMainFrame->HideMessageBar();
	}
	else
	{
		m_pMainFrame->RecalcLayout();
	}
	return 0;
}

BOOL CFileView::PreTranslateMessage(MSG* pMsg)
{
	if (pMsg != nullptr)
	{
		if (pMsg->message == WM_KEYDOWN)
		{
			switch (pMsg->wParam)
			{
				case VK_MENU:
				{
					m_bMenuPressed = true;
					break;
				}
			}
		}
		if (pMsg->message == WM_KEYUP)
		{
			m_bCtrlPressed = (GetAsyncKeyState(VK_CONTROL) != 0);
			m_bShiftPressed = (GetAsyncKeyState(VK_SHIFT) != 0);

			switch (pMsg->wParam)
			{
				case VK_MENU:
				{
					m_bMenuPressed = false;
					break;
				}
			}
		}
	}

	return CMFCListView::PreTranslateMessage(pMsg);
}

void CFileView::ResizeListCtrl()
{
	HDITEM hdItem = { 0 };
	if (GetListCtrl().GetSafeHwnd() != nullptr)
	{
		CRect rectClient;
		GetListCtrl().GetClientRect(&rectClient);

		CMFCHeaderCtrl& pHeaderCtrl = GetListCtrl().GetHeaderCtrl();
		hdItem.mask = HDI_WIDTH;
		if (pHeaderCtrl.GetItem(1, &hdItem))
		{
			const int nSize = hdItem.cxy;
			theApp.WriteInt(_T("Size"), nSize);
			hdItem.mask = HDI_WIDTH;
			if (pHeaderCtrl.GetItem(2, &hdItem))
			{
				const int nDate = hdItem.cxy;
				theApp.WriteInt(_T("Date"), nDate);
				hdItem.mask = HDI_WIDTH;
				if (pHeaderCtrl.GetItem(3, &hdItem))
				{
					const int nAttr = hdItem.cxy;
					theApp.WriteInt(_T("Attr"), nAttr);

					const int nName = rectClient.Width() - (nSize + nDate + nAttr);
					hdItem.mask = HDI_WIDTH;
					if (pHeaderCtrl.GetItem(0, &hdItem))
					{
						hdItem.cxy = nName;
						hdItem.mask = HDI_WIDTH;
						if (pHeaderCtrl.SetItem(0, &hdItem))
						{
							GetListCtrl().Invalidate();
							GetListCtrl().UpdateWindow();
						}
					}
				}
			}
		}
	}
}

void CFileView::DoubleClickEntry(int nIndex)
{
	ASSERT(GetListCtrl().m_hWnd != nullptr);
	CFileData* pFileData = m_pFileSystem.GetAt((int)GetListCtrl().GetItemData(nIndex));
	ASSERT(pFileData != nullptr);
	if (pFileData->IsFolder())
	{
		if (pFileData->GetFileName().CompareNoCase(_T(".")) != 0)
		{
			CString strFolder = m_pFileSystem.GetCurrentFolder();
			if (pFileData->GetFileName().CompareNoCase(_T("..")) != 0)
			{
				strFolder += pFileData->GetFileName();
				strFolder += _T("\\");
			}
			else
			{
				strFolder.SetAt(strFolder.GetLength() - 1, _T('\0'));
				strFolder = strFolder.Left(strFolder.ReverseFind(_T('\\')));
				strFolder += _T("\\");
			}
			if (m_pFileSystem.SetCurrentFolder(strFolder))
			{
				if (Refresh())
				{
					ASSERT_VALID(m_pMainFrame);
					m_pMainFrame->HideMessageBar();
				}
				else // operation failed
				{
					ASSERT_VALID(m_pMainFrame);
					m_pMainFrame->RecalcLayout();
				}
			}
			else // operation failed
			{
				ASSERT_VALID(m_pMainFrame);
				m_pMainFrame->RecalcLayout();
			}
		}
	}
	else
	{
		CString strFolder = m_pFileSystem.GetCurrentFolder();
		CString strFilePath = strFolder + pFileData->GetFileName();
		// if (IsApplication(strFilePath)) # requested by Rick Dishman
		{
			if (ShellExecute(m_hWnd, _T("open"), strFilePath, nullptr, strFolder, SW_SHOWNORMAL) > (HINSTANCE)32)
			{
				ASSERT_VALID(m_pMainFrame);
				m_pMainFrame->HideMessageBar();
			}
			else
			{
				DisplayErrorBox(m_pFileSystem.GetWindow(), _T("ShellExecute"), GetLastError());
				ASSERT_VALID(m_pMainFrame);
				m_pMainFrame->RecalcLayout();
			}
		}
	}
}

bool CFileView::RenameClickEntry(int nIndex, CString strText)
{
	ASSERT(GetListCtrl().m_hWnd != nullptr);
	CFileData* pFileData = m_pFileSystem.GetAt((int)GetListCtrl().GetItemData(nIndex));
	ASSERT(pFileData != nullptr);
	CString strFolder = m_pFileSystem.GetCurrentFolder();
	CString strOldFilePath = strFolder + pFileData->GetFileName();
	TRACE(_T("strOldFilePath = %s\n"), static_cast<LPCWSTR>(strOldFilePath));
	CString strNewFilePath = strFolder + strText;
	TRACE(_T("strNewFilePath = %s\n"), static_cast<LPCWSTR>(strNewFilePath));
	if (m_pFileSystem.RenameFile(strOldFilePath, strNewFilePath) && Refresh(&strText))
	{
		ASSERT_VALID(m_pMainFrame);
		m_pMainFrame->HideMessageBar();
		return true;
	}
	else
	{
		ASSERT_VALID(m_pMainFrame);
		m_pMainFrame->RecalcLayout();
		return false;
	}
}

bool CFileView::Refresh(CString* strNewFolderName)
{
	CString strListItem;
	GetListCtrl().SetRedraw(FALSE);
	int nListItem = GetListCtrl().GetNextItem(-1, LVIS_SELECTED | LVIS_FOCUSED);
	if (nListItem != -1)
	{
		strListItem = GetListCtrl().GetItemText(nListItem, 0);
	}
	if (strNewFolderName != nullptr)
	{
		strListItem = *strNewFolderName;
	}
	VERIFY(GetListCtrl().DeleteAllItems());
	bool bRetVal = m_pFileSystem.Refresh();
	const int nSize = m_pFileSystem.GetSize();
	for (int nIndex = 0; nIndex < nSize; nIndex++)
	{
		CFileData* pFileData = m_pFileSystem.GetAt(nIndex);
		ASSERT(pFileData != nullptr);
		nListItem = GetListCtrl().InsertItem(GetListCtrl().GetItemCount(), pFileData->GetFileName());
		GetListCtrl().SetItemText(nListItem, 1, pFileData->FormatSize());
		GetListCtrl().SetItemText(nListItem, 2, pFileData->FormatDate());
		GetListCtrl().SetItemText(nListItem, 3, pFileData->FormatAttr());
		GetListCtrl().SetItemData(nListItem, nIndex);
		SHFILEINFO pshFileInfo = { 0 };
		SHGetFileInfo(
			(LPCTSTR)pFileData->GetFileName(),
			pFileData->IsFolder() ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL,
			&pshFileInfo, sizeof(pshFileInfo),
			SHGFI_SYSICONINDEX | SHGFI_SMALLICON | SHGFI_USEFILEATTRIBUTES);
		LVITEM lviItem = { 0 };
		lviItem.mask = LVIF_IMAGE;
		lviItem.iItem = nListItem;
		lviItem.iSubItem = 0;
		lviItem.iImage = (pFileData->GetFileName().CompareNoCase(_T("..")) == 0) ? 0 : pshFileInfo.iIcon;
		VERIFY(GetListCtrl().SetItem(&lviItem));
	}
	const int nSortColumn = GetListCtrl().GetHeaderCtrl().GetSortColumn();
	const bool bIsAscending = GetListCtrl().GetHeaderCtrl().IsAscending();
	if (-1 == nSortColumn)
		GetListCtrl().Sort(0, true, false);
	else
		GetListCtrl().Sort(nSortColumn, bIsAscending, false);
	nListItem = 0;
	if (!strListItem.IsEmpty())
	{
		for (int nIndex = 0; nIndex < GetListCtrl().GetItemCount(); nIndex++)
		{
			if (strListItem.CompareNoCase(GetListCtrl().GetItemText(nIndex, 0)) == 0)
			{
				nListItem = nIndex;
				break;
			}
		}
	}
	GetListCtrl().SetItemState(nListItem, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
	GetListCtrl().SetRedraw(TRUE);
	// GetListCtrl().Invalidate();
	GetListCtrl().UpdateWindow();
	ResizeListCtrl();
	ASSERT_VALID(m_pMainFrame);
	CString strCurrentFolder = m_pFileSystem.GetCurrentFolder();
	// m_pMainFrame->SetStatusBar(strCurrentFolder);
	m_mfcCurrentFolderCtrl.SetWindowText(strCurrentFolder);
	m_pMainFrame->SetWindowText(strCurrentFolder + _T(" - IntelliFile"));

	return bRetVal;
}

bool CFileView::ResetView()
{
	if (m_pFileSystem.SetCurrentFolder(_T("C:\\")) && Refresh(nullptr))
	{
		ASSERT_VALID(m_pMainFrame);
		m_pMainFrame->HideMessageBar();
		return true;
	}
	else
	{
		ASSERT_VALID(m_pMainFrame);
		m_pMainFrame->RecalcLayout();
		return false;
	}
}

bool CFileView::ChangeDrive()
{
	CChangeDriveDlg dlgChangeDrive(this);
	if (dlgChangeDrive.DoModal() == IDOK)
	{
		if (m_pFileSystem.SetCurrentFolder(dlgChangeDrive.m_strNewDriveName) && Refresh(nullptr))
		{
			ASSERT_VALID(m_pMainFrame);
			m_pMainFrame->HideMessageBar();
			return true;
		}
		else
		{
			ASSERT_VALID(m_pMainFrame);
			m_pMainFrame->RecalcLayout();
			return false;
		}
	}
	return true;
}

bool CFileView::ViewFile()
{
	int nListItem = GetListCtrl().GetNextItem(-1, LVIS_SELECTED | LVIS_FOCUSED);
	if (nListItem != -1)
	{
		CFileData* pFileData = m_pFileSystem.GetAt((int)GetListCtrl().GetItemData(nListItem));
		ASSERT(pFileData != nullptr);
		if (!pFileData->IsFolder())
		{
			CString strFolder = m_pFileSystem.GetCurrentFolder();
			CString strFilePath = strFolder + pFileData->GetFileName();
			if (IsTextFile(strFilePath))
			{
				CViewTextFileDlg dlgViewTextFile(this);
				dlgViewTextFile.m_strFilePath = strFilePath;
				dlgViewTextFile.DoModal();
			}
			else
			{
				if (IsRichTextFile(strFilePath))
				{
					CViewRichFileDlg dlgViewRichFile(this);
					dlgViewRichFile.m_strFilePath = strFilePath;
					dlgViewRichFile.DoModal();
				}
				else
				{
					if (IsAudioFile(strFilePath))
					{
						CViewAudioFileDlg dlgViewAudioFile(this);
						dlgViewAudioFile.m_strFilePath = strFilePath;
						/* dlgViewAudioFile.Create(IDD_ViewAudioFileDlg);
						dlgViewAudioFile.CenterWindow();
						dlgViewAudioFile.ShowWindow(SW_SHOW);
						::PlaySound(strFilePath, nullptr, SND_FILENAME);
						dlgViewAudioFile.ShowWindow(SW_HIDE); */
						dlgViewAudioFile.DoModal();
					}
					else
					{
						if (IsImageFile(strFilePath))
						{
							CViewImageFileDlg dlgViewImageFile(this);
							dlgViewImageFile.m_strFilePath = strFilePath;
							dlgViewImageFile.DoModal();
						}
						else
						{
							CViewBinaryFileDlg dlgViewBinaryFile(this);
							dlgViewBinaryFile.m_strFilePath = strFilePath;
							dlgViewBinaryFile.DoModal();
						}
					}
				}
			}
		}
	}
	return true;
}

bool CFileView::EditFile()
{
	int nListItem = GetListCtrl().GetNextItem(-1, LVIS_SELECTED | LVIS_FOCUSED);
	if (nListItem != -1)
	{
		CFileData* pFileData = m_pFileSystem.GetAt((int)GetListCtrl().GetItemData(nListItem));
		ASSERT(pFileData != nullptr);
		if (!pFileData->IsFolder())
		{
			CString strFolder = m_pFileSystem.GetCurrentFolder();
			CString strFilePath = strFolder + pFileData->GetFileName();
			if (m_pFileSystem.EditFile(strFilePath))
			{
				ASSERT_VALID(m_pMainFrame);
				m_pMainFrame->HideMessageBar();
				return true;
			}
			else
			{
				ASSERT_VALID(m_pMainFrame);
				m_pMainFrame->RecalcLayout();
				return false;
			}
		}
	}
	return false;
}

bool CFileView::SelectFile()
{
	CSelectFileDlg dlgSelectFileDlg(this);
	if (dlgSelectFileDlg.DoModal() == IDOK)
	{
		CStringArray pFileList;
		if (m_pFileSystem.SelectFile(pFileList, dlgSelectFileDlg.m_strSearchFor,
			dlgSelectFileDlg.m_bFileDateCheck, dlgSelectFileDlg.m_ftDateTimeFrom, dlgSelectFileDlg.m_ftDateTimeTo,
			dlgSelectFileDlg.m_bFileSizeCheck, dlgSelectFileDlg.m_chFileSize, dlgSelectFileDlg.m_nFileSize,
			dlgSelectFileDlg.m_bFileAttrCheck, dlgSelectFileDlg.m_dwFileAttrData, dlgSelectFileDlg.m_dwFileAttrMask))
		{
			if (pFileList.GetCount() > 0)
			{
				int nListItem = GetListCtrl().GetNextItem(-1, LVIS_SELECTED);
				while (nListItem != -1)
				{
					GetListCtrl().SetItemState(nListItem, 0, LVIS_SELECTED | LVIS_FOCUSED);
					nListItem = GetListCtrl().GetNextItem(nListItem, LVIS_SELECTED);
				}
				for (int nFileItem = 0; nFileItem < pFileList.GetCount(); nFileItem++)
				{
					const CString strFileName = pFileList.GetAt(nFileItem);
					for (nListItem = 0; nListItem < GetListCtrl().GetItemCount(); nListItem++)
					{
						if (strFileName.CompareNoCase(GetListCtrl().GetItemText(nListItem, 0)) == 0)
						{
							GetListCtrl().SetItemState(nListItem, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
							break;
						}
					}
				}
			}

			ASSERT_VALID(m_pMainFrame);
			m_pMainFrame->HideMessageBar();
			return true;
		}
		else
		{
			ASSERT_VALID(m_pMainFrame);
			m_pMainFrame->RecalcLayout();
			return false;
		}
	}
	return false;
}

bool CFileView::SearchFile()
{
	CSearchFileDlg dlgSearchFile(this);
	dlgSearchFile.m_pMainFrame = m_pMainFrame;
	dlgSearchFile.m_pFileSystem = &m_pFileSystem;
	dlgSearchFile.m_strCurrentFolder = m_pFileSystem.GetCurrentFolder();
	dlgSearchFile.DoModal();
	return true;
}

bool CFileView::CompareFiles(CFileView* pOtherView)
{
	CStringArray arrFiles;
	GetCompareFiles(arrFiles);
	CString strLeftPath;
	CString strRightPath;
	if (arrFiles.GetCount() == 2)
	{
		// two files of the same pane are compared in the order of the list
		strLeftPath = arrFiles.GetAt(0);
		strRightPath = arrFiles.GetAt(1);
	}
	else if (arrFiles.GetCount() == 1)
	{
		CStringArray arrOtherFiles;
		pOtherView->GetCompareFiles(arrOtherFiles);
		if (arrOtherFiles.GetCount() == 1)
		{
			// the file of the left pane is shown on the left side
			strLeftPath = m_bIsLeftPane ? arrFiles.GetAt(0) : arrOtherFiles.GetAt(0);
			strRightPath = m_bIsLeftPane ? arrOtherFiles.GetAt(0) : arrFiles.GetAt(0);
		}
	}
	if (strLeftPath.IsEmpty() || strRightPath.IsEmpty())
	{
		AfxMessageBox(_T("Select two files, or one file in each pane, to compare."), MB_ICONINFORMATION);
		return true;
	}

	CCompareFilesDlg dlgCompareFiles(this);
	dlgCompareFiles.m_strLeftPath = strLeftPath;
	dlgCompareFiles.m_strRightPath = strRightPath;
	dlgCompareFiles.DoModal();
	return true;
}

void CFileView::GetCompareFiles(CStringArray& arrFiles)
{
	const CString strFolder = m_pFileSystem.GetCurrentFolder();
	// when nothing is selected, the item under the cursor stands for the pane
	const int nItemState = (GetListCtrl().GetSelectedCount() > 0) ? LVNI_SELECTED : LVNI_FOCUSED;
	int nListItem = GetListCtrl().GetNextItem(-1, nItemState);
	while (nListItem != -1)
	{
		CFileData* pFileData = m_pFileSystem.GetAt(static_cast<int>(GetListCtrl().GetItemData(nListItem)));
		ASSERT(pFileData != nullptr);
		if ((pFileData != nullptr) && !pFileData->IsFolder())
		{
			arrFiles.Add(strFolder + pFileData->GetFileName());
		}
		nListItem = GetListCtrl().GetNextItem(nListItem, nItemState);
	}
}

bool CFileView::ConfirmOperation(CConfirmOperationDlg::Operation nOperation, CFileView* pDestination, CFileList& arrSelection)
{
	CString strDestination;
	if (nOperation != CConfirmOperationDlg::Operation::Delete)
	{
		strDestination = pDestination->m_pFileSystem.GetCurrentFolder();
	}
	CStringArray arrItems;
	for (INT_PTR nIndex = 0; nIndex < arrSelection.GetCount(); ++nIndex)
	{
		CFileData* pFileData = arrSelection.GetAt(nIndex);
		ASSERT_VALID(pFileData);
		CString strItem = pFileData->GetFileName();
		if (pFileData->IsFolder())
		{
			strItem += _T('\\');
		}
		arrItems.Add(strItem);
	}
	return ConfirmTransfer(nOperation, m_pFileSystem.GetCurrentFolder(), strDestination, arrItems);
}

bool CFileView::ConfirmTransfer(CConfirmOperationDlg::Operation nOperation, const CString& strSource, const CString& strDestination, const CStringArray& arrItems)
{
	CConfirmOperationDlg dlgConfirm(m_pMainFrame);
	dlgConfirm.m_nOperation = nOperation;
	dlgConfirm.m_strSource = strSource;
	dlgConfirm.m_strDestination = strDestination;
	dlgConfirm.m_arrItems.Copy(arrItems);

	if (dlgConfirm.DoModal() != IDOK)
	{
		return false;
	}
	if (dlgConfirm.m_bDoNotAskAgain)
	{
		theApp.SetConfirmOperations(false);
	}
	return true;
}

bool CFileView::ConfirmDrop(const CDropRequest& request)
{
	const bool bSingleFolder = !request.m_strSourceFolder.IsEmpty();
	CStringArray arrItems;
	for (INT_PTR nIndex = 0; nIndex < request.m_arrSources.GetCount(); ++nIndex)
	{
		const CString& strSource = request.m_arrSources.GetAt(nIndex);
		CString strItem = bSingleFolder ? strSource.Mid(request.m_strSourceFolder.GetLength()) : strSource;
		const DWORD dwAttributes = ::GetFileAttributes(strSource);
		if ((dwAttributes != INVALID_FILE_ATTRIBUTES) && ((dwAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0))
		{
			strItem += _T('\\');
		}
		arrItems.Add(strItem);
	}
	const CConfirmOperationDlg::Operation nOperation = (request.m_dwEffect == DROPEFFECT_MOVE) ? CConfirmOperationDlg::Operation::Move : CConfirmOperationDlg::Operation::Copy;
	return ConfirmTransfer(nOperation, bSingleFolder ? request.m_strSourceFolder : CString(_T("(multiple folders)")), request.m_strDestination, arrItems);
}

bool CFileView::CopyFile(CFileView* pDestination)
{
	CFileList arrSelection;
	int nListItem = GetListCtrl().GetNextItem(-1, LVIS_SELECTED);
	while (nListItem != -1)
	{
		CFileData* pFileData = m_pFileSystem.GetAt((int)GetListCtrl().GetItemData(nListItem));
		ASSERT(pFileData != nullptr);
		arrSelection.Add(pFileData);
		nListItem = GetListCtrl().GetNextItem(nListItem, LVIS_SELECTED);
	}
	if (arrSelection.GetCount() > 0)
	{
		if (theApp.GetConfirmOperations() && !ConfirmOperation(CConfirmOperationDlg::Operation::Copy, pDestination, arrSelection))
		{
			return true; // canceled by the user
		}
		if (m_pFileSystem.CopyFile(&pDestination->m_pFileSystem, &arrSelection) && pDestination->Refresh() && Refresh(nullptr))
		{
			ASSERT_VALID(m_pMainFrame);
			m_pMainFrame->HideMessageBar();
			return true;
		}
		else
		{
			ASSERT_VALID(m_pMainFrame);
			m_pMainFrame->RecalcLayout();
			return false;
		}
	}
	return false;
}

bool CFileView::MoveFile(CFileView* pDestination)
{
	CFileList arrSelection;
	int nListItem = GetListCtrl().GetNextItem(-1, LVIS_SELECTED);
	while (nListItem != -1)
	{
		CFileData* pFileData = m_pFileSystem.GetAt((int)GetListCtrl().GetItemData(nListItem));
		ASSERT(pFileData != nullptr);
		arrSelection.Add(pFileData);
		nListItem = GetListCtrl().GetNextItem(nListItem, LVIS_SELECTED);
	}
	if (arrSelection.GetCount() > 0)
	{
		if (theApp.GetConfirmOperations() && !ConfirmOperation(CConfirmOperationDlg::Operation::Move, pDestination, arrSelection))
		{
			return true; // canceled by the user
		}
		if (m_pFileSystem.MoveFile(&pDestination->m_pFileSystem, &arrSelection) && pDestination->Refresh() && Refresh(nullptr))
		{
			ASSERT_VALID(m_pMainFrame);
			m_pMainFrame->HideMessageBar();
			return true;
		}
		else
		{
			ASSERT_VALID(m_pMainFrame);
			m_pMainFrame->RecalcLayout();
			return false;
		}
	}
	return false;
}

bool CFileView::NewFolder(CFileView* pDestination)
{
	CNewFolderDlg dlgNewFolder(m_pMainFrame);
	if (dlgNewFolder.DoModal() == IDOK)
	{
		if (m_pFileSystem.NewFolder(&pDestination->m_pFileSystem, dlgNewFolder.m_strNewFolderName) && Refresh(&dlgNewFolder.m_strNewFolderName))
		{
			ASSERT_VALID(m_pMainFrame);
			m_pMainFrame->HideMessageBar();
			return true;
		}
		else
		{
			ASSERT_VALID(m_pMainFrame);
			m_pMainFrame->RecalcLayout();
			return false;
		}
	}
	return false;
}

bool CFileView::DeleteFile(CFileView* pDestination)
{
	CFileList arrSelection;
	int nListItem = GetListCtrl().GetNextItem(-1, LVIS_SELECTED);
	while (nListItem != -1)
	{
		CFileData* pFileData = m_pFileSystem.GetAt((int)GetListCtrl().GetItemData(nListItem));
		ASSERT(pFileData != nullptr);
		arrSelection.Add(pFileData);
		nListItem = GetListCtrl().GetNextItem(nListItem, LVIS_SELECTED);
	}
	if (arrSelection.GetCount() > 0)
	{
		// read before asking, since the user may turn the confirmation off from the dialog
		const bool bConfirmed = theApp.GetConfirmOperations();
		if (bConfirmed && !ConfirmOperation(CConfirmOperationDlg::Operation::Delete, pDestination, arrSelection))
		{
			return true; // canceled by the user
		}
		if (m_pFileSystem.DeleteFile(&pDestination->m_pFileSystem, &arrSelection, bConfirmed) && Refresh(nullptr))
		{
			ASSERT_VALID(m_pMainFrame);
			m_pMainFrame->HideMessageBar();
			return true;
		}
		else
		{
			ASSERT_VALID(m_pMainFrame);
			m_pMainFrame->RecalcLayout();
			return false;
		}
	}
	return false;
}

bool CFileView::QuickAccess()
{
	CQuickAccessDlg dlgQuickAccess(this);
	if (dlgQuickAccess.DoModal() == IDOK)
	{
		if (m_pFileSystem.SetCurrentFolder(dlgQuickAccess.m_strSelectedFolder) && Refresh(nullptr))
		{
			ASSERT_VALID(m_pMainFrame);
			m_pMainFrame->HideMessageBar();
			return true;
		}
		else
		{
			ASSERT_VALID(m_pMainFrame);
			m_pMainFrame->RecalcLayout();
			return false;
		}
	}
	return true;
}

bool CFileView::CommandPrompt()
{
	const int nMessageBox = MessageBox(_T("Do you want to run CMD.EXE as Administrator?"), _T("IntelliFile"), MB_YESNOCANCEL | MB_ICONQUESTION);
	if (nMessageBox != IDCANCEL)
	{
		if (m_pFileSystem.CommandPrompt(nMessageBox == IDYES))
		{
			ASSERT_VALID(m_pMainFrame);
			m_pMainFrame->HideMessageBar();
			return true;
		}
		else
		{
			ASSERT_VALID(m_pMainFrame);
			m_pMainFrame->RecalcLayout();
			return false;
		}
	}
	return true;
}

bool CFileView::CanAcceptDrop() const
{
	// a modal dialog, like the one confirming a previous drop, disables the main window
	return (m_pDropRequest == nullptr) && (m_hWnd != nullptr) && ::IsWindowEnabled(::GetAncestor(m_hWnd, GA_ROOT));
}

void CFileView::QueueDrop(std::unique_ptr<CDropRequest> pRequest)
{
	m_pDropRequest = std::move(pRequest);
	PostMessage(MSG_DROP_FILES);
}

void CFileView::RegisterDropTargets()
{
	// the folder label, the list and its header cover the whole pane and OLE does not look for a drop target in the parent windows
	const HWND hList = GetListCtrl().GetSafeHwnd();
	const HWND arrWindows[] = { m_hWnd, hList, (hList != nullptr) ? ListView_GetHeader(hList) : nullptr, m_mfcCurrentFolderCtrl.GetSafeHwnd() };
	for (const HWND hWnd : arrWindows)
	{
		if ((hWnd == nullptr) || !::IsWindow(hWnd))
		{
			continue;
		}
		CFileDropTarget* pDropTarget = new CFileDropTarget(this, hWnd);
		if (SUCCEEDED(::RegisterDragDrop(hWnd, pDropTarget)))
		{
			m_arrDropWindows.push_back(hWnd);
		}
		pDropTarget->Release();
	}
}

void CFileView::RevokeDropTargets()
{
	for (const HWND hWnd : m_arrDropWindows)
	{
		if (::IsWindow(hWnd))
		{
			::RevokeDragDrop(hWnd);
		}
	}
	m_arrDropWindows.clear();
	m_pDropRequest.reset();
}

DWORD CFileView::ChooseDropEffect(const CDropRequest& request)
{
	static constexpr UINT COMMAND_COPY = 1;
	static constexpr UINT COMMAND_MOVE = 2;
	static constexpr UINT COMMAND_CANCEL = 3;

	CMenu menu;
	if (!menu.CreatePopupMenu())
	{
		return DROPEFFECT_NONE;
	}
	menu.AppendMenu(MF_STRING | (((request.m_dwAllowedEffects & DROPEFFECT_COPY) != 0) ? MF_ENABLED : MF_GRAYED), COMMAND_COPY, _T("&Copy Here"));
	menu.AppendMenu(MF_STRING | (((request.m_dwAllowedEffects & DROPEFFECT_MOVE) != 0) ? MF_ENABLED : MF_GRAYED), COMMAND_MOVE, _T("&Move Here"));
	menu.AppendMenu(MF_SEPARATOR);
	menu.AppendMenu(MF_STRING, COMMAND_CANCEL, _T("Cancel"));
	::SetMenuDefaultItem(menu.GetSafeHmenu(), (request.m_dwEffect == DROPEFFECT_MOVE) ? COMMAND_MOVE : COMMAND_COPY, FALSE);

	::SetForegroundWindow(::GetAncestor(m_hWnd, GA_ROOT)); // otherwise the menu does not close when the user clicks elsewhere
	switch (menu.TrackPopupMenu(TPM_RETURNCMD | TPM_RIGHTBUTTON, request.m_ptScreen.x, request.m_ptScreen.y, this))
	{
		case COMMAND_COPY:
		{
			return DROPEFFECT_COPY;
		}
		case COMMAND_MOVE:
		{
			return DROPEFFECT_MOVE;
		}
		default:
		{
			return DROPEFFECT_NONE;
		}
	}
}

bool CFileView::DragFiles()
{
	const CString strCurrentFolder = m_pFileSystem.GetCurrentFolder();
	std::vector<ITEMIDLIST*> arrItemIDList;
	CItemIdArrayReleaser itemIDListReleaser(arrItemIDList);
	int nListItem = GetListCtrl().GetNextItem(-1, LVNI_SELECTED);
	while (nListItem != -1)
	{
		CFileData* pFileData = m_pFileSystem.GetAt(static_cast<int>(GetListCtrl().GetItemData(nListItem)));
		ASSERT(pFileData != nullptr);
		if ((pFileData != nullptr) && (pFileData->GetFileName() != _T("..")))
		{
			ITEMIDLIST* pItemIDList = nullptr;
			if (SUCCEEDED(::SHParseDisplayName(strCurrentFolder + pFileData->GetFileName(), nullptr, &pItemIDList, 0, nullptr)) && (pItemIDList != nullptr))
			{
				arrItemIDList.push_back(pItemIDList);
			}
		}
		nListItem = GetListCtrl().GetNextItem(nListItem, LVNI_SELECTED);
	}
	if (arrItemIDList.empty())
	{
		return false;
	}

	std::vector<LPCITEMIDLIST> arrChildren(arrItemIDList.begin(), arrItemIDList.end());
	IShellItemArray* pShellItemArray = nullptr;
	IDataObject* pDataObject = nullptr;
	HRESULT hResult = ::SHCreateShellItemArrayFromIDLists(static_cast<UINT>(arrChildren.size()), arrChildren.data(), &pShellItemArray);
	if (SUCCEEDED(hResult))
	{
		hResult = pShellItemArray->BindToHandler(nullptr, BHID_DataObject, IID_PPV_ARGS(&pDataObject));
		pShellItemArray->Release();
	}
	if (FAILED(hResult))
	{
		DisplayErrorBox(m_pFileSystem.GetWindow(), _T("CFileView::DragFiles"), hResult);
		return false;
	}

	// the list control is the window the Shell asks for the drag image of the selected items
	DWORD dwEffect = DROPEFFECT_NONE;
	hResult = ::SHDoDragDrop(GetListCtrl().GetSafeHwnd(), pDataObject, nullptr, DROPEFFECT_COPY | DROPEFFECT_MOVE | DROPEFFECT_LINK, &dwEffect);
	pDataObject->Release();
	if (hResult == DRAGDROP_S_DROP)
	{
		// a target that moves the files itself reports no effect, so the panes are refreshed whatever the effect is
		ASSERT_VALID(m_pMainFrame);
		m_pMainFrame->RefreshViews();
		return true;
	}
	return SUCCEEDED(hResult);
}
