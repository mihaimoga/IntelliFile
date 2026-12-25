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

// FileDropTarget.cpp : implementation file
//

#include "stdafx.h"
#include "IntelliFile.h"
#include "FileView.h"
#include "FileDropTarget.h"

namespace
{
	constexpr ULONGLONG SCROLL_INTERVAL = 100; // milliseconds between two auto-scroll steps

	CString RemoveBackslash(CString strPath)
	{
		while ((strPath.GetLength() > 3) && (strPath[strPath.GetLength() - 1] == _T('\\')))
		{
			strPath.Truncate(strPath.GetLength() - 1);
		}
		return strPath;
	}

	CString AddBackslash(CString strPath)
	{
		if (!strPath.IsEmpty() && (strPath[strPath.GetLength() - 1] != _T('\\')))
		{
			strPath += _T('\\');
		}
		return strPath;
	}

	// the parent folder of a file or folder, ending with a backslash
	CString GetParentFolder(const CString& strPath)
	{
		const CString strTrimmed = RemoveBackslash(strPath);
		const int nSeparator = strTrimmed.ReverseFind(_T('\\'));
		return (nSeparator >= 0) ? strTrimmed.Left(nSeparator + 1) : CString();
	}

	// the parent of a drive root is the root itself
	bool IsRootFolder(const CString& strPath)
	{
		return GetParentFolder(strPath).CompareNoCase(AddBackslash(RemoveBackslash(strPath))) == 0;
	}

	// strFolder is strAncestor or one of its subfolders
	bool IsSameOrInside(const CString& strFolder, const CString& strAncestor)
	{
		const CString strPrefix = AddBackslash(RemoveBackslash(strAncestor));
		return strFolder.Left(strPrefix.GetLength()).CompareNoCase(strPrefix) == 0;
	}

	bool IsSameVolume(const CString& strFirstPath, const CString& strSecondPath)
	{
		TCHAR szFirstVolume[MAX_PATH]{};
		TCHAR szSecondVolume[MAX_PATH]{};
		return GetVolumePathName(strFirstPath, szFirstVolume, MAX_PATH) &&
			GetVolumePathName(strSecondPath, szSecondVolume, MAX_PATH) &&
			(_tcsicmp(szFirstVolume, szSecondVolume) == 0);
	}

	bool ReadSources(IDataObject* pDataObject, CStringArray& arrSources)
	{
		arrSources.RemoveAll();
		if (pDataObject == nullptr)
		{
			return false;
		}

		FORMATETC fmtDrop{ CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };
		STGMEDIUM stgMedium{};
		if (FAILED(pDataObject->GetData(&fmtDrop, &stgMedium)))
		{
			return false;
		}

		if ((stgMedium.tymed & TYMED_HGLOBAL) != 0)
		{
			const HDROP hDrop = static_cast<HDROP>(stgMedium.hGlobal);
			const UINT nCount = DragQueryFile(hDrop, 0xFFFFFFFF, nullptr, 0);
			for (UINT nIndex = 0; nIndex < nCount; ++nIndex)
			{
				const UINT nLength = DragQueryFile(hDrop, nIndex, nullptr, 0);
				if (nLength > 0)
				{
					CString strPath;
					DragQueryFile(hDrop, nIndex, strPath.GetBuffer(nLength), nLength + 1);
					strPath.ReleaseBuffer(nLength);
					arrSources.Add(strPath);
				}
			}
		}
		ReleaseStgMedium(&stgMedium);
		return !arrSources.IsEmpty();
	}

	// nothing can be dropped on itself or on a folder it contains, and files that are already in the destination are left alone
	bool CanDrop(const CStringArray& arrSources, const CString& strDestination)
	{
		if (strDestination.IsEmpty())
		{
			return false;
		}

		bool bAnySource = false;
		for (INT_PTR nIndex = 0; nIndex < arrSources.GetCount(); ++nIndex)
		{
			const CString strSource = arrSources.GetAt(nIndex);
			if (IsRootFolder(strSource) || IsSameOrInside(strDestination, strSource))
			{
				return false;
			}
			if (GetParentFolder(strSource).CompareNoCase(strDestination) != 0)
			{
				bAnySource = true;
			}
		}
		return bAnySource;
	}

