#include "editor.h"
#include <richedit.h>
#include <richole.h>
#include <tom.h>
#include <shellapi.h>
#include <cwchar>
#include <vector>
#include <algorithm>

AppState g;

#define APP_TITLE L"myAkelPad"
#define SETTINGS_KEY L"Software\\myAkelPad"

static_assert(sizeof(RecentFilePosition) == 4 * sizeof(LONG),
              "RecentFilePosition must have a stable binary layout");

static const UINT_PTR IDT_HIGHLIGHT = 1;

static std::vector<CHARRANGE> s_searchMatches;
static bool s_searchQueryActive = false;

static const COLORREF kSearchMatchBackColor = RGB(255, 238, 140);

static int GetScreenDpiY()
{
    HDC hdc = GetDC(nullptr);
    int dpi = hdc ? GetDeviceCaps(hdc, LOGPIXELSY) : 96;
    if (hdc) ReleaseDC(nullptr, hdc);
    if (dpi <= 0) dpi = 96;
    return dpi;
}

void ShowError(const wchar_t* message)
{
    MessageBoxW(g.hMain, message, APP_TITLE, MB_OK | MB_ICONERROR);
}

void ShowError(const std::wstring& message)
{
    MessageBoxW(g.hMain, message.c_str(), APP_TITLE, MB_OK | MB_ICONERROR);
}

// ------------------------------------------------------------------ TOM access

struct TomDoc
{
    ITextDocument* doc = nullptr;
    ITextRange* full = nullptr;
    IRichEditOle* ole = nullptr;

    bool Open(HWND hEdit)
    {
        doc = nullptr;
        full = nullptr;
        ole = nullptr;
        if (!SendMessageW(hEdit, EM_GETOLEINTERFACE, 0, (LPARAM)&ole) || !ole)
            return false;
        HRESULT hr = ole->QueryInterface(__uuidof(ITextDocument), (void**)&doc);
        ole->Release();
        ole = nullptr;
        if (FAILED(hr) || !doc)
            return false;
        hr = doc->Range(0, tomForward, &full);
        if (FAILED(hr) || !full)
        {
            doc->Release();
            doc = nullptr;
            return false;
        }
        return true;
    }

    ~TomDoc()
    {
        if (full) full->Release();
        if (doc) doc->Release();
    }
};

std::wstring GetEditorPlainText(bool forSave)
{
    TomDoc td;
    if (!td.Open(g.hEdit))
        return L"";
    BSTR b = nullptr;
    if (FAILED(td.full->GetText(&b)) || !b)
        return L"";
    std::wstring text(b, SysStringLen(b));
    SysFreeString(b);
    // With TM_PLAINTEXT RichEdit's TOM text does not contain a phantom
    // trailing paragraph mark, so the text can be written back verbatim.
    (void)forSave;
    return text;
}

void SetEditorText(const std::wstring& text)
{
    BlockSelectionClear();
    g.suppressChange = true;
    SendMessageW(g.hEdit, WM_SETTEXT, 0, (LPARAM)text.c_str());
    SendMessageW(g.hEdit, EM_EMPTYUNDOBUFFER, 0, 0);
    SendMessageW(g.hEdit, EM_SETMODIFY, FALSE, 0);
    CHARRANGE cr = { 0, 0 };
    SendMessageW(g.hEdit, EM_EXSETSEL, 0, (LPARAM)&cr);
    g.suppressChange = false;
    UpdateEditorGutter();
    RefreshEditorView();
}

// ------------------------------------------------------------------ Formatting

static void ApplyDefaultCharFormat(bool includeFont)
{
    const SyntaxTheme& theme = GetSyntaxTheme(DefaultSyntaxThemeIndex());
    CHARFORMAT2W cf = {};
    cf.cbSize = sizeof(cf);
    cf.dwMask = CFM_COLOR | CFM_BOLD | CFM_ITALIC | CFM_BACKCOLOR;
    cf.dwEffects = 0;
    cf.crTextColor = theme.foreground;
    cf.crBackColor = theme.background;
    if (includeFont)
    {
        cf.dwMask |= CFM_FACE | CFM_SIZE | CFM_CHARSET;
        lstrcpynW(cf.szFaceName, g.logFont.lfFaceName, LF_FACESIZE);
        int h = g.logFont.lfHeight < 0 ? -g.logFont.lfHeight : g.logFont.lfHeight;
        cf.yHeight = MulDiv(h, 1440, GetScreenDpiY());
        if (cf.yHeight < 20) cf.yHeight = 20;
        cf.bCharSet = g.logFont.lfCharSet ? g.logFont.lfCharSet : DEFAULT_CHARSET;
        cf.bPitchAndFamily = g.logFont.lfPitchAndFamily;
    }
    bool oldInHighlight = g.inHighlight;
    g.inHighlight = true;
    SendMessageW(g.hEdit, EM_SETCHARFORMAT, SCF_ALL, (LPARAM)&cf);
    SendMessageW(g.hEdit, EM_SETCHARFORMAT, SCF_DEFAULT, (LPARAM)&cf);
    g.inHighlight = oldInHighlight;
}

void ApplyEditorFont()
{
    HFONT hNew = CreateFontIndirectW(&g.logFont);
    if (!hNew) return;
    bool oldInHighlight = g.inHighlight;
    g.inHighlight = true;
    SendMessageW(g.hEdit, WM_SETFONT, (WPARAM)hNew, TRUE);
    if (g.hFont) DeleteObject(g.hFont);
    g.hFont = hNew;
    SendMessageW(g.hEdit, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELONG(6, 6));
    ApplyDefaultCharFormat(true);
    g.inHighlight = oldInHighlight;
    SetTabSizeSetting();
    UpdateEditorGutter();
    BlockSelectionRefresh();
}

void ApplyThemeToEditor()
{
    if (!g.hEdit) return;
    const SyntaxTheme& theme = GetSyntaxTheme(DefaultSyntaxThemeIndex());
    bool oldInHighlight = g.inHighlight;
    g.inHighlight = true;
    SendMessageW(g.hEdit, EM_SETBKGNDCOLOR, 0, theme.background);
    ApplyDefaultCharFormat(false);
    g.inHighlight = oldInHighlight;
    InvalidateRect(g.hEdit, nullptr, TRUE);
    if (g.hMain) InvalidateRect(g.hMain, nullptr, TRUE);
    BlockSelectionRefresh();
}

