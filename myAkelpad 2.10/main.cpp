#include "editor.h"
#include <commctrl.h>
#include <shellapi.h>
#include <algorithm>
#include <cwchar>
#include <string>
#include <vector>

#define ID_EDIT   1001
#define ID_STATUS 1002

static const wchar_t* kMainClass = L"myAkelPadMainWindow";
static const wchar_t* kSyncClass = L"myAkelPadSyncWindow";
static const wchar_t* kAppTitle = L"myAkelPad";

static std::wstring EscapeMenuText(const std::wstring& s)
{
    std::wstring r;
    r.reserve(s.size() + 4);
    for (wchar_t c : s)
    {
        if (c == L'&') r.push_back(L'&');
        r.push_back(c);
    }
    return r;
}

void BuildLanguageMenu()
{
    if (!g.hLangMenu) return;
    while (GetMenuItemCount(g.hLangMenu) > 0)
        DeleteMenu(g.hLangMenu, 0, MF_BYPOSITION);

    AppendMenuW(g.hLangMenu, MF_STRING, IDM_LANG_BASE, L"Автоопределение");
    AppendMenuW(g.hLangMenu, MF_SEPARATOR, 0, nullptr);
    int count = LanguageCount();
    for (int lang = 0; lang < count; ++lang)
        AppendMenuW(g.hLangMenu, MF_STRING, IDM_LANG_BASE + 1 + lang, LanguageName(lang));
    UpdateMenuChecks();
}

void RebuildRecentMenu()
{
    if (!g.hRecentMenu) return;
    while (GetMenuItemCount(g.hRecentMenu) > 0)
        DeleteMenu(g.hRecentMenu, 0, MF_BYPOSITION);

    if (g.recent.empty())
    {
        AppendMenuW(g.hRecentMenu, MF_STRING | MF_GRAYED, 0, L"(нет)");
    }
    else
    {
        int count = (int)g.recent.size();
        if (count > RECENTFILES) count = RECENTFILES;
        for (int i = 0; i < count; ++i)
        {
            std::wstring text = EscapeMenuText(g.recent[i]);
            // Keep menu items reasonable; show the tail of long paths.
            if (text.size() > 90)
                text = L"..." + text.substr(text.size() - 87);
            AppendMenuW(g.hRecentMenu, MF_STRING, IDM_RECENT_BASE + i, text.c_str());
        }
    }
    if (g.hFileMenu)
        EnableMenuItem(g.hFileMenu, 10, MF_BYPOSITION | (g.recent.empty() ? MF_GRAYED : MF_ENABLED));
}

static void UpdateCommandStates()
{
    if (!g.hMenu || !g.hEdit) return;
    CHARRANGE cr = {};
    SendMessageW(g.hEdit, EM_EXGETSEL, 0, (LPARAM)&cr);
    bool hasSel = cr.cpMin != cr.cpMax || BlockSelectionActive();
    EnableMenuItem(g.hMenu, IDM_EDIT_CUT, MF_BYCOMMAND | (hasSel ? MF_ENABLED : MF_GRAYED));
    EnableMenuItem(g.hMenu, IDM_EDIT_COPY, MF_BYCOMMAND | (hasSel ? MF_ENABLED : MF_GRAYED));
    EnableMenuItem(g.hMenu, IDM_EDIT_CLEAR, MF_BYCOMMAND | (hasSel ? MF_ENABLED : MF_GRAYED));
    EnableMenuItem(g.hMenu, IDM_EDIT_UNDO, MF_BYCOMMAND |
        (SendMessageW(g.hEdit, EM_CANUNDO, 0, 0) ? MF_ENABLED : MF_GRAYED));
    EnableMenuItem(g.hMenu, IDM_EDIT_REDO, MF_BYCOMMAND |
        (SendMessageW(g.hEdit, EM_CANREDO, 0, 0) ? MF_ENABLED : MF_GRAYED));
    EnableMenuItem(g.hMenu, IDM_EDIT_PASTE, MF_BYCOMMAND |
        (SendMessageW(g.hEdit, EM_CANPASTE, 0, 0) ? MF_ENABLED : MF_GRAYED));
    EnableMenuItem(g.hMenu, IDM_FILE_REOPEN, MF_BYCOMMAND |
        (g.filePath.empty() ? MF_GRAYED : MF_ENABLED));
    EnableMenuItem(g.hMenu, IDM_FILE_SAVE, MF_BYCOMMAND |
        ((g.modified || g.filePath.empty()) ? MF_ENABLED : MF_GRAYED));
}