	// Ctrl copies, Shift moves, and by default a move stays on the same volume while a copy crosses volumes
	DWORD GetEffect(DWORD dwKeyState, DWORD dwAllowedEffects, bool bSameVolume)
	{
		const bool bCtrl = (dwKeyState & MK_CONTROL) != 0;
		const bool bShift = (dwKeyState & MK_SHIFT) != 0;
		if (((dwKeyState & MK_ALT) != 0) || (bCtrl && bShift))
		{
			return DROPEFFECT_NONE; // shortcuts are not supported
		}

		DWORD dwEffect = bSameVolume ? DROPEFFECT_MOVE : DROPEFFECT_COPY;
		if (bCtrl)
		{
			dwEffect = DROPEFFECT_COPY;
		}
		else if (bShift)
		{
			dwEffect = DROPEFFECT_MOVE;
		}

		dwEffect &= dwAllowedEffects;
		if ((dwEffect == DROPEFFECT_NONE) && !bCtrl && !bShift)
		{
			// the drag source allows only one of the two operations
			dwEffect = ((dwAllowedEffects & DROPEFFECT_COPY) != 0) ? DROPEFFECT_COPY : (dwAllowedEffects & DROPEFFECT_MOVE);
		}
		return dwEffect;
	}

	void SetPerformedDropEffect(IDataObject* pDataObject, DWORD dwEffect)
	{
		static const CLIPFORMAT cfPerformedDropEffect = static_cast<CLIPFORMAT>(RegisterClipboardFormat(CFSTR_PERFORMEDDROPEFFECT));
		FORMATETC fmtEffect{ cfPerformedDropEffect, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };
		STGMEDIUM stgMedium{};
		stgMedium.tymed = TYMED_HGLOBAL;
		stgMedium.hGlobal = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, sizeof(DWORD));
		if (stgMedium.hGlobal != nullptr)
		{
			DWORD* pdwEffect = static_cast<DWORD*>(GlobalLock(stgMedium.hGlobal));
			if (pdwEffect != nullptr)
			{
				*pdwEffect = dwEffect;
				GlobalUnlock(stgMedium.hGlobal);
			}
			if (FAILED(pDataObject->SetData(&fmtEffect, &stgMedium, TRUE)))
			{
				ReleaseStgMedium(&stgMedium);
			}
		}
	}
}

// CFileDropTarget

CFileDropTarget::CFileDropTarget(CFileView* pFileView, HWND hWnd)
	: m_nRefCount{ 1 }
	, m_pFileView{ pFileView }
	, m_hWnd{ hWnd }
	, m_pDropTargetHelper{ nullptr }
	, m_bCanDrop{ false }
	, m_bSameVolume{ false }
	, m_bRightButton{ false }
	, m_nHighlightItem{ -1 }
	, m_nLastScroll{ 0 }
{
	ASSERT(m_pFileView != nullptr);
}

CFileDropTarget::~CFileDropTarget()
{
	if (m_pDropTargetHelper != nullptr)
	{
		m_pDropTargetHelper->Release();
		m_pDropTargetHelper = nullptr;
	}
}

STDMETHODIMP CFileDropTarget::QueryInterface(REFIID riid, void** ppvObject)
{
	if (ppvObject == nullptr)
	{
		return E_POINTER;
	}

	if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IDropTarget))
	{
		*ppvObject = static_cast<IDropTarget*>(this);
		AddRef();
		return S_OK;
	}

	*ppvObject = nullptr;
	return E_NOINTERFACE;
}

STDMETHODIMP_(ULONG) CFileDropTarget::AddRef()
{
	return static_cast<ULONG>(InterlockedIncrement(&m_nRefCount));
}

STDMETHODIMP_(ULONG) CFileDropTarget::Release()
{
	const LONG nRefCount = InterlockedDecrement(&m_nRefCount);
	if (nRefCount == 0)
	{
		delete this;
	}
	return static_cast<ULONG>(nRefCount);
}

STDMETHODIMP CFileDropTarget::DragEnter(IDataObject* pDataObject, DWORD dwKeyState, POINTL pt, DWORD* pdwEffect)
{
	if (pdwEffect == nullptr)
	{
		return E_INVALIDARG;
	}

	Reset();
	if (m_pDropTargetHelper == nullptr)
	{
		if (FAILED(CoCreateInstance(CLSID_DragDropHelper, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&m_pDropTargetHelper))))
		{
			m_pDropTargetHelper = nullptr; // the drag image is simply not shown over this window
		}
	}

	ReadSources(pDataObject, m_arrSources);
	*pdwEffect = Update(dwKeyState, pt, *pdwEffect);

	if (m_pDropTargetHelper != nullptr)
	{
		POINT ptScreen{ pt.x, pt.y };
		m_pDropTargetHelper->DragEnter(m_hWnd, pDataObject, &ptScreen, *pdwEffect);
	}
	return S_OK;
}