void SetTabSizeSetting()
{
    if (!g.hEdit) return;
    int size = g.tabSize;
    if (size < 1) size = 1;
    if (size > 64) size = 64;
    DWORD tab = (DWORD)(size * 4);
    bool oldInHighlight = g.inHighlight;
    g.inHighlight = true;
    SendMessageW(g.hEdit, EM_SETTABSTOPS, 1, (LPARAM)&tab);
    g.inHighlight = oldInHighlight;
    InvalidateRect(g.hEdit, nullptr, TRUE);
    BlockSelectionRefresh();
}

void CancelHighlightTimer()
{
    if (g.highlightTimer && g.hMain)
    {
        KillTimer(g.hMain, IDT_HIGHLIGHT);
        g.highlightTimer = 0;
    }
}

void ScheduleHighlight()
{
    if (!g.hMain) return;
    if (!g.highlightTimer)
        g.highlightTimer = SetTimer(g.hMain, IDT_HIGHLIGHT, 160, nullptr);
}

static void ApplySearchBackgrounds(ITextRange* full)
{
    if (!full) return;
    const SyntaxTheme& theme = GetSyntaxTheme(DefaultSyntaxThemeIndex());
    ITextFont* font = nullptr;
    if (SUCCEEDED(full->GetFont(&font)) && font)
    {
        font->SetBackColor((long)theme.background);
        font->Release();
    }
    for (const CHARRANGE& match : s_searchMatches)
    {
        if (match.cpMax <= match.cpMin) continue;
        full->SetRange(match.cpMin, match.cpMax);
        ITextFont* f = nullptr;
        if (SUCCEEDED(full->GetFont(&f)) && f)
        {
            f->SetBackColor((long)kSearchMatchBackColor);
            f->Release();
        }
    }
}

void RefreshSearchHighlights()
{
    if (!g.hEdit || g.inHighlight) return;
    g.inHighlight = true;

    std::vector<CHARRANGE> searchMatches;
    s_searchQueryActive = CollectSearchMatches(searchMatches);
    s_searchMatches.swap(searchMatches);

    TomDoc td;
    if (td.Open(g.hEdit))
    {
        long count = 0;
        td.doc->Undo(tomSuspend, &count);
        long frozen = 0;
        td.doc->Freeze(&frozen);
        ApplySearchBackgrounds(td.full);
        td.doc->Unfreeze(&frozen);
        td.doc->Undo(tomResume, &count);
    }
    else
    {
        ApplyDefaultCharFormat(false);
    }

    g.inHighlight = false;
    if (!g.modified)
        SendMessageW(g.hEdit, EM_SETMODIFY, FALSE, 0);
    UpdateStatus();
    RefreshEditorView();
}

void HighlightNow()
{
    CancelHighlightTimer();
    if (!g.hEdit || g.inHighlight) return;

    g.inHighlight = true;
    const SyntaxTheme& theme = GetSyntaxTheme(DefaultSyntaxThemeIndex());
    std::vector<HighlightRun> runs;

    if (g.highlight && g.language > LANG_PLAIN)
    {
        std::wstring text = GetEditorPlainText(false);
        if (!text.empty())
            HighlightText(text, g.language, theme, runs);
    }

    std::vector<CHARRANGE> searchMatches;
    s_searchQueryActive = CollectSearchMatches(searchMatches);
    s_searchMatches.swap(searchMatches);

    TomDoc td;
    if (td.Open(g.hEdit))
    {
        long count = 0;
        td.doc->Undo(tomSuspend, &count);
        long frozen = 0;
        td.doc->Freeze(&frozen);

        ITextFont* font = nullptr;
        if (SUCCEEDED(td.full->GetFont(&font)) && font)
        {
            font->SetForeColor((long)theme.foreground);
            font->SetBold(tomFalse);
            font->SetItalic(tomFalse);
            font->Release();
        }

        for (const HighlightRun& run : runs)
        {
            if (run.length <= 0) continue;
            long start = run.start;
            long stop = run.start + run.length;
            td.full->SetRange(start, stop);
            ITextFont* f = nullptr;
            if (SUCCEEDED(td.full->GetFont(&f)) && f)
            {
                int style = run.style;
                if (style < 0 || style >= SYN_COUNT) style = SYN_DEFAULT;
                f->SetForeColor((long)theme.colors[style]);
                if (theme.boldMask & (1u << style)) f->SetBold(tomTrue);
                if (theme.italicMask & (1u << style)) f->SetItalic(tomTrue);
                f->Release();
            }
        }

        ApplySearchBackgrounds(td.full);

        td.doc->Unfreeze(&frozen);
        td.doc->Undo(tomResume, &count);
    }
    else
    {
        ApplyDefaultCharFormat(false);
    }

    g.inHighlight = false;
    // Formatting must never create a modified state on an unmodified document.
    // On a modified document RichEdit's own modify flag is already set, so it
    // is left untouched.
    if (!g.modified)
        SendMessageW(g.hEdit, EM_SETMODIFY, FALSE, 0);
    UpdateStatus();
    RefreshEditorView();
}

void InitEditorControl()
{
    InitPrintDefaults();
    InitBlockSelection();
    ApplyEditorFont();
    ApplyThemeToEditor();
    g.modified = false;
    g.language = LANG_PLAIN;
    UpdateTitle();
    UpdateStatus();
    HighlightNow();
}

void DestroyEditorResources()
{
    ShutdownBlockSelection();
    CancelHighlightTimer();
    if (g.hFont)
    {
        DeleteObject(g.hFont);
        g.hFont = nullptr;
    }
}

// ------------------------------------------------------------------ UI state

const wchar_t* EncodingDisplayName()
{
    switch (g.encoding)
    {
        case ENC_UTF8:      return g.bom ? L"UTF-8 BOM" : L"UTF-8";
        case ENC_UTF16LE:   return L"UTF-16 LE";
        case ENC_UTF16BE:   return L"UTF-16 BE";
        case ENC_ANSI:      return L"ANSI";
    }
    return L"UTF-8";
}

