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

#include <ShlObj.h>

class CFileView;

// CDropRequest describes the files dropped on a pane until they are copied or moved

class CDropRequest
{
public:
	CDropRequest() : m_dwEffect{ DROPEFFECT_NONE }, m_dwAllowedEffects{ DROPEFFECT_NONE }, m_bRightButton{ false } {}

public:
	CStringArray m_arrSources;	// full paths of the dropped files and folders
	CString m_strSourceFolder;	// folder containing all the sources, or empty if they come from several folders
	CString m_strDestination;	// destination folder, ending with a backslash
	DWORD m_dwEffect;			// DROPEFFECT_COPY or DROPEFFECT_MOVE
	DWORD m_dwAllowedEffects;	// the DROPEFFECT_COPY and DROPEFFECT_MOVE bits allowed by the drag source
	bool m_bRightButton;		// dropped with the right mouse button, so the user picks the operation
	CPoint m_ptScreen;			// where the drop happened
};

// CFileDropTarget: OLE drop target of a pane, accepting files from IntelliFile, Windows Explorer and the Desktop

class CFileDropTarget : public IDropTarget
{
public:
	CFileDropTarget(CFileView* pFileView, HWND hWnd);

	// IUnknown
	STDMETHODIMP QueryInterface(REFIID riid, void** ppvObject) override;
	STDMETHODIMP_(ULONG) AddRef() override;
	STDMETHODIMP_(ULONG) Release() override;

	// IDropTarget
	STDMETHODIMP DragEnter(IDataObject* pDataObject, DWORD dwKeyState, POINTL pt, DWORD* pdwEffect) override;
	STDMETHODIMP DragOver(DWORD dwKeyState, POINTL pt, DWORD* pdwEffect) override;
	STDMETHODIMP DragLeave() override;
	STDMETHODIMP Drop(IDataObject* pDataObject, DWORD dwKeyState, POINTL pt, DWORD* pdwEffect) override;

protected:
	virtual ~CFileDropTarget();

	CString GetDestination(const POINTL& pt, int& nFolderItem) const;
	DWORD Update(DWORD dwKeyState, const POINTL& pt, DWORD dwAllowedEffects);
	void Highlight(int nItem);
	void AutoScroll(const POINTL& pt);
	void Reset();

protected:
	LONG m_nRefCount;
	CFileView* m_pFileView;
	HWND m_hWnd;
	IDropTargetHelper* m_pDropTargetHelper;
	CStringArray m_arrSources;	// files being dragged, read when the drag enters the window
	CString m_strDestination;	// destination of the last update, used to avoid repeating the checks below
	bool m_bCanDrop;
	bool m_bSameVolume;
	bool m_bRightButton;	// the right button was down during the drag, as OLE may report it released when the files are dropped
	int m_nHighlightItem;
	ULONGLONG m_nLastScroll;
};