STDMETHODIMP CFileDropTarget::DragOver(DWORD dwKeyState, POINTL pt, DWORD* pdwEffect)
{
	if (pdwEffect == nullptr)
	{
		return E_INVALIDARG;
	}

	AutoScroll(pt);
	*pdwEffect = Update(dwKeyState, pt, *pdwEffect);

	if (m_pDropTargetHelper != nullptr)
	{
		POINT ptScreen{ pt.x, pt.y };
		m_pDropTargetHelper->DragOver(&ptScreen, *pdwEffect);
	}
	return S_OK;
}

STDMETHODIMP CFileDropTarget::DragLeave()
{
	if (m_pDropTargetHelper != nullptr)
	{
		m_pDropTargetHelper->DragLeave();
	}
	Reset();
	return S_OK;
}

STDMETHODIMP CFileDropTarget::Drop(IDataObject* pDataObject, DWORD dwKeyState, POINTL pt, DWORD* pdwEffect)
{
	if (pdwEffect == nullptr)
	{
		return E_INVALIDARG;
	}

	const DWORD dwAllowedEffects = *pdwEffect;
	*pdwEffect = DROPEFFECT_NONE;
	Highlight(-1);

	// the data object must not be used after this method returns, so the files are read again and copied or moved later
	int nFolderItem = -1;
	const CString strDestination = GetDestination(pt, nFolderItem);
	CStringArray arrSources;
	DWORD dwEffect = DROPEFFECT_NONE;
	if (ReadSources(pDataObject, arrSources) && CanDrop(arrSources, strDestination) && m_pFileView->CanAcceptDrop())
	{
		dwEffect = GetEffect(dwKeyState, dwAllowedEffects, IsSameVolume(arrSources.GetAt(0), strDestination));
	}

	if (m_pDropTargetHelper != nullptr)
	{
		POINT ptScreen{ pt.x, pt.y };
		m_pDropTargetHelper->Drop(pDataObject, &ptScreen, dwEffect);
	}

	if (dwEffect != DROPEFFECT_NONE)
	{
		std::unique_ptr<CDropRequest> pRequest = std::make_unique<CDropRequest>();
		pRequest->m_strDestination = strDestination;
		pRequest->m_dwEffect = dwEffect;
		pRequest->m_dwAllowedEffects = dwAllowedEffects & (DROPEFFECT_COPY | DROPEFFECT_MOVE);
		pRequest->m_bRightButton = m_bRightButton || ((dwKeyState & MK_RBUTTON) != 0);
		pRequest->m_ptScreen = CPoint{ pt.x, pt.y };
		for (INT_PTR nIndex = 0; nIndex < arrSources.GetCount(); ++nIndex)
		{
			const CString strSource = arrSources.GetAt(nIndex);
			if (GetParentFolder(strSource).CompareNoCase(strDestination) != 0)
			{
				pRequest->m_arrSources.Add(strSource);
			}
		}

		pRequest->m_strSourceFolder = GetParentFolder(pRequest->m_arrSources.GetAt(0));
		for (INT_PTR nIndex = 1; nIndex < pRequest->m_arrSources.GetCount(); ++nIndex)
		{
			if (GetParentFolder(pRequest->m_arrSources.GetAt(nIndex)).CompareNoCase(pRequest->m_strSourceFolder) != 0)
			{
				pRequest->m_strSourceFolder.Empty();
				break;
			}
		}

		if (pRequest->m_bRightButton || (dwEffect == DROPEFFECT_MOVE))
		{
			// the move is done by this application after the drop, so the drag source must not delete the files
			SetPerformedDropEffect(pDataObject, DROPEFFECT_NONE);
		}
		else
		{
			*pdwEffect = DROPEFFECT_COPY;
		}

		::SetForegroundWindow(::GetAncestor(m_hWnd, GA_ROOT));
		m_pFileView->QueueDrop(std::move(pRequest));
	}

	Reset();
	return S_OK;
}