void UpdateTitle()
{
    if (!g.hMain) return;
    std::wstring name = L"Безымянный";
    if (!g.filePath.empty())
    {
        size_t pos = g.filePath.find_last_of(L"\\/");
        name = (pos == std::wstring::npos) ? g.filePath : g.filePath.substr(pos + 1);
    }
    std::wstring title;
    if (g.modified) title += L"*";
    title += name;
    title += L" - ";
    title += APP_TITLE;
    SetWindowTextW(g.hMain, title.c_str());
    if (g.hSync)
        SetWindowTextW(g.hSync, g.filePath.c_str());
}

void UpdateStatus()
{
    if (!g.hStatus || !g.hEdit) return;
    CHARRANGE cr = {};
    SendMessageW(g.hEdit, EM_EXGETSEL, 0, (LPARAM)&cr);
    int lineIndex = GetCaretLineIndex();
    int line = lineIndex + 1;
    int lineStart = (int)SendMessageW(g.hEdit, EM_LINEINDEX, (WPARAM)lineIndex, 0);
    int col = cr.cpMin - lineStart + 1;
    if (col < 1) col = 1;
    wchar_t buf[64];
    wsprintfW(buf, L"%d:%d", line, col);
    SendMessageW(g.hStatus, SB_SETTEXTW, 0, (LPARAM)buf);
    SendMessageW(g.hStatus, SB_SETTEXTW, 1, (LPARAM)(g.insertMode ? L"Вставка" : L"Замена"));
    SendMessageW(g.hStatus, SB_SETTEXTW, 2, (LPARAM)LanguageName(g.language));
    SendMessageW(g.hStatus, SB_SETTEXTW, 3, (LPARAM)EncodingDisplayName());

    wchar_t searchBuf[64] = L"";
    if (s_searchQueryActive)
    {
        int total = (int)s_searchMatches.size();
        int active = -1;
        if (total > 0)
        {
            if (cr.cpMin != cr.cpMax)
            {
                for (int i = 0; i < total; ++i)
                {
                    if (cr.cpMin == s_searchMatches[(size_t)i].cpMin &&
                        cr.cpMax == s_searchMatches[(size_t)i].cpMax)
                    {
                        active = i;
                        break;
                    }
                }
            }
            if (active < 0)
            {
                for (int i = 0; i < total; ++i)
                {
                    if (cr.cpMin >= s_searchMatches[(size_t)i].cpMin &&
                        cr.cpMin < s_searchMatches[(size_t)i].cpMax)
                    {
                        active = i;
                        break;
                    }
                }
            }
        }
        if (active >= 0)
            wsprintfW(searchBuf, L"%d из %d", active + 1, total);
        else
            wsprintfW(searchBuf, L"Найдено: %d", total);
    }
    SendMessageW(g.hStatus, SB_SETTEXTW, 4, (LPARAM)searchBuf);
    SendMessageW(g.hStatus, SB_SETTEXTW, 5, (LPARAM)(g.modified ? L"Изменён" : L""));
}

void SetDocumentModified(bool modified)
{
    g.modified = modified;
    if (g.hEdit)
        SendMessageW(g.hEdit, EM_SETMODIFY, modified ? TRUE : FALSE, 0);
    UpdateTitle();
    UpdateStatus();
    UpdateMenuChecks();
}

void OnEditorChanged()
{
    if (g.inHighlight || g.suppressChange) return;
    bool internalModified = SendMessageW(g.hEdit, EM_GETMODIFY, 0, 0) != 0;
    if (g.modified != internalModified)
    {
        g.modified = internalModified;
        UpdateTitle();
        UpdateMenuChecks();
    }
    UpdateStatus();
    UpdateEditorGutter();
    RefreshEditorView();
    ScheduleHighlight();
}

void OnEditorSelectionChanged()
{
    if (g.inHighlight || g.suppressChange) return;
    BlockSelectionClear();
    UpdateStatus();
    RefreshEditorView();
}

// ------------------------------------------------------------------ Settings

static DWORD ReadRegDword(HKEY key, const wchar_t* name, DWORD def)
{
    DWORD type = 0, value = 0, size = sizeof(value);
    if (RegQueryValueExW(key, name, nullptr, &type, (LPBYTE)&value, &size) == ERROR_SUCCESS &&
        type == REG_DWORD)
        return value;
    return def;
}

static int FindRecentFileIndex(const std::wstring& path)
{
    if (path.empty()) return -1;
    for (size_t i = 0; i < g.recent.size(); ++i)
    {
        if (_wcsicmp(g.recent[i].c_str(), path.c_str()) == 0)
            return (int)i;
    }
    return -1;
}

static void CaptureCurrentRecentState()
{
    if (!g.filePath.empty() && g.hEdit && IsWindow(g.hEdit))
    {
        int index = FindRecentFileIndex(g.filePath);
        if (index >= 0 && index < (int)g.recentPositions.size())
        {
            CHARRANGE cr = {};
            SendMessageW(g.hEdit, EM_EXGETSEL, 0, (LPARAM)&cr);
            long cp = cr.cpMin;
            if (cp < 0) cp = 0;
            int line = GetCaretLineIndex();
            long lineStart = (long)SendMessageW(g.hEdit, EM_LINEINDEX, (WPARAM)line, 0);
            if (lineStart < 0)
            {
                line = 0;
                lineStart = 0;
            }
            long column = cp - lineStart;
            if (column < 0) column = 0;

            POINT pt = {};
            SendMessageW(g.hEdit, EM_GETSCROLLPOS, 0, (LPARAM)&pt);
            RecentFilePosition& pos = g.recentPositions[(size_t)index];
            pos.line = line;
            pos.column = (int)column;
            pos.scrollX = pt.x;
            pos.scrollY = pt.y;
        }
    }
}