void UpdateMenuChecks()
{
    if (!g.hMenu) return;

    CheckMenuItem(g.hMenu, IDM_VIEW_HIGHLIGHT, MF_BYCOMMAND |
                  (g.highlight ? MF_CHECKED : MF_UNCHECKED));
    CheckMenuItem(g.hMenu, IDM_EDIT_WRAP, MF_BYCOMMAND |
                  (g.wrap ? MF_CHECKED : MF_UNCHECKED));
    CheckMenuItem(g.hMenu, IDM_EDIT_KEEPSPACE, MF_BYCOMMAND |
                  (g.keepSpace ? MF_CHECKED : MF_UNCHECKED));
    CheckMenuItem(g.hMenu, IDM_SETTINGS_NEWWINDOW, MF_BYCOMMAND |
                  (!g.openInNewWindow ? MF_CHECKED : MF_UNCHECKED));
    CheckMenuItem(g.hMenu, IDM_ENCODING_SIGNATURE_UTF8, MF_BYCOMMAND |
                  (g.bom ? MF_CHECKED : MF_UNCHECKED));
    CheckMenuItem(g.hMenu, IDM_NEWLINE_WIN, MF_BYCOMMAND |
                  (!g.unixNewline ? MF_CHECKED : MF_UNCHECKED));
    CheckMenuItem(g.hMenu, IDM_NEWLINE_UNIX, MF_BYCOMMAND |
                  (g.unixNewline ? MF_CHECKED : MF_UNCHECKED));

    UINT saveEncodingId = IDM_ENCODING_SAVE_UTF8;
    if (g.encoding == ENC_UTF8) saveEncodingId = g.bom ? IDM_ENCODING_SAVE_UTF8BOM : IDM_ENCODING_SAVE_UTF8;
    else if (g.encoding == ENC_UTF16LE) saveEncodingId = IDM_ENCODING_SAVE_UTF16LE;
    else if (g.encoding == ENC_UTF16BE) saveEncodingId = IDM_ENCODING_SAVE_UTF16BE;
    else if (g.encoding == ENC_ANSI) saveEncodingId = IDM_ENCODING_SAVE_ANSI;
    UINT saveIds[] = { IDM_ENCODING_SAVE_UTF8, IDM_ENCODING_SAVE_UTF8BOM,
                       IDM_ENCODING_SAVE_UTF16LE, IDM_ENCODING_SAVE_UTF16BE,
                       IDM_ENCODING_SAVE_ANSI };
    for (UINT id : saveIds)
        CheckMenuItem(g.hMenu, id, MF_BYCOMMAND | (id == saveEncodingId ? MF_CHECKED : MF_UNCHECKED));

    if (g.hLangMenu)
    {
        int count = GetMenuItemCount(g.hLangMenu);
        UINT selected = (g.languageOverride < 0)
                        ? IDM_LANG_BASE
                        : (UINT)(IDM_LANG_BASE + 1 + g.languageOverride);
        for (int i = 0; i < count; ++i)
        {
            UINT id = GetMenuItemID(g.hLangMenu, i);
            if (id == (UINT)-1 || id == 0) continue;
            CheckMenuItem(g.hLangMenu, id, MF_BYCOMMAND |
                          (id == selected ? MF_CHECKED : MF_UNCHECKED));
        }
    }
}

static const int kEditorTopGap = 4;
static HBRUSH gGapBrush = nullptr;
static COLORREF gGapBrushColor = 0;

static COLORREF GetEditorGapColor()
{
    const SyntaxTheme& theme = GetSyntaxTheme(DefaultSyntaxThemeIndex());
    int r = GetRValue(theme.background);
    int gr = GetGValue(theme.background);
    int b = GetBValue(theme.background);
    if ((r + gr + b) / 3 > 128)
    {
        r = r > 55 ? r - 55 : 0;
        gr = gr > 55 ? gr - 55 : 0;
        b = b > 55 ? b - 55 : 0;
    }
    else
    {
        r = r > 14 ? r - 14 : 0;
        gr = gr > 14 ? gr - 14 : 0;
        b = b > 14 ? b - 14 : 0;
    }
    return RGB(r, gr, b);
}