CString CFileDropTarget::GetDestination(const POINTL& pt, int& nFolderItem) const
{
	nFolderItem = -1;
	CString strDestination = m_pFileView->m_pFileSystem.GetCurrentFolder();

	CSortListCtrl& listCtrl = m_pFileView->GetListCtrl();
	CPoint ptClient{ pt.x, pt.y };
	listCtrl.ScreenToClient(&ptClient);
	const int nItem = listCtrl.HitTest(ptClient);
	if ((nItem >= 0) && (nItem < listCtrl.GetItemCount()))
	{
		const int nIndex = static_cast<int>(listCtrl.GetItemData(nItem));
		if ((nIndex >= 0) && (nIndex < m_pFileView->m_pFileSystem.GetSize()))
		{
			CFileData* pFileData = m_pFileView->m_pFileSystem.GetAt(nIndex);
			if ((pFileData != nullptr) && pFileData->IsFolder())
			{
				const CString strFileName = pFileData->GetFileName();
				if (strFileName.CompareNoCase(_T("..")) == 0)
				{
					strDestination = GetParentFolder(strDestination);
					nFolderItem = nItem;
				}
				else if (strFileName.CompareNoCase(_T(".")) != 0)
				{
					strDestination += strFileName;
					strDestination += _T('\\');
					nFolderItem = nItem;
				}
			}
		}
	}
	return strDestination;
}

DWORD CFileDropTarget::Update(DWORD dwKeyState, const POINTL& pt, DWORD dwAllowedEffects)
{
	if ((dwKeyState & MK_RBUTTON) != 0)
	{
		m_bRightButton = true;
	}

	int nFolderItem = -1;
	const CString strDestination = GetDestination(pt, nFolderItem);
	if (strDestination.CompareNoCase(m_strDestination) != 0)
	{
		// the checks touch the file system, so they are repeated only when the pointer reaches another folder
		m_strDestination = strDestination;
		m_bCanDrop = CanDrop(m_arrSources, strDestination);
		m_bSameVolume = m_bCanDrop && IsSameVolume(m_arrSources.GetAt(0), strDestination);
	}

	DWORD dwEffect = DROPEFFECT_NONE;
	if (m_bCanDrop && m_pFileView->CanAcceptDrop())
	{
		dwEffect = GetEffect(dwKeyState, dwAllowedEffects, m_bSameVolume);
	}
	Highlight((dwEffect != DROPEFFECT_NONE) ? nFolderItem : -1);
	return dwEffect;
}

void CFileDropTarget::Highlight(int nItem)
{
	if (nItem != m_nHighlightItem)
	{
		CSortListCtrl& listCtrl = m_pFileView->GetListCtrl();
		if ((m_nHighlightItem >= 0) && (m_nHighlightItem < listCtrl.GetItemCount()))
		{
			listCtrl.SetItemState(m_nHighlightItem, 0, LVIS_DROPHILITED);
		}
		m_nHighlightItem = nItem;
		if ((m_nHighlightItem >= 0) && (m_nHighlightItem < listCtrl.GetItemCount()))
		{
			listCtrl.SetItemState(m_nHighlightItem, LVIS_DROPHILITED, LVIS_DROPHILITED);
		}
	}
}

void CFileDropTarget::AutoScroll(const POINTL& pt)
{
	CSortListCtrl& listCtrl = m_pFileView->GetListCtrl();
	CRect rectItems;
	listCtrl.GetWindowRect(&rectItems);
	const HWND hWndHeader = ListView_GetHeader(listCtrl.m_hWnd);
	if (::IsWindow(hWndHeader) && ::IsWindowVisible(hWndHeader))
	{
		CRect rectHeader;
		::GetWindowRect(hWndHeader, &rectHeader);
		rectItems.top = rectHeader.bottom;
	}

	const CPoint ptScreen{ pt.x, pt.y };
	if (!rectItems.PtInRect(ptScreen))
	{
		return;
	}

	int nScrollCode = -1;
	const int nMargin = GetSystemMetrics(SM_CYHSCROLL);
	if (ptScreen.y < (rectItems.top + nMargin))
	{
		nScrollCode = SB_LINEUP;
	}
	else if (ptScreen.y >= (rectItems.bottom - nMargin))
	{
		nScrollCode = SB_LINEDOWN;
	}

	const ULONGLONG nNow = GetTickCount64();
	if ((nScrollCode != -1) && ((nNow - m_nLastScroll) >= SCROLL_INTERVAL))
	{
		m_nLastScroll = nNow;
		if (m_pDropTargetHelper != nullptr)
		{
			m_pDropTargetHelper->Show(FALSE); // the drag image must not be on screen while the list scrolls
		}
		listCtrl.SendMessage(WM_VSCROLL, MAKEWPARAM(nScrollCode, 0), 0);
		listCtrl.UpdateWindow();
		if (m_pDropTargetHelper != nullptr)
		{
			m_pDropTargetHelper->Show(TRUE);
		}
	}
}

void CFileDropTarget::Reset()
{
	Highlight(-1);
	m_arrSources.RemoveAll();
	m_strDestination.Empty();
	m_bCanDrop = false;
	m_bSameVolume = false;
	m_bRightButton = false;
	m_nLastScroll = 0;
}