static void RestoreRecentPosition(const RecentFilePosition& pos)
{
    if (!g.hEdit || pos.line < 0) return;
    int lineCount = (int)SendMessageW(g.hEdit, EM_GETLINECOUNT, 0, 0);
    if (lineCount < 1) lineCount = 1;
    int line = pos.line;
    if (line >= lineCount) line = lineCount - 1;
    if (line < 0) line = 0;
    long lineStart = (long)SendMessageW(g.hEdit, EM_LINEINDEX, (WPARAM)line, 0);
    if (lineStart < 0) return;
    int lineLength = (int)SendMessageW(g.hEdit, EM_LINELENGTH, (WPARAM)lineStart, 0);
    if (lineLength < 0) lineLength = 0;
    int column = pos.column;
    if (column < 0) column = 0;
    if (column > lineLength) column = lineLength;
    CHARRANGE cr = { lineStart + column, lineStart + column };
    SendMessageW(g.hEdit, EM_EXSETSEL, 0, (LPARAM)&cr);
    POINT pt = { (LONG)pos.scrollX, (LONG)pos.scrollY };
    SendMessageW(g.hEdit, EM_SETSCROLLPOS, 0, (LPARAM)&pt);
}

void LoadSettings()
{
    // Defaults
    int dpi = GetScreenDpiY();
    ZeroMemory(&g.logFont, sizeof(g.logFont));
    lstrcpyW(g.logFont.lfFaceName, L"Consolas");
    g.logFont.lfHeight = -MulDiv(11, dpi, 72);
    g.logFont.lfWeight = FW_NORMAL;
    g.logFont.lfCharSet = DEFAULT_CHARSET;
    g.logFont.lfOutPrecision = OUT_DEFAULT_PRECIS;
    g.logFont.lfClipPrecision = CLIP_DEFAULT_PRECIS;
    g.logFont.lfQuality = CLEARTYPE_QUALITY;
    g.logFont.lfPitchAndFamily = FIXED_PITCH | FF_MODERN;

    g.highlight = true;
    g.wrap = false;
    g.keepSpace = false;
    g.openInNewWindow = true;
    g.monitor = 0;
    g.windowRect = {};
    g.hasWindowRect = false;
    g.windowMaximized = false;
    g.tabSize = 4;
    wcsncpy_s(g.delimiters, L" ;", _TRUNCATE);
    g.recent.clear();
    g.recentPositions.clear();

    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, SETTINGS_KEY, 0, KEY_READ, &key) != ERROR_SUCCESS)
        return;

    g.highlight = ReadRegDword(key, L"Highlight", g.highlight ? 1 : 0) != 0;
    g.wrap = ReadRegDword(key, L"Wrap", g.wrap ? 1 : 0) != 0;
    g.keepSpace = ReadRegDword(key, L"KeepSpace", g.keepSpace ? 1 : 0) != 0;
    g.openInNewWindow = ReadRegDword(key, L"OpenInNewWindow", g.openInNewWindow ? 1 : 0) != 0;
    g.monitor = (int)ReadRegDword(key, L"Monitor", (DWORD)g.monitor);
    if (g.monitor < 0 || g.monitor > 32) g.monitor = 0;
    g.windowMaximized = ReadRegDword(key, L"WindowMaximized", 0) != 0;
    g.hasWindowRect = false;
    DWORD type = 0, size = 0;
    size = 0;
    if (RegQueryValueExW(key, L"WindowRect", nullptr, &type, nullptr, &size) == ERROR_SUCCESS &&
        type == REG_BINARY && size == sizeof(RECT))
    {
        RECT rect = {};
        if (RegQueryValueExW(key, L"WindowRect", nullptr, &type, (LPBYTE)&rect, &size) == ERROR_SUCCESS &&
            size == sizeof(RECT))
        {
            g.windowRect = rect;
            g.hasWindowRect = true;
        }
    }
    g.tabSize = (int)ReadRegDword(key, L"TabSize", (DWORD)g.tabSize);
    if (g.tabSize < 1) g.tabSize = 1;
    if (g.tabSize > 64) g.tabSize = 64;

    if (RegQueryValueExW(key, L"Font", nullptr, &type, nullptr, &size) == ERROR_SUCCESS &&
        type == REG_BINARY && size == sizeof(LOGFONTW))
    {
        LOGFONTW lf = {};
        if (RegQueryValueExW(key, L"Font", nullptr, &type, (LPBYTE)&lf, &size) == ERROR_SUCCESS &&
            lf.lfFaceName[0] != 0)
        {
            g.logFont = lf;
        }
    }

    size = 0;
    if (RegQueryValueExW(key, L"Delimiters", nullptr, &type, nullptr, &size) == ERROR_SUCCESS &&
        type == REG_SZ && size >= sizeof(wchar_t))
    {
        std::vector<wchar_t> buf(size / sizeof(wchar_t) + 1, 0);
        if (RegQueryValueExW(key, L"Delimiters", nullptr, &type, (LPBYTE)buf.data(), &size) == ERROR_SUCCESS)
        {
            buf.back() = 0;
            wcsncpy_s(g.delimiters, buf.data(), _TRUNCATE);
        }
    }

    size = 0;
    if (RegQueryValueExW(key, L"Recent", nullptr, &type, nullptr, &size) == ERROR_SUCCESS &&
        type == REG_MULTI_SZ && size >= 2 * sizeof(wchar_t))
    {
        std::vector<wchar_t> buf(size / sizeof(wchar_t) + 2, 0);
        if (RegQueryValueExW(key, L"Recent", nullptr, &type, (LPBYTE)buf.data(), &size) == ERROR_SUCCESS)
        {
            size_t pos = 0;
            size_t total = size / sizeof(wchar_t);
            while (pos < total && buf[pos] != 0 && g.recent.size() < RECENTFILES)
            {
                std::wstring one(&buf[pos]);
                if (!one.empty()) g.recent.push_back(one);
                pos += one.size() + 1;
            }
        }
    }

    g.recentPositions.assign(g.recent.size(), RecentFilePosition());
    size = 0;
    if (RegQueryValueExW(key, L"RecentPositions", nullptr, &type, nullptr, &size) == ERROR_SUCCESS &&
        type == REG_BINARY && size == g.recent.size() * sizeof(RecentFilePosition))
    {
        std::vector<RecentFilePosition> loaded(g.recent.size());
        if (RegQueryValueExW(key, L"RecentPositions", nullptr, &type,
                             (LPBYTE)loaded.data(), &size) == ERROR_SUCCESS &&
            size == loaded.size() * sizeof(RecentFilePosition))
        {
            for (size_t i = 0; i < loaded.size(); ++i)
            {
                if (loaded[i].line >= 0 && loaded[i].column >= 0)
                    g.recentPositions[i] = loaded[i];
            }
        }
    }
    RegCloseKey(key);
}