static HBRUSH GetGapBrush()
{
    COLORREF color = GetEditorGapColor();
    if (!gGapBrush || color != gGapBrushColor)
    {
        if (gGapBrush) DeleteObject(gGapBrush);
        gGapBrush = CreateSolidBrush(color);
        gGapBrushColor = color;
    }
    return gGapBrush;
}

static void ApplyStartupOptions()
{
    if (g.wrap)
        SendMessageW(g.hEdit, EM_SETTARGETDEVICE, (WPARAM)nullptr, 0);
    else
        SendMessageW(g.hEdit, EM_SETTARGETDEVICE, (WPARAM)nullptr, 1);
}

struct MonitorWorkArea
{
    RECT work;
    bool primary;
};

static BOOL CALLBACK CollectMonitorProc(HMONITOR hMon, HDC, LPRECT, LPARAM lParam)
{
    std::vector<MonitorWorkArea>* list = (std::vector<MonitorWorkArea>*)lParam;
    MONITORINFO mi = {};
    mi.cbSize = sizeof(mi);
    if (GetMonitorInfoW(hMon, &mi))
    {
        MonitorWorkArea item = {};
        item.work = mi.rcWork;
        item.primary = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;
        list->push_back(item);
    }
    return TRUE;
}

static void GetSortedMonitors(std::vector<MonitorWorkArea>& monitors)
{
    monitors.clear();
    EnumDisplayMonitors(nullptr, nullptr, CollectMonitorProc, (LPARAM)&monitors);
    std::sort(monitors.begin(), monitors.end(), [](const MonitorWorkArea& a, const MonitorWorkArea& b)
    {
        if (a.primary != b.primary) return a.primary > b.primary;
        if (a.work.left != b.work.left) return a.work.left < b.work.left;
        return a.work.top < b.work.top;
    });
}

static bool IsRectVisibleOnAnyMonitor(const RECT& rect)
{
    if (rect.right - rect.left < 200 || rect.bottom - rect.top < 100)
        return false;
    std::vector<MonitorWorkArea> monitors;
    GetSortedMonitors(monitors);
    for (const MonitorWorkArea& m : monitors)
    {
        RECT inter = {};
        if (IntersectRect(&inter, &rect, &m.work))
        {
            int w = inter.right - inter.left;
            int h = inter.bottom - inter.top;
            if (w >= 120 && h >= 60)
                return true;
        }
    }
    return false;
}

static void PlaceWindowOnPreferredMonitor(HWND hWnd)
{
    std::vector<MonitorWorkArea> monitors;
    GetSortedMonitors(monitors);
    if (monitors.empty())
        return;

    int index = 0;
    if (g.monitor >= 1)
    {
        index = g.monitor - 1;
        if (index >= (int)monitors.size())
            index = (int)monitors.size() - 1;
    }
    else if (monitors.size() > 1)
    {
        // First launch without saved placement: use the second monitor.
        index = 1;
    }

    const RECT& work = monitors[(size_t)index].work;
    int workW = work.right - work.left;
    int workH = work.bottom - work.top;
    if (workW <= 0 || workH <= 0)
        return;

    int width = workW - 120;
    if (width > 1400) width = 1400;
    if (width < 640) width = workW;
    if (width > workW) width = workW;

    int height = workH - 120;
    if (height > 900) height = 900;
    if (height < 480) height = workH;
    if (height > workH) height = workH;

    if (g.hasWindowRect)
    {
        int savedW = g.windowRect.right - g.windowRect.left;
        int savedH = g.windowRect.bottom - g.windowRect.top;
        if (savedW >= 200 && savedW <= workW) width = savedW;
        if (savedH >= 100 && savedH <= workH) height = savedH;
    }

    int x = work.left + (workW - width) / 2;
    int y = work.top + (workH - height) / 2;
    SetWindowPos(hWnd, nullptr, x, y, width, height, SWP_NOZORDER | SWP_NOACTIVATE);
}

