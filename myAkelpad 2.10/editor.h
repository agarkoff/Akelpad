#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <richedit.h>
#include <string>
#include <vector>

#include "syntax.h"
#include "resource.h"

#define RECENTFILES 10
#define DELIMITERS_SIZE 256

enum TextEncoding
{
    ENC_UTF8 = 0,
    ENC_UTF16LE,
    ENC_UTF16BE,
    ENC_ANSI
};

struct RecentFilePosition
{
    int line = -1;
    int column = 0;
    LONG scrollX = 0;
    LONG scrollY = 0;
};

struct AppState
{
    HINSTANCE hInstance = nullptr;
    HWND hMain = nullptr;
    HWND hEdit = nullptr;
    HWND hStatus = nullptr;
    HWND hSync = nullptr;

    HMENU hMenu = nullptr;
    HMENU hFileMenu = nullptr;
    HMENU hViewMenu = nullptr;
    HMENU hLangMenu = nullptr;
    HMENU hRecentMenu = nullptr;

    std::wstring filePath;
    bool modified = false;
    TextEncoding encoding = ENC_UTF8;
    bool bom = false;
    bool unixNewline = false;

    int languageOverride = -1; // -1 = auto detect
    int language = LANG_PLAIN;

    bool highlight = true;
    bool wrap = false;
    bool keepSpace = false;
    bool insertMode = true;
    bool openInNewWindow = true;
    int monitor = 0; // 0 = auto (prefer second monitor), otherwise 1-based monitor number
    RECT windowRect = {};
    bool hasWindowRect = false;
    bool windowMaximized = false;

    LOGFONTW logFont = {};
    int tabSize = 4;
    wchar_t delimiters[DELIMITERS_SIZE] = L" ;";
    HFONT hFont = nullptr;

    bool suppressChange = false;
    bool inHighlight = false;
    UINT_PTR highlightTimer = 0;

    std::vector<std::wstring> recent;
    std::vector<RecentFilePosition> recentPositions;

    PAGESETUPDLGW psd = {};
    PRINTDLGW pd = {};
    bool printDefaultsReady = false;
};

extern AppState g;

// main.cpp UI helpers used by editor.cpp
void BuildLanguageMenu();
void RebuildRecentMenu();
void UpdateMenuChecks();

// editor.cpp
void InitEditorControl();
void DestroyEditorResources();
void ApplyEditorFont();
void ApplyThemeToEditor();
void SetTabSizeSetting();
void HighlightNow();
void ScheduleHighlight();
void CancelHighlightTimer();

void UpdateTitle();
void UpdateStatus();
void SetDocumentModified(bool modified);
void OnEditorChanged();
void OnEditorSelectionChanged();
void OnEditorMessage(UINT msg, WPARAM wParam, LPARAM lParam, LRESULT& result);
void ShowEditorContextMenu(POINT screenPt);

void InitBlockSelection();
void ShutdownBlockSelection();
bool BlockSelectionActive();
void BlockSelectionRefresh();
void ScrollRangeIntoView(long cpMin, long cpMax);
void UpdateEditorGutter();
void RefreshEditorView();
int GetCaretLineIndex();
void BlockSelectionClear();
bool BlockSelectionCopy();
bool BlockSelectionCut();
bool BlockSelectionPaste();
bool BlockSelectionDelete();

std::wstring GetEditorPlainText(bool forSave);
void SetEditorText(const std::wstring& text);

void FileNew();
void FileNewWindow();
void FileOpen();
void FileOpenAs(int forcedMode);
void FileOpenPath(const std::wstring& path, int forcedMode, bool mustExist);
void FileReopen();
bool FileSave();
bool FileSaveAs();
void FileSaveInEncoding(TextEncoding encoding, bool bom);
void FilePageSetup();
void FilePrint();
void FileExit();
void OpenStartupFile(const std::wstring& path);

void EditUndo();
void EditRedo();
void EditCut();
void EditCopy();
void EditPaste();
void EditClear();
void EditSelectAll();
void EditInsertChar();
void EditToggleWrap();
void EditToggleKeepSpace();
void DeleteCurrentLine();
void IndentSelection(bool add);
void InsertNewlineWithIndent();

void SearchFind();
void SearchFindNext();
void SearchFindOther();
void SearchReplace();
void SearchGoToLine();
void RefreshSearchHighlights();
bool CollectSearchMatches(std::vector<CHARRANGE>& matches);

void SettingsFont();
void SettingsTab();
void SettingsToggleNewWindow();
void HelpAbout();

void LoadSettings();
void SaveSettings();
void InitPrintDefaults();
void ShowError(const wchar_t* message);
void ShowError(const std::wstring& message);

const wchar_t* EncodingDisplayName();