void SaveSettings()
{
    CaptureCurrentRecentState();
    if (g.hMain && IsWindow(g.hMain))
    {
        g.windowMaximized = IsZoomed(g.hMain) != FALSE;
        RECT rect = {};
        if (IsIconic(g.hMain) || g.windowMaximized)
        {
            WINDOWPLACEMENT wp = {};
            wp.length = sizeof(wp);
            if (GetWindowPlacement(g.hMain, &wp))
                rect = wp.rcNormalPosition;
            else
                GetWindowRect(g.hMain, &rect);
        }
        else
        {
            GetWindowRect(g.hMain, &rect);
        }
        if (rect.right > rect.left && rect.bottom > rect.top)
        {
            g.windowRect = rect;
            g.hasWindowRect = true;
        }
    }
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, SETTINGS_KEY, 0, nullptr, REG_OPTION_NON_VOLATILE,
                        KEY_WRITE, nullptr, &key, nullptr) != ERROR_SUCCESS)
        return;

    auto setDword = [&](const wchar_t* name, DWORD value)
    {
        RegSetValueExW(key, name, 0, REG_DWORD, (const BYTE*)&value, sizeof(value));
    };

    RegDeleteValueW(key, L"Theme");
    setDword(L"Highlight", g.highlight ? 1 : 0);
    setDword(L"Wrap", g.wrap ? 1 : 0);
    setDword(L"KeepSpace", g.keepSpace ? 1 : 0);
    setDword(L"OpenInNewWindow", g.openInNewWindow ? 1 : 0);
    setDword(L"Monitor", (DWORD)g.monitor);
    setDword(L"WindowMaximized", g.windowMaximized ? 1 : 0);
    if (g.hasWindowRect)
    {
        RegSetValueExW(key, L"WindowRect", 0, REG_BINARY,
                       (const BYTE*)&g.windowRect, sizeof(g.windowRect));
    }
    else
    {
        RegDeleteValueW(key, L"WindowRect");
    }
    setDword(L"TabSize", (DWORD)g.tabSize);
    RegSetValueExW(key, L"Font", 0, REG_BINARY, (const BYTE*)&g.logFont, sizeof(g.logFont));
    RegSetValueExW(key, L"Delimiters", 0, REG_SZ, (const BYTE*)g.delimiters,
                   (DWORD)((wcslen(g.delimiters) + 1) * sizeof(wchar_t)));

    std::vector<wchar_t> multi;
    for (const std::wstring& s : g.recent)
    {
        if (s.empty()) continue;
        multi.insert(multi.end(), s.begin(), s.end());
        multi.push_back(0);
    }
    multi.push_back(0);
    multi.push_back(0);
    RegSetValueExW(key, L"Recent", 0, REG_MULTI_SZ, (const BYTE*)multi.data(),
                   (DWORD)(multi.size() * sizeof(wchar_t)));

    g.recentPositions.resize(g.recent.size(), RecentFilePosition());
    if (!g.recentPositions.empty())
    {
        RegSetValueExW(key, L"RecentPositions", 0, REG_BINARY,
                       (const BYTE*)g.recentPositions.data(),
                       (DWORD)(g.recentPositions.size() * sizeof(RecentFilePosition)));
    }
    else
    {
        RegDeleteValueW(key, L"RecentPositions");
    }

    RegCloseKey(key);
}

// ------------------------------------------------------------------ File I/O

static std::wstring MakeFullPath(const std::wstring& path)
{
    DWORD needed = GetFullPathNameW(path.c_str(), 0, nullptr, nullptr);
    if (needed == 0) return path;
    std::wstring buf(needed, L'\0');
    DWORD written = GetFullPathNameW(path.c_str(), needed, buf.data(), nullptr);
    if (written == 0 || written >= needed) return path;
    buf.resize(written);
    return buf;
}

static void AddRecentFile(const std::wstring& path)
{
    if (path.empty()) return;
    g.recentPositions.resize(g.recent.size(), RecentFilePosition());
    RecentFilePosition pos;
    for (size_t i = 0; i < g.recent.size(); ++i)
    {
        if (_wcsicmp(g.recent[i].c_str(), path.c_str()) == 0)
        {
            if (i < g.recentPositions.size())
                pos = g.recentPositions[i];
            g.recent.erase(g.recent.begin() + i);
            if (i < g.recentPositions.size())
                g.recentPositions.erase(g.recentPositions.begin() + i);
            break;
        }
    }
    g.recent.insert(g.recent.begin(), path);
    g.recentPositions.insert(g.recentPositions.begin(), pos);
    if (g.recent.size() > RECENTFILES)
        g.recent.resize(RECENTFILES);
    g.recentPositions.resize(g.recent.size(), RecentFilePosition());
    RebuildRecentMenu();
    SaveSettings();
}

static bool ReadAllBytes(const std::wstring& path, std::vector<unsigned char>& data)
{
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return false;
    LARGE_INTEGER li = {};
    if (!GetFileSizeEx(h, &li) || li.QuadPart < 0 || li.QuadPart > 0x7FFFFFFF)
    {
        CloseHandle(h);
        return false;
    }
    size_t size = (size_t)li.QuadPart;
    data.resize(size);
    size_t done = 0;
    while (done < size)
    {
        DWORD chunk = (DWORD)((size - done) > 0x100000 ? 0x100000 : (size - done));
        DWORD got = 0;
        if (!ReadFile(h, data.data() + done, chunk, &got, nullptr) || got == 0)
        {
            CloseHandle(h);
            return false;
        }
        done += got;
    }
    CloseHandle(h);
    return true;
}