static bool RestoreWindowPlacement(HWND hWnd)
{
    if (!g.hasWindowRect || !IsRectVisibleOnAnyMonitor(g.windowRect))
        return false;
    int width = g.windowRect.right - g.windowRect.left;
    int height = g.windowRect.bottom - g.windowRect.top;
    SetWindowPos(hWnd, nullptr, g.windowRect.left, g.windowRect.top, width, height,
                 SWP_NOZORDER | SWP_NOACTIVATE);
    return true;
}

static bool ParseMonitorSwitch(const std::wstring& arg, int& monitor)
{
    const wchar_t* value = nullptr;
    if (arg.rfind(L"/monitor:", 0) == 0)
        value = arg.c_str() + 9;
    else if (arg.rfind(L"--monitor=", 0) == 0)
        value = arg.c_str() + 10;
    else if (arg.rfind(L"/m:", 0) == 0)
        value = arg.c_str() + 3;
    if (!value || !*value)
        return false;
    wchar_t* end = nullptr;
    long parsed = wcstol(value, &end, 10);
    if (!end || *end != 0 || parsed < 0 || parsed > 32)
        return false;
    monitor = (int)parsed;
    return true;
}

static LRESULT CALLBACK MainWndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg)
    {
        case WM_CREATE:
        {
            g.hMain = hWnd;
            g.hInstance = ((LPCREATESTRUCTW)lParam)->hInstance;

            g.hMenu = GetMenu(hWnd);
            g.hFileMenu = GetSubMenu(g.hMenu, 0);
            g.hViewMenu = GetSubMenu(g.hMenu, 3);
            g.hLangMenu = GetSubMenu(g.hViewMenu, 2);
            g.hRecentMenu = GetSubMenu(g.hFileMenu, 10);

            g.hStatus = CreateWindowExW(0, STATUSCLASSNAMEW, L"",
                WS_CHILD | WS_VISIBLE | SBARS_SIZEGRIP,
                0, 0, 0, 0, hWnd, (HMENU)(INT_PTR)ID_STATUS, g.hInstance, nullptr);
            HDC hdc = GetDC(hWnd);
            int dpi = hdc ? GetDeviceCaps(hdc, LOGPIXELSX) : 96;
            if (hdc) ReleaseDC(hWnd, hdc);
            if (dpi <= 0) dpi = 96;
            int parts[6] = {
                MulDiv(90, dpi, 96),
                MulDiv(170, dpi, 96),
                MulDiv(340, dpi, 96),
                MulDiv(500, dpi, 96),
                MulDiv(660, dpi, 96),
                -1
            };
            SendMessageW(g.hStatus, SB_SETPARTS, 6, (LPARAM)parts);

            LoadLibraryW(L"Msftedit.dll");
            g.hEdit = CreateWindowExW(0, MSFTEDIT_CLASS, L"",
                WS_CHILD | WS_VISIBLE | WS_HSCROLL | WS_VSCROLL |
                ES_MULTILINE | ES_AUTOHSCROLL | ES_AUTOVSCROLL |
                ES_NOHIDESEL | ES_SAVESEL | ES_DISABLENOSCROLL | ES_WANTRETURN,
                0, 0, 0, 0, hWnd, (HMENU)(INT_PTR)ID_EDIT, g.hInstance, nullptr);
            if (!g.hEdit)
            {
                MessageBoxW(hWnd, L"Не удалось создать редактор RichEdit 4.1 (Msftedit.dll).",
                            kAppTitle, MB_OK | MB_ICONERROR);
                return -1;
            }

            SendMessageW(g.hEdit, EM_EXLIMITTEXT, 0, 0x7FFFFFF0);
            SendMessageW(g.hEdit, EM_SETTEXTMODE, TM_PLAINTEXT | TM_MULTILEVELUNDO | TM_MULTICODEPAGE, 0);
            SendMessageW(g.hEdit, EM_SETEVENTMASK, 0,
                         ENM_SELCHANGE | ENM_CHANGE | ENM_KEYEVENTS | ENM_MOUSEEVENTS);
            SendMessageW(g.hEdit, EM_SETLANGOPTIONS, 0, 0);

            // Hidden owner window used to find an already opened file.
            WNDCLASSW dummy = {};
            dummy.lpfnWndProc = DefWindowProcW;
            dummy.hInstance = g.hInstance;
            dummy.lpszClassName = kSyncClass;
            RegisterClassW(&dummy);
            g.hSync = CreateWindowExW(0, kSyncClass, L"", WS_POPUP,
                                      0, 0, 0, 0, hWnd, nullptr, g.hInstance, nullptr);

            BuildLanguageMenu();
            RebuildRecentMenu();
            InitEditorControl();
            ApplyStartupOptions();
            UpdateMenuChecks();

            DragAcceptFiles(hWnd, TRUE);
            return 0;
        }

        case WM_SIZE:
        {
            if (g.hStatus)
            {
                SendMessageW(g.hStatus, WM_SIZE, wParam, lParam);
                RECT sr = {};
                GetWindowRect(g.hStatus, &sr);
                int sh = sr.bottom - sr.top;
                int w = LOWORD(lParam);
                int h = HIWORD(lParam);
                int editH = h - sh - kEditorTopGap;
                if (editH < 0) editH = 0;
                MoveWindow(g.hEdit, 0, kEditorTopGap, w, editH, TRUE);
                UpdateEditorGutter();
                BlockSelectionRefresh();
                RefreshEditorView();
            }
            return 0;
        }


        case WM_ERASEBKGND:
        {
            RECT rc = {};
            GetClientRect(hWnd, &rc);
            FillRect((HDC)wParam, &rc, GetGapBrush());
            return 1;
        }

        case WM_SETFOCUS:
            if (g.hEdit) SetFocus(g.hEdit);
            return 0;

        case WM_TIMER:
            if (wParam == 1)
            {
                CancelHighlightTimer();
                HighlightNow();
                return 0;
            }
            break;

        case WM_COMMAND:
        {
            UINT id = LOWORD(wParam);
            if (id == ID_EDIT)
            {
                if (HIWORD(wParam) == EN_CHANGE)
                {
                    OnEditorChanged();
                    return 0;
                }
                return 0;
            }

            if (id >= IDM_RECENT_BASE && id < IDM_RECENT_BASE + RECENTFILES)
            {
                size_t index = (size_t)(id - IDM_RECENT_BASE);
                if (index < g.recent.size())
                    FileOpenPath(g.recent[index], -1, true);
                return 0;
            }

            if (id >= IDM_LANG_BASE && id < IDM_LANG_BASE + 1 + (UINT)LanguageCount())
            {
                UINT offset = id - IDM_LANG_BASE;
                if (offset == 0)
                {
                    g.languageOverride = -1;
                    g.language = DetectLanguage(g.filePath.empty() ? nullptr : g.filePath.c_str(),
                                                GetEditorPlainText(false));
                }
                else
                {
                    int lang = (int)offset - 1;
                    if (lang >= 0 && lang < LanguageCount())
                        g.languageOverride = lang;
                    if (g.languageOverride >= 0)
                        g.language = g.languageOverride;
                }
                HighlightNow();
                UpdateStatus();
                UpdateMenuChecks();
                return 0;
            }

            switch (id)
            {
                case IDM_FILE_NEW: FileNew(); break;
                case IDM_FILE_NEWWINDOW: FileNewWindow(); break;
                case IDM_FILE_OPEN: FileOpen(); break;
                case IDM_FILE_REOPEN: FileReopen(); break;
                case IDM_FILE_SAVE: FileSave(); break;
                case IDM_FILE_SAVEAS: FileSaveAs(); break;
                case IDM_FILE_PAGESETUP: FilePageSetup(); break;
                case IDM_FILE_PRINT: FilePrint(); break;
                case IDM_FILE_EXIT: FileExit(); break;

                case IDM_EDIT_UNDO: EditUndo(); break;
                case IDM_EDIT_REDO: EditRedo(); break;
                case IDM_EDIT_CUT: EditCut(); break;
                case IDM_EDIT_COPY: EditCopy(); break;
                case IDM_EDIT_PASTE: EditPaste(); break;
                case IDM_EDIT_CLEAR: EditClear(); break;
                case IDM_EDIT_SELECTALL: EditSelectAll(); break;
                case IDM_EDIT_INSERTCHAR: EditInsertChar(); break;
                case IDM_EDIT_WRAP: EditToggleWrap(); break;
                case IDM_EDIT_KEEPSPACE: EditToggleKeepSpace(); break;
                case IDM_NONMENU_DELLINE: DeleteCurrentLine(); break;
                case IDM_NONMENU_CHANGESIZE:
                {
                    LONG_PTR style = GetWindowLongPtrW(g.hMain, GWL_STYLE);
                    if (style & WS_MAXIMIZE)
                        ShowWindow(g.hMain, SW_RESTORE);
                    else
                        ShowWindow(g.hMain, SW_MAXIMIZE);
                    break;
                }

                case IDM_SEARCH_FIND: SearchFind(); break;
                case IDM_SEARCH_FINDNEXT: SearchFindNext(); break;
                case IDM_SEARCH_FINDOTHER: SearchFindOther(); break;
                case IDM_SEARCH_REPLACE: SearchReplace(); break;
                case IDM_SEARCH_GOTOLINE: SearchGoToLine(); break;

                case IDM_VIEW_HIGHLIGHT:
                    g.highlight = !g.highlight;
                    if (!g.highlight) CancelHighlightTimer();
                    HighlightNow();
                    UpdateMenuChecks();
                    UpdateStatus();
                    break;
                case IDM_ENCODING_OPEN_AUTO: FileOpenAs(-1); break;
                case IDM_ENCODING_OPEN_UTF8: FileOpenAs(ENC_UTF8); break;
                case IDM_ENCODING_OPEN_UTF16LE: FileOpenAs(ENC_UTF16LE); break;
                case IDM_ENCODING_OPEN_UTF16BE: FileOpenAs(ENC_UTF16BE); break;
                case IDM_ENCODING_OPEN_ANSI: FileOpenAs(ENC_ANSI); break;
                case IDM_ENCODING_SAVE_UTF8: FileSaveInEncoding(ENC_UTF8, false); break;
                case IDM_ENCODING_SAVE_UTF8BOM: FileSaveInEncoding(ENC_UTF8, true); break;
                case IDM_ENCODING_SAVE_UTF16LE: FileSaveInEncoding(ENC_UTF16LE, true); break;
                case IDM_ENCODING_SAVE_UTF16BE: FileSaveInEncoding(ENC_UTF16BE, true); break;
                case IDM_ENCODING_SAVE_ANSI: FileSaveInEncoding(ENC_ANSI, false); break;
                case IDM_ENCODING_SIGNATURE_UTF8:
                    g.bom = !g.bom;
                    UpdateStatus();
                    UpdateMenuChecks();
                    break;
                case IDM_NEWLINE_WIN:
                    if (g.unixNewline) { g.unixNewline = false; SetDocumentModified(true); }
                    UpdateMenuChecks();
                    break;
                case IDM_NEWLINE_UNIX:
                    if (!g.unixNewline) { g.unixNewline = true; SetDocumentModified(true); }
                    UpdateMenuChecks();
                    break;

                case IDM_SETTINGS_FONT: SettingsFont(); break;
                case IDM_SETTINGS_TAB: SettingsTab(); break;
                case IDM_SETTINGS_NEWWINDOW: SettingsToggleNewWindow(); break;
                case IDM_HELP_ABOUT: HelpAbout(); break;
                default: break;
            }
            return 0;
        }

        case WM_NOTIFY:
        {
            NMHDR* nh = (NMHDR*)lParam;
            if (nh->idFrom == ID_EDIT && nh->hwndFrom == g.hEdit)
            {
                if (nh->code == EN_SELCHANGE)
                {
                    OnEditorSelectionChanged();
                    return 0;
                }
                if (nh->code == EN_MSGFILTER)
                {
                    LRESULT res = 0;
                    OnEditorMessage(nh->code, wParam, lParam, res);
                    return res;
                }
            }
            else if (nh->idFrom == ID_STATUS && nh->code == NM_CLICK)
            {
                NMMOUSE* mm = (NMMOUSE*)lParam;
                if (mm->dwItemSpec == 0)
                    SearchGoToLine();
                else if (mm->dwItemSpec == 1)
                {
                    g.insertMode = !g.insertMode;
                    UpdateStatus();
                }
                else if (mm->dwItemSpec == 4)
                {
                    SearchFindNext();
                }
                return 0;
            }
            return 0;
        }

        case WM_INITMENUPOPUP:
        case WM_INITMENU:
            UpdateMenuChecks();
            UpdateCommandStates();
            return 0;

        case WM_DROPFILES:
        {
            HDROP drop = (HDROP)wParam;
            wchar_t path[32768] = {};
            if (DragQueryFileW(drop, 0, path, 32768) > 0)
            {
                DragFinish(drop);
                FileOpenPath(path, -1, true);
            }
            else
            {
                DragFinish(drop);
            }
            return 0;
        }

        case WM_CLOSE:
            FileExit();
            return 0;

        case WM_DESTROY:
            if (gGapBrush)
            {
                DeleteObject(gGapBrush);
                gGapBrush = nullptr;
            }
            SaveSettings();
            DestroyEditorResources();
            PostQuitMessage(0);
            return 0;
    }

    return DefWindowProcW(hWnd, msg, wParam, lParam);
}

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE, LPSTR, int nCmdShow)
{
    g.hInstance = hInstance;
    INITCOMMONCONTROLSEX icc = {};
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_BAR_CLASSES;
    InitCommonControlsEx(&icc);
    LoadSettings();

    std::wstring startupPath;
    int explicitMonitor = -1;
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv)
    {
        for (int i = 1; i < argc; ++i)
        {
            if (!argv[i] || !argv[i][0]) continue;
            std::wstring arg = argv[i];
            int parsedMonitor = 0;
            if (ParseMonitorSwitch(arg, parsedMonitor))
            {
                explicitMonitor = parsedMonitor;
                continue;
            }
            if (arg[0] == L'/' && arg.size() >= 2 &&
                (arg[1] == L'p' || arg[1] == L'P'))
                continue; // legacy /p switch, ignored
            if (startupPath.empty())
                startupPath = arg;
        }
        LocalFree(argv);
    }
    if (explicitMonitor >= 0)
    {
        g.monitor = explicitMonitor;
        SaveSettings();
    }

    // If the user prefers reusing a window, focus an already opened file.
    if (!startupPath.empty() && !g.openInNewWindow)
    {
        wchar_t full[32768] = {};
        DWORD n = GetFullPathNameW(startupPath.c_str(), 32768, full, nullptr);
        if (n > 0 && n < 32768)
        {
            HWND sync = FindWindowW(kSyncClass, full);
            if (sync)
            {
                HWND owner = GetWindow(sync, GW_OWNER);
                if (owner)
                {
                    ShowWindow(owner, SW_RESTORE);
                    SetForegroundWindow(owner);
                    return 0;
                }
            }
        }
    }

    WNDCLASSW wc = {};
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = MainWndProc;
    wc.hInstance = hInstance;
    wc.hIcon = LoadIconW(hInstance, MAKEINTRESOURCEW(IDI_ICON1));
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpszMenuName = MAKEINTRESOURCEW(IDM_APPMENU);
    wc.lpszClassName = kMainClass;
    if (!RegisterClassW(&wc))
        return 0;

    // The editor paints each frame into its own back buffer (see WM_PAINT in
    // editor_block.cpp). WS_EX_COMPOSITED on the parent is redundant here and
    // makes wheel/scrollbar scrolling of RichEdit noticeably flickery and slow.
    HWND hWnd = CreateWindowExW(WS_EX_ACCEPTFILES, kMainClass, kAppTitle,
                                WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                                CW_USEDEFAULT, CW_USEDEFAULT,
                                CW_USEDEFAULT, CW_USEDEFAULT,
                                nullptr, nullptr, hInstance, nullptr);
    if (!hWnd) return 0;

    bool restoredPlacement = false;
    if (explicitMonitor < 0)
        restoredPlacement = RestoreWindowPlacement(hWnd);
    if (!restoredPlacement)
        PlaceWindowOnPreferredMonitor(hWnd);

    if (!startupPath.empty())
        OpenStartupFile(startupPath);

    int showCommand = nCmdShow;
    if (restoredPlacement && g.windowMaximized)
        showCommand = SW_SHOWMAXIMIZED;
    ShowWindow(hWnd, showCommand);
    UpdateWindow(hWnd);
    if (g.hEdit) SetFocus(g.hEdit);

    HACCEL hAccel = LoadAcceleratorsW(hInstance, MAKEINTRESOURCEW(IDM_APPMENU));
    MSG msg = {};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0)
    {
        if (!hAccel || !TranslateAcceleratorW(hWnd, hAccel, &msg))
        {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    return (int)msg.wParam;
}