static bool DecodeUtf8(const std::vector<unsigned char>& data, size_t offset, bool strict, std::wstring& out)
{
    out.clear();
    if (offset >= data.size()) return true;
    size_t len = data.size() - offset;
    if (len > 0x7FFFFFFF) return false;
    int count = (int)len;
    DWORD flags = strict ? MB_ERR_INVALID_CHARS : 0;
    int needed = MultiByteToWideChar(CP_UTF8, flags, (const char*)data.data() + offset, count, nullptr, 0);
    if (needed <= 0) return false;
    out.resize(needed);
    if (MultiByteToWideChar(CP_UTF8, flags, (const char*)data.data() + offset, count, out.data(), needed) <= 0)
    {
        out.clear();
        return false;
    }
    return true;
}

static bool DecodeUtf16(const std::vector<unsigned char>& data, size_t offset, bool bigEndian, std::wstring& out)
{
    out.clear();
    if (offset >= data.size()) return true;
    size_t len = data.size() - offset;
    size_t count = len / 2;
    out.resize(count);
    for (size_t i = 0; i < count; ++i)
    {
        unsigned char b0 = data[offset + i * 2];
        unsigned char b1 = data[offset + i * 2 + 1];
        unsigned short v = bigEndian ? (unsigned short)((b0 << 8) | b1)
                                     : (unsigned short)((b1 << 8) | b0);
        out[i] = (wchar_t)v;
    }
    return true;
}

static UINT GetLegacyAnsiCodePage()
{
    UINT acp = GetACP();
    if (acp != CP_UTF8) return acp;
    // Windows can be switched to UTF-8 as its ANSI code page.  Legacy
    // single-byte files still use the regional ANSI code page, so choose
    // Windows-1251 for Russian/CIS locales and Windows-1252 otherwise.
    LANGID lang = GetSystemDefaultLangID();
    switch (PRIMARYLANGID(lang))
    {
        case 0x19: // Russian
        case 0x22: // Ukrainian
        case 0x23: // Belarusian
        case 0x3F: // Kazakh
        case 0x43: // Uzbek
        case 0x2C: // Azerbaijani
        case 0x2B: // Armenian
        case 0x37: // Georgian
        case 0x40: // Kyrgyz
        case 0x28: // Tajik
        case 0x42: // Turkmen
        case 0x2F: // Macedonian
        case 0x02: // Bulgarian
        case 0x1A: // Serbian
            return 1251;
        default:
            return 1252;
    }
}

static void DecodeAnsi(const std::vector<unsigned char>& data, size_t offset, std::wstring& out)
{
    out.clear();
    if (offset >= data.size()) return;
    size_t len = data.size() - offset;
    if (len > 0x7FFFFFFF) return;
    UINT cp = GetLegacyAnsiCodePage();
    int needed = MultiByteToWideChar(cp, 0, (const char*)data.data() + offset, (int)len, nullptr, 0);
    if (needed <= 0) return;
    out.resize(needed);
    MultiByteToWideChar(cp, 0, (const char*)data.data() + offset, (int)len, out.data(), needed);
}

struct DecodedText
{
    std::wstring text;
    TextEncoding encoding = ENC_UTF8;
    bool bom = false;
};

static bool LooksLikeBinary(const std::vector<unsigned char>& data, int forcedMode)
{
    if (data.empty()) return false;

    // UTF-16 text contains zero bytes, but it is still text.
    if (data.size() >= 2 &&
        ((data[0] == 0xFF && data[1] == 0xFE) ||
         (data[0] == 0xFE && data[1] == 0xFF)))
        return false;
    if (forcedMode == ENC_UTF16LE || forcedMode == ENC_UTF16BE)
        return false;

    size_t sample = data.size() < 65536 ? data.size() : 65536;
    size_t control = 0;
    for (size_t i = 0; i < sample; ++i)
    {
        unsigned char b = data[i];
        if (b == 0) return true;
        if ((b < 0x20 && b != '\t' && b != '\n' && b != '\r' &&
             b != '\v' && b != '\f' && b != 0x1B) || b == 0x7F)
            ++control;
    }
    return control * 100 > sample * 5;
}

static DecodedText DecodeBuffer(const std::vector<unsigned char>& data, int forcedMode)
{
    DecodedText d;
    size_t size = data.size();

    if (LooksLikeBinary(data, forcedMode))
    {
        // RichEdit lays out mixed-script text (for example random CP1251 bytes
        // in an executable) extremely slowly. Render binary data as ASCII:
        // printable bytes are kept so embedded strings remain readable, every
        // other byte becomes a dot. Line breaks and tabs are preserved.
        d.text.resize(size);
        for (size_t i = 0; i < size; ++i)
        {
            unsigned char b = data[i];
            if (b == '\t' || b == '\n' || b == '\r')
                d.text[i] = (wchar_t)b;
            else if (b >= 0x20 && b <= 0x7E)
                d.text[i] = (wchar_t)b;
            else
                d.text[i] = L'.';
        }
        d.encoding = (forcedMode == ENC_UTF8) ? ENC_UTF8 : ENC_ANSI;
        d.bom = false;
        return d;
    }

    auto has = [&](size_t off, unsigned char a, unsigned char b) -> bool
    {
        return off + 1 < size && data[off] == a && data[off + 1] == b;
    };

    if (forcedMode < 0)
    {
        if (size >= 3 && data[0] == 0xEF && data[1] == 0xBB && data[2] == 0xBF)
        {
            d.bom = true;
            DecodeUtf8(data, 3, false, d.text);
            d.encoding = ENC_UTF8;
        }
        else if (has(0, 0xFF, 0xFE))
        {
            d.bom = true;
            DecodeUtf16(data, 2, false, d.text);
            d.encoding = ENC_UTF16LE;
        }
        else if (has(0, 0xFE, 0xFF))
        {
            d.bom = true;
            DecodeUtf16(data, 2, true, d.text);
            d.encoding = ENC_UTF16BE;
        }
        else if (DecodeUtf8(data, 0, true, d.text))
        {
            d.encoding = ENC_UTF8;
            d.bom = false;
        }
        else
        {
            DecodeAnsi(data, 0, d.text);
            d.encoding = ENC_ANSI;
            d.bom = false;
        }
    }
    else if (forcedMode == ENC_UTF8)
    {
        d.encoding = ENC_UTF8;
        if (size >= 3 && data[0] == 0xEF && data[1] == 0xBB && data[2] == 0xBF)
        {
            d.bom = true;
            DecodeUtf8(data, 3, false, d.text);
        }
        else
        {
            d.bom = false;
            DecodeUtf8(data, 0, false, d.text);
        }
    }
    else if (forcedMode == ENC_UTF16LE)
    {
        d.encoding = ENC_UTF16LE;
        if (has(0, 0xFF, 0xFE))
        {
            d.bom = true;
            DecodeUtf16(data, 2, false, d.text);
        }
        else
        {
            d.bom = false;
            DecodeUtf16(data, 0, false, d.text);
        }
    }
    else if (forcedMode == ENC_UTF16BE)
    {
        d.encoding = ENC_UTF16BE;
        if (has(0, 0xFE, 0xFF))
        {
            d.bom = true;
            DecodeUtf16(data, 2, true, d.text);
        }
        else
        {
            d.bom = false;
            DecodeUtf16(data, 0, true, d.text);
        }
    }
    else
    {
        d.encoding = ENC_ANSI;
        d.bom = false;
        DecodeAnsi(data, 0, d.text);
    }
    return d;
}

static bool NormalizeNewlines(const std::wstring& in, std::wstring& out, bool& unixNewline)
{
    out.clear();
    out.reserve(in.size());
    bool sawCRLF = false, sawCR = false, sawLF = false;
    for (size_t i = 0; i < in.size(); ++i)
    {
        wchar_t c = in[i];
        if (c == L'\r')
        {
            if (i + 1 < in.size() && in[i + 1] == L'\n')
            {
                sawCRLF = true;
                ++i;
            }
            else sawCR = true;
            out.push_back(L'\r');
        }
        else if (c == L'\n')
        {
            sawLF = true;
            out.push_back(L'\r');
        }
        else if (c == L'\0')
        {
            out.push_back(L' ');
        }
        else
        {
            out.push_back(c);
        }
    }
    unixNewline = sawLF && !sawCRLF && !sawCR;
    return true;
}

static bool ConfirmDiscardChanges()
{
    if (!g.modified) return true;
    int choice = MessageBoxW(g.hMain, L"Документ был изменён. Сохранить изменения?",
                             APP_TITLE, MB_YESNOCANCEL | MB_ICONWARNING);
    if (choice == IDCANCEL) return false;
    if (choice == IDYES) return FileSave();
    return true;
}

void FileOpenPath(const std::wstring& path, int forcedMode, bool /*mustExist*/)
{
    if (path.empty()) return;
    CaptureCurrentRecentState();
    if (!ConfirmDiscardChanges()) return;

    std::vector<unsigned char> bytes;
    if (!ReadAllBytes(path, bytes))
    {
        ShowError(L"Не удалось открыть файл.");
        return;
    }

    DecodedText decoded = DecodeBuffer(bytes, forcedMode);
    std::wstring normalized;
    bool unix = false;
    NormalizeNewlines(decoded.text, normalized, unix);

    std::wstring full = MakeFullPath(path);
    RecentFilePosition savedPos;
    bool hasSavedPos = false;
    int recentIndex = FindRecentFileIndex(full);
    if (recentIndex >= 0 && recentIndex < (int)g.recentPositions.size() &&
        g.recentPositions[(size_t)recentIndex].line >= 0)
    {
        savedPos = g.recentPositions[(size_t)recentIndex];
        hasSavedPos = true;
    }

    g.filePath = full;
    g.encoding = decoded.encoding;
    g.bom = decoded.bom;
    g.unixNewline = unix;
    g.languageOverride = -1;
    g.language = DetectLanguage(full.c_str(), normalized);

    SetEditorText(normalized);
    g.modified = false;

    ApplyThemeToEditor();
    HighlightNow();
    g.modified = false;
    SendMessageW(g.hEdit, EM_SETMODIFY, FALSE, 0);
    UpdateTitle();
    UpdateStatus();
    UpdateMenuChecks();
    SetFocus(g.hEdit);
    if (hasSavedPos)
        RestoreRecentPosition(savedPos);
    AddRecentFile(full);
    UpdateStatus();
}

void OpenStartupFile(const std::wstring& path)
{
    if (!path.empty()) FileOpenPath(path, -1, true);
}

void FileNew()
{
    if (!ConfirmDiscardChanges()) return;
    CaptureCurrentRecentState();
    SaveSettings();
    g.filePath.clear();
    g.encoding = ENC_UTF8;
    g.bom = false;
    g.unixNewline = false;
    g.languageOverride = -1;
    g.language = LANG_PLAIN;
    SetEditorText(L"");
    ApplyThemeToEditor();
    HighlightNow();
    g.modified = false;
    SendMessageW(g.hEdit, EM_SETMODIFY, FALSE, 0);
    UpdateTitle();
    UpdateStatus();
    UpdateMenuChecks();
    SetFocus(g.hEdit);
}

void FileNewWindow()
{
    wchar_t exe[MAX_PATH * 4] = {};
    if (!GetModuleFileNameW(nullptr, exe, (DWORD)(sizeof(exe) / sizeof(exe[0]))))
        return;
    std::wstring cmd = L"\"";
    cmd += exe;
    cmd += L"\"";
    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi = {};
    if (CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi))
    {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
    else
    {
        ShowError(L"Не удалось запустить новое окно.");
    }
}

static bool PromptOpenPath(std::wstring& outPath)
{
    wchar_t buf[32768] = {};
    if (!g.filePath.empty())
        lstrcpynW(buf, g.filePath.c_str(), 32768);
    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g.hMain;
    ofn.lpstrFilter = L"Текстовые и исходные файлы\0*.txt;*.c;*.h;*.cpp;*.hpp;*.cs;*.java;*.kt;*.py;*.js;*.ts;*.php;*.go;*.rs;*.swift;*.html;*.css;*.json;*.xml;*.md;*.sql;*.sh;*.ps1;*.bat\0Все файлы (*.*)\0*.*\0\0";
    ofn.lpstrFile = buf;
    ofn.nMaxFile = 32768;
    ofn.lpstrTitle = L"Открыть файл";
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_EXPLORER | OFN_HIDEREADONLY;
    if (!GetOpenFileNameW(&ofn)) return false;
    outPath = buf;
    return true;
}

void FileOpen()
{
    std::wstring path;
    if (!PromptOpenPath(path)) return;
    FileOpenPath(path, -1, true);
}

void FileOpenAs(int forcedMode)
{
    std::wstring path = g.filePath;
    if (path.empty())
    {
        if (!PromptOpenPath(path)) return;
    }
    FileOpenPath(path, forcedMode, true);
}

void FileReopen()
{
    if (g.filePath.empty())
    {
        FileOpen();
        return;
    }
    FileOpenPath(g.filePath, -1, true);
}

static bool WriteBytesToFile(const std::wstring& path, const std::vector<unsigned char>& bytes)
{
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return false;
    size_t done = 0;
    bool ok = true;
    while (done < bytes.size())
    {
        DWORD chunk = (DWORD)((bytes.size() - done) > 0x100000 ? 0x100000 : (bytes.size() - done));
        DWORD wrote = 0;
        if (!WriteFile(h, bytes.data() + done, chunk, &wrote, nullptr) || wrote == 0)
        {
            ok = false;
            break;
        }
        done += wrote;
    }
    CloseHandle(h);
    return ok;
}

static bool SaveFileToPath(const std::wstring& path, TextEncoding encoding, bool bom, bool unixNewline)
{
    std::wstring raw = GetEditorPlainText(true);
    std::wstring text;
    text.reserve(raw.size() + raw.size() / 16);
    for (wchar_t c : raw)
    {
        if (c == L'\r')
        {
            if (unixNewline) text.push_back(L'\n');
            else { text.push_back(L'\r'); text.push_back(L'\n'); }
        }
        else if (c == L'\n')
        {
            if (unixNewline) text.push_back(L'\n');
            else { text.push_back(L'\r'); text.push_back(L'\n'); }
        }
        else
        {
            text.push_back(c);
        }
    }

    std::vector<unsigned char> bytes;
    if (encoding == ENC_UTF8)
    {
        if (bom)
        {
            bytes.push_back(0xEF);
            bytes.push_back(0xBB);
            bytes.push_back(0xBF);
        }
        if (!text.empty())
        {
            int needed = WideCharToMultiByte(CP_UTF8, 0, text.data(), (int)text.size(), nullptr, 0, nullptr, nullptr);
            if (needed > 0)
            {
                size_t old = bytes.size();
                bytes.resize(old + needed);
                WideCharToMultiByte(CP_UTF8, 0, text.data(), (int)text.size(),
                                    (char*)bytes.data() + old, needed, nullptr, nullptr);
            }
        }
    }
    else if (encoding == ENC_UTF16LE || encoding == ENC_UTF16BE)
    {
        bool be = (encoding == ENC_UTF16BE);
        bytes.push_back(be ? 0xFE : 0xFF);
        bytes.push_back(be ? 0xFF : 0xFE);
        for (wchar_t c : text)
        {
            unsigned short v = (unsigned short)c;
            if (be)
            {
                bytes.push_back((unsigned char)(v >> 8));
                bytes.push_back((unsigned char)(v & 0xFF));
            }
            else
            {
                bytes.push_back((unsigned char)(v & 0xFF));
                bytes.push_back((unsigned char)(v >> 8));
            }
        }
    }
    else // ANSI
    {
        if (!text.empty())
        {
            UINT cp = GetLegacyAnsiCodePage();
            int needed = WideCharToMultiByte(cp, 0, text.data(), (int)text.size(), nullptr, 0, nullptr, nullptr);
            if (needed > 0)
            {
                bytes.resize(needed);
                WideCharToMultiByte(cp, 0, text.data(), (int)text.size(),
                                    (char*)bytes.data(), needed, nullptr, nullptr);
            }
        }
    }

    if (!WriteBytesToFile(path, bytes))
    {
        ShowError(L"Не удалось сохранить файл.");
        return false;
    }

    g.modified = false;
    SendMessageW(g.hEdit, EM_SETMODIFY, FALSE, 0);
    UpdateTitle();
    UpdateStatus();
    UpdateMenuChecks();
    return true;
}

bool FileSave()
{
    if (g.filePath.empty())
        return FileSaveAs();
    return SaveFileToPath(g.filePath, g.encoding, g.bom, g.unixNewline);
}

bool FileSaveAs()
{
    wchar_t buf[32768] = {};
    if (!g.filePath.empty())
        lstrcpynW(buf, g.filePath.c_str(), 32768);
    else
        lstrcpynW(buf, L"Безымянный.txt", 32768);
    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g.hMain;
    ofn.lpstrFilter = L"Все файлы (*.*)\0*.*\0Текстовые файлы (*.txt)\0*.txt\0\0";
    ofn.lpstrFile = buf;
    ofn.nMaxFile = 32768;
    ofn.lpstrTitle = L"Сохранить как";
    ofn.lpstrDefExt = L"txt";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_EXPLORER | OFN_HIDEREADONLY;
    if (!GetSaveFileNameW(&ofn)) return false;

    std::wstring path = MakeFullPath(buf);
    g.filePath = path;
    if (!SaveFileToPath(path, g.encoding, g.bom, g.unixNewline))
        return false;
    AddRecentFile(path);

    if (g.languageOverride < 0)
    {
        g.language = DetectLanguage(path.c_str(), GetEditorPlainText(false));
        UpdateStatus();
        UpdateMenuChecks();
        HighlightNow();
    }
    return true;
}

void FileSaveInEncoding(TextEncoding encoding, bool bom)
{
    g.encoding = encoding;
    g.bom = bom;
    if (g.filePath.empty())
    {
        if (FileSaveAs())
        {
            UpdateStatus();
            UpdateMenuChecks();
        }
    }
    else
    {
        if (SaveFileToPath(g.filePath, g.encoding, g.bom, g.unixNewline))
            AddRecentFile(g.filePath);
        UpdateStatus();
        UpdateMenuChecks();
    }
}

void FileExit()
{
    if (!ConfirmDiscardChanges()) return;
    DestroyWindow(g.hMain);
}
