#include "editor.h"
#include <richedit.h>
#include <shellapi.h>
#include <cwchar>
#include <string>
#include <vector>

static std::wstring g_query;
static std::wstring g_replacement;
static DWORD g_searchFlags = FR_DOWN;
static bool g_useEscape = false;
static bool g_replaceInSel = false;

static wchar_t HexValue(wchar_t c)
{
    if (c >= L'0' && c <= L'9') return (wchar_t)(c - L'0');
    if (c >= L'a' && c <= L'f') return (wchar_t)(c - L'a' + 10);
    if (c >= L'A' && c <= L'F') return (wchar_t)(c - L'A' + 10);
    return (wchar_t)0xFF;
}

static bool TranslateEscapes(const std::wstring& in, std::wstring& out)
{
    out.clear();
    for (size_t i = 0; i < in.size(); ++i)
    {
        wchar_t c = in[i];
        if (c != L'\\')
        {
            out.push_back(c);
            continue;
        }
        ++i;
        if (i >= in.size()) return false;
        wchar_t e = in[i];
        if (e == L'\\') out.push_back(L'\\');
        else if (e == L'n') out.push_back(L'\r');
        else if (e == L't') out.push_back(L'\t');
        else
        {
            wchar_t h1 = HexValue(e);
            if (h1 == 0xFF || i + 1 >= in.size()) return false;
            wchar_t h2 = HexValue(in[i + 1]);
            if (h2 == 0xFF) return false;
            out.push_back((wchar_t)((h1 << 4) | h2));
            ++i;
        }
    }
    return true;
}

static bool GetSearchPattern(std::wstring& pattern)
{
    if (g_useEscape) return TranslateEscapes(g_query, pattern);
    pattern = g_query;
    return true;
}

static std::wstring GetReplacementText()
{
    std::wstring result;
    if (g_useEscape)
    {
        if (!TranslateEscapes(g_replacement, result))
            result = g_replacement;
    }
    else
    {
        result = g_replacement;
    }
    return result;
}

// ------------------------------------------------------------------ Edit ops

void EditUndo()
{
    BlockSelectionClear();
    SendMessageW(g.hEdit, EM_UNDO, 0, 0);
    OnEditorChanged();
    UpdateStatus();
}

void EditRedo()
{
    BlockSelectionClear();
    SendMessageW(g.hEdit, EM_REDO, 0, 0);
    OnEditorChanged();
    UpdateStatus();
}

void EditCut()
{
    if (BlockSelectionCut()) return;
    SendMessageW(g.hEdit, WM_CUT, 0, 0);
}

void EditCopy()
{
    if (BlockSelectionCopy()) return;
    SendMessageW(g.hEdit, WM_COPY, 0, 0);
}

void EditPaste()
{
    if (BlockSelectionPaste()) return;
    BlockSelectionClear();
    SendMessageW(g.hEdit, WM_PASTE, 0, 0);
}

void EditClear()
{
    if (BlockSelectionDelete()) return;
    SendMessageW(g.hEdit, EM_REPLACESEL, TRUE, (LPARAM)L"");
}

void EditInsertChar()
{
    ShellExecuteW(g.hMain, L"open", L"charmap.exe", nullptr, nullptr, SW_SHOWDEFAULT);
}

void EditSelectAll()
{
    BlockSelectionClear();
    CHARRANGE cr = { 0, -1 };
    SendMessageW(g.hEdit, EM_EXSETSEL, 0, (LPARAM)&cr);
}

void EditToggleWrap()
{
    g.wrap = !g.wrap;
    SendMessageW(g.hEdit, EM_SETTARGETDEVICE, (WPARAM)nullptr, g.wrap ? 0 : 1);
    UpdateEditorGutter();
    RefreshEditorView();
    UpdateMenuChecks();
}

void EditToggleKeepSpace()
{
    g.keepSpace = !g.keepSpace;
    UpdateMenuChecks();
}

void DeleteCurrentLine()
{
    CHARRANGE sel = {};
    SendMessageW(g.hEdit, EM_EXGETSEL, 0, (LPARAM)&sel);
    int line = (int)SendMessageW(g.hEdit, EM_EXLINEFROMCHAR, 0, sel.cpMin);
    long start = (long)SendMessageW(g.hEdit, EM_LINEINDEX, line, 0);
    if (start < 0) return;
    int len = (int)SendMessageW(g.hEdit, EM_LINELENGTH, start, 0);
    long end = start + len;
    if (end < start) end = start;
    // Include the paragraph mark when present
    CHARRANGE del = { start, end + 1 };
    SendMessageW(g.hEdit, EM_EXSETSEL, 0, (LPARAM)&del);
    SendMessageW(g.hEdit, EM_REPLACESEL, TRUE, (LPARAM)L"");
    UpdateStatus();
}

void IndentSelection(bool add)
{
    CHARRANGE sel = {};
    SendMessageW(g.hEdit, EM_EXGETSEL, 0, (LPARAM)&sel);
    int lineCount = (int)SendMessageW(g.hEdit, EM_GETLINECOUNT, 0, 0);
    if (lineCount < 1) lineCount = 1;

    bool hasSelection = sel.cpMin != sel.cpMax;
    if (!hasSelection && add)
    {
        SendMessageW(g.hEdit, EM_REPLACESEL, TRUE, (LPARAM)L"\t");
        return;
    }

    int firstLine = (int)SendMessageW(g.hEdit, EM_EXLINEFROMCHAR, 0, sel.cpMin);
    int lastLine = (int)SendMessageW(g.hEdit, EM_EXLINEFROMCHAR, 0, sel.cpMax);
    if (hasSelection && sel.cpMax > sel.cpMin)
    {
        // If the selection ends exactly at the start of a line, do not touch that line.
        if (sel.cpMax == SendMessageW(g.hEdit, EM_LINEINDEX, lastLine, 0) && lastLine > firstLine)
            --lastLine;
    }
    if (!hasSelection) lastLine = firstLine;

    g.suppressChange = true;
    for (int line = lastLine; line >= firstLine; --line)
    {
        long start = (long)SendMessageW(g.hEdit, EM_LINEINDEX, line, 0);
        if (start < 0) continue;
        if (add)
        {
            CHARRANGE ins = { start, start };
            SendMessageW(g.hEdit, EM_EXSETSEL, 0, (LPARAM)&ins);
            SendMessageW(g.hEdit, EM_REPLACESEL, TRUE, (LPARAM)L"\t");
        }
        else
        {
            int len = (int)SendMessageW(g.hEdit, EM_LINELENGTH, start, 0);
            if (len <= 0) continue;
            wchar_t buf[64] = {};
            int take = len;
            if (take > (int)(sizeof(buf) / sizeof(buf[0]) - 1)) take = (int)(sizeof(buf) / sizeof(buf[0]) - 1);
            TEXTRANGEW tr = {};
            tr.chrg.cpMin = start;
            tr.chrg.cpMax = start + take;
            tr.lpstrText = buf;
            SendMessageW(g.hEdit, EM_GETTEXTRANGE, 0, (LPARAM)&tr);
            int remove = 0;
            if (buf[0] == L'\t')
            {
                remove = 1;
            }
            else
            {
                int maxSpaces = g.tabSize > 0 ? g.tabSize : 4;
                while (remove < take && remove < maxSpaces && buf[remove] == L' ')
                    ++remove;
            }
            if (remove > 0)
            {
                CHARRANGE del = { start, start + remove };
                SendMessageW(g.hEdit, EM_EXSETSEL, 0, (LPARAM)&del);
                SendMessageW(g.hEdit, EM_REPLACESEL, TRUE, (LPARAM)L"");
            }
        }
    }
    g.suppressChange = false;
    SetDocumentModified(true);
    UpdateStatus();
    ScheduleHighlight();
}

void InsertNewlineWithIndent()
{
    CHARRANGE sel = {};
    SendMessageW(g.hEdit, EM_EXGETSEL, 0, (LPARAM)&sel);
    int line = (int)SendMessageW(g.hEdit, EM_EXLINEFROMCHAR, 0, sel.cpMin);
    long start = (long)SendMessageW(g.hEdit, EM_LINEINDEX, line, 0);
    if (start < 0) start = 0;
    long prefixLen = sel.cpMin - start;
    if (prefixLen < 0) prefixLen = 0;
    if (prefixLen > 512) prefixLen = 512;
    std::wstring lineBuf((size_t)prefixLen, L'\0');
    if (prefixLen > 0)
    {
        TEXTRANGEW tr = {};
        tr.chrg.cpMin = start;
        tr.chrg.cpMax = start + prefixLen;
        tr.lpstrText = lineBuf.data();
        SendMessageW(g.hEdit, EM_GETTEXTRANGE, 0, (LPARAM)&tr);
    }
    size_t indentLen = 0;
    while (indentLen < lineBuf.size() && (lineBuf[indentLen] == L' ' || lineBuf[indentLen] == L'\t'))
        ++indentLen;
    std::wstring insert = L"\r";
    insert.append(lineBuf.data(), indentLen);
    SendMessageW(g.hEdit, EM_REPLACESEL, TRUE, (LPARAM)insert.c_str());
}

void ShowEditorContextMenu(POINT pt)
{
    HMENU hMenu = LoadMenuW(g.hInstance, MAKEINTRESOURCEW(IDM_POPUP));
    if (!hMenu) return;
    HMENU hPopup = GetSubMenu(hMenu, 0);
    CHARRANGE cr = {};
    SendMessageW(g.hEdit, EM_EXGETSEL, 0, (LPARAM)&cr);
    bool hasSel = cr.cpMin != cr.cpMax || BlockSelectionActive();
    EnableMenuItem(hPopup, IDM_EDIT_CUT, MF_BYCOMMAND | (hasSel ? MF_ENABLED : MF_GRAYED));
    EnableMenuItem(hPopup, IDM_EDIT_COPY, MF_BYCOMMAND | (hasSel ? MF_ENABLED : MF_GRAYED));
    EnableMenuItem(hPopup, IDM_EDIT_CLEAR, MF_BYCOMMAND | (hasSel ? MF_ENABLED : MF_GRAYED));
    EnableMenuItem(hPopup, IDM_EDIT_UNDO, MF_BYCOMMAND | (SendMessageW(g.hEdit, EM_CANUNDO, 0, 0) ? MF_ENABLED : MF_GRAYED));
    EnableMenuItem(hPopup, IDM_EDIT_REDO, MF_BYCOMMAND | (SendMessageW(g.hEdit, EM_CANREDO, 0, 0) ? MF_ENABLED : MF_GRAYED));
    EnableMenuItem(hPopup, IDM_EDIT_PASTE, MF_BYCOMMAND | (SendMessageW(g.hEdit, EM_CANPASTE, 0, 0) ? MF_ENABLED : MF_GRAYED));
    TrackPopupMenu(hPopup, TPM_LEFTALIGN | TPM_LEFTBUTTON | TPM_RIGHTBUTTON,
                   pt.x, pt.y, 0, g.hMain, nullptr);
    DestroyMenu(hMenu);
}

void OnEditorMessage(UINT msg, WPARAM wParam, LPARAM lParam, LRESULT& result)
{
    (void)msg;
    result = 0;
    if (!lParam) return;
    MSGFILTER* mf = (MSGFILTER*)lParam;

    if (mf->msg == WM_KEYDOWN)
    {
        bool shift = GetKeyState(VK_SHIFT) < 0;
        bool ctrl = GetKeyState(VK_CONTROL) < 0;
        bool alt = GetKeyState(VK_MENU) < 0;
        if (wParam == VK_TAB && !ctrl && !alt)
        {
            IndentSelection(!shift);
            result = 1;
            return;
        }
        if (wParam == VK_RETURN && g.keepSpace)
        {
            InsertNewlineWithIndent();
            result = 1;
            return;
        }
        if (wParam == VK_INSERT && !shift && !ctrl && !alt)
        {
            g.insertMode = !g.insertMode;
            UpdateStatus();
            result = 0;
            return;
        }
    }
    else if (mf->msg == WM_KEYUP)
    {
        if (wParam == VK_RETURN && g.keepSpace)
        {
            result = 1;
            return;
        }
    }
    else if (mf->msg == WM_RBUTTONUP)
    {
        POINT pt;
        pt.x = (short)LOWORD(mf->lParam);
        pt.y = (short)HIWORD(mf->lParam);
        ClientToScreen(g.hEdit, &pt);
        ShowEditorContextMenu(pt);
        result = 1;
        return;
    }
}

// ------------------------------------------------------------------ Search

static bool FindInBounds(long start, bool forward, long lo, long hi,
                         const std::wstring& pattern, CHARRANGE& found)
{
    if (pattern.empty()) return false;
    FINDTEXTEXW ft = {};
    ft.lpstrText = pattern.c_str();
    DWORD flags = g_searchFlags & (FR_MATCHCASE | FR_WHOLEWORD);
    if (forward)
    {
        flags |= FR_DOWN;
        ft.chrg.cpMin = start;
        ft.chrg.cpMax = hi;
    }
    else
    {
        ft.chrg.cpMin = lo;
        ft.chrg.cpMax = start;
    }
    if (forward && hi >= 0 && start > hi) return false;
    if (!forward && start >= 0 && start < lo) return false;
    if (!forward && start < 0)
        ft.chrg.cpMax = -1;
    LRESULT pos = SendMessageW(g.hEdit, EM_FINDTEXTEXW, flags, (LPARAM)&ft);
    if (pos == -1) return false;
    found = ft.chrgText;
    return true;
}

bool CollectSearchMatches(std::vector<CHARRANGE>& matches)
{
    matches.clear();
    std::wstring pattern;
    if (!GetSearchPattern(pattern) || pattern.empty())
        return false;

    long start = 0;
    for (;;)
    {
        CHARRANGE found = {};
        if (!FindInBounds(start, true, 0, -1, pattern, found))
            break;
        if (found.cpMax <= found.cpMin || found.cpMax <= start)
            break;
        matches.push_back(found);
        start = found.cpMax;
    }
    return true;
}

static bool PerformFind(bool forward, bool showNotFound)
{
    std::wstring pattern;
    if (!GetSearchPattern(pattern) || pattern.empty())
        return false;
    CHARRANGE sel = {};
    SendMessageW(g.hEdit, EM_EXGETSEL, 0, (LPARAM)&sel);

    CHARRANGE found = {};
    bool ok = false;
    if (forward)
    {
        ok = FindInBounds(sel.cpMax, true, 0, -1, pattern, found);
        if (!ok) ok = FindInBounds(0, true, 0, -1, pattern, found);
    }
    else
    {
        ok = FindInBounds(sel.cpMin, false, 0, -1, pattern, found);
        if (!ok) ok = FindInBounds(-1, false, 0, -1, pattern, found);
    }
    if (!ok)
    {
        if (showNotFound)
            MessageBoxW(g.hMain, L"Текст не найден.", L"Поиск", MB_OK | MB_ICONINFORMATION);
        return false;
    }
    SendMessageW(g.hEdit, EM_EXSETSEL, 0, (LPARAM)&found);
    ScrollRangeIntoView(found.cpMin, found.cpMax);
    UpdateStatus();
    return true;
}

static bool ReadDialogText(HWND hDlg, int id, std::wstring& out)
{
    HWND h = GetDlgItem(hDlg, id);
    int len = GetWindowTextLengthW(h);
    out.resize((size_t)len + 1);
    GetWindowTextW(h, out.data(), len + 1);
    out.resize((size_t)len);
    return true;
}

static INT_PTR CALLBACK FindDlgProc(HWND hDlg, UINT msg, WPARAM wParam, LPARAM lParam)
{
    (void)lParam;
    switch (msg)
    {
        case WM_INITDIALOG:
        {
            SetDlgItemTextW(hDlg, IDC_TEXT, g_query.c_str());
            CheckDlgButton(hDlg, IDC_BACKWARD, (g_searchFlags & FR_DOWN) ? BST_UNCHECKED : BST_CHECKED);
            CheckDlgButton(hDlg, IDC_MATCHCASE, (g_searchFlags & FR_MATCHCASE) ? BST_CHECKED : BST_UNCHECKED);
            CheckDlgButton(hDlg, IDC_WHOLEWORD, (g_searchFlags & FR_WHOLEWORD) ? BST_CHECKED : BST_UNCHECKED);
            CheckDlgButton(hDlg, IDC_ESCAPESEQ, g_useEscape ? BST_CHECKED : BST_UNCHECKED);
            SendDlgItemMessageW(hDlg, IDC_TEXT, EM_SETSEL, 0, -1);
            return TRUE;
        }
        case WM_COMMAND:
            if (LOWORD(wParam) == IDOK)
            {
                ReadDialogText(hDlg, IDC_TEXT, g_query);
                g_searchFlags = 0;
                if (IsDlgButtonChecked(hDlg, IDC_BACKWARD) != BST_CHECKED) g_searchFlags |= FR_DOWN;
                if (IsDlgButtonChecked(hDlg, IDC_MATCHCASE) == BST_CHECKED) g_searchFlags |= FR_MATCHCASE;
                if (IsDlgButtonChecked(hDlg, IDC_WHOLEWORD) == BST_CHECKED) g_searchFlags |= FR_WHOLEWORD;
                g_useEscape = IsDlgButtonChecked(hDlg, IDC_ESCAPESEQ) == BST_CHECKED;
                std::wstring test;
                if (g_useEscape && !TranslateEscapes(g_query, test))
                {
                    MessageBoxW(hDlg, L"Неверная escape-последовательность.", L"Поиск", MB_OK | MB_ICONERROR);
                    return TRUE;
                }
                EndDialog(hDlg, 1);
                return TRUE;
            }
            if (LOWORD(wParam) == IDCANCEL)
            {
                EndDialog(hDlg, 0);
                return TRUE;
            }
            break;
    }
    return FALSE;
}

void SearchFind()
{
    if (DialogBoxParamW(g.hInstance, MAKEINTRESOURCEW(IDD_FIND), g.hMain, FindDlgProc, 0) == 1)
    {
        PerformFind((g_searchFlags & FR_DOWN) != 0, true);
        // The query or its options may have changed; update all-occurrence
        // highlighting without re-running the syntax highlighter.
        RefreshSearchHighlights();
        UpdateStatus();
    }
}

void SearchFindNext()
{
    if (g_query.empty())
    {
        SearchFind();
        return;
    }
    PerformFind((g_searchFlags & FR_DOWN) != 0, true);
}

void SearchFindOther()
{
    if (g_query.empty())
    {
        SearchFind();
        return;
    }
    PerformFind((g_searchFlags & FR_DOWN) == 0, true);
}

static INT_PTR CALLBACK ReplaceDlgProc(HWND hDlg, UINT msg, WPARAM wParam, LPARAM lParam)
{
    (void)lParam;
    switch (msg)
    {
        case WM_INITDIALOG:
        {
            SetDlgItemTextW(hDlg, IDC_TEXT, g_query.c_str());
            SetDlgItemTextW(hDlg, IDC_NEWTEXT, g_replacement.c_str());
            CheckDlgButton(hDlg, IDC_BACKWARD, (g_searchFlags & FR_DOWN) ? BST_UNCHECKED : BST_CHECKED);
            CheckDlgButton(hDlg, IDC_MATCHCASE, (g_searchFlags & FR_MATCHCASE) ? BST_CHECKED : BST_UNCHECKED);
            CheckDlgButton(hDlg, IDC_WHOLEWORD, (g_searchFlags & FR_WHOLEWORD) ? BST_CHECKED : BST_UNCHECKED);
            CheckDlgButton(hDlg, IDC_ESCAPESEQ, g_useEscape ? BST_CHECKED : BST_UNCHECKED);

            CHARRANGE cr = {};
            SendMessageW(g.hEdit, EM_EXGETSEL, 0, (LPARAM)&cr);
            bool hasSel = cr.cpMin != cr.cpMax;
            if (!hasSel) g_replaceInSel = false;
            EnableWindow(GetDlgItem(hDlg, IDC_INSEL), hasSel ? TRUE : FALSE);
            CheckDlgButton(hDlg, IDC_INSEL, (hasSel && g_replaceInSel) ? BST_CHECKED : BST_UNCHECKED);
            EnableWindow(GetDlgItem(hDlg, IDOK), (hasSel && g_replaceInSel) ? FALSE : TRUE);
            SendDlgItemMessageW(hDlg, IDC_TEXT, EM_SETSEL, 0, -1);
            return TRUE;
        }
        case WM_COMMAND:
            if (LOWORD(wParam) == IDC_INSEL)
            {
                g_replaceInSel = IsDlgButtonChecked(hDlg, IDC_INSEL) == BST_CHECKED;
                EnableWindow(GetDlgItem(hDlg, IDOK), g_replaceInSel ? FALSE : TRUE);
                return TRUE;
            }
            if (LOWORD(wParam) == IDOK || LOWORD(wParam) == IDC_ALL)
            {
                ReadDialogText(hDlg, IDC_TEXT, g_query);
                ReadDialogText(hDlg, IDC_NEWTEXT, g_replacement);
                g_searchFlags = 0;
                if (IsDlgButtonChecked(hDlg, IDC_BACKWARD) != BST_CHECKED) g_searchFlags |= FR_DOWN;
                if (IsDlgButtonChecked(hDlg, IDC_MATCHCASE) == BST_CHECKED) g_searchFlags |= FR_MATCHCASE;
                if (IsDlgButtonChecked(hDlg, IDC_WHOLEWORD) == BST_CHECKED) g_searchFlags |= FR_WHOLEWORD;
                g_useEscape = IsDlgButtonChecked(hDlg, IDC_ESCAPESEQ) == BST_CHECKED;
                std::wstring test;
                if (g_useEscape &&
                    (!TranslateEscapes(g_query, test) || !TranslateEscapes(g_replacement, test)))
                {
                    MessageBoxW(hDlg, L"Неверная escape-последовательность.", L"Замена", MB_OK | MB_ICONERROR);
                    return TRUE;
                }
                EndDialog(hDlg, LOWORD(wParam) == IDOK ? 1 : 2);
                return TRUE;
            }
            if (LOWORD(wParam) == IDCANCEL)
            {
                EndDialog(hDlg, 0);
                return TRUE;
            }
            break;
    }
    return FALSE;
}

static INT_PTR CALLBACK ConfirmDlgProc(HWND hDlg, UINT msg, WPARAM wParam, LPARAM lParam)
{
    (void)lParam;
    switch (msg)
    {
        case WM_INITDIALOG:
            return TRUE;
        case WM_COMMAND:
            EndDialog(hDlg, LOWORD(wParam));
            return TRUE;
    }
    return FALSE;
}

static void ReplacePerform(CHARRANGE initialSel, bool all)
{
    std::wstring pattern;
    if (!GetSearchPattern(pattern) || pattern.empty()) return;
    std::wstring repl = GetReplacementText();
    bool forward = (g_searchFlags & FR_DOWN) != 0;

    long lo = g_replaceInSel ? initialSel.cpMin : 0;
    long hi = g_replaceInSel ? initialSel.cpMax : -1;

    CHARRANGE current = {};
    SendMessageW(g.hEdit, EM_EXGETSEL, 0, (LPARAM)&current);
    long start = forward ? current.cpMax : current.cpMin;

    if (all)
        start = forward ? lo : (hi >= 0 ? hi : -1);

    bool replacedAny = false;
    bool firstSearch = true;
    CHARRANGE found = {};

    for (;;)
    {
        if (all && forward && hi >= 0 && start > hi) break;
        if (all && !forward && hi >= 0 && start < lo) break;

        bool ok = FindInBounds(start, forward, lo, hi, pattern, found);
        if (!ok && !all && firstSearch)
        {
            // Wrap once for single replace.
            ok = FindInBounds(forward ? lo : (hi >= 0 ? hi : -1), forward, lo, hi, pattern, found);
            if (!ok && forward && hi < 0)
                ok = FindInBounds(0, true, 0, -1, pattern, found);
        }
        firstSearch = false;
        if (!ok)
        {
            if (!replacedAny && all)
                MessageBoxW(g.hMain, L"Текст не найден.", L"Замена", MB_OK | MB_ICONINFORMATION);
            break;
        }

        SendMessageW(g.hEdit, EM_EXSETSEL, 0, (LPARAM)&found);
        SendMessageW(g.hEdit, EM_SCROLLCARET, 0, 0);

        bool doReplace = all;
        if (!all)
        {
            INT_PTR choice = DialogBoxParamW(g.hInstance, MAKEINTRESOURCEW(IDD_CONFIRM),
                                             g.hMain, ConfirmDlgProc, 0);
            if (choice == IDCANCEL || choice == 0)
                break;
            if (choice == IDC_ALL)
            {
                all = true;
                doReplace = true;
            }
            else if (choice == IDOK)
            {
                doReplace = true;
            }
            else // IDNO
            {
                doReplace = false;
            }
        }

        long foundMin = found.cpMin;
        long foundMax = found.cpMax;
        if (doReplace)
        {
            g.suppressChange = true;
            SendMessageW(g.hEdit, EM_REPLACESEL, TRUE, (LPARAM)repl.c_str());
            g.suppressChange = false;
            replacedAny = true;
            long delta = (long)repl.size() - (foundMax - foundMin);
            if (g_replaceInSel)
            {
                hi += delta;
            }
            start = forward ? foundMin + (long)repl.size() : foundMin;
        }
        else
        {
            start = forward ? foundMax : foundMin;
            if (!all && !forward) start = foundMin;
        }
        // If replacing all, do not ask again.
    }

    if (replacedAny)
    {
        g.modified = true;
        SendMessageW(g.hEdit, EM_SETMODIFY, TRUE, 0);
        UpdateTitle();
        UpdateStatus();
        UpdateMenuChecks();
        UpdateEditorGutter();
        RefreshEditorView();
        ScheduleHighlight();
    }
}

void SearchReplace()
{
    CHARRANGE initialSel = {};
    SendMessageW(g.hEdit, EM_EXGETSEL, 0, (LPARAM)&initialSel);
    INT_PTR result = DialogBoxParamW(g.hInstance, MAKEINTRESOURCEW(IDD_REPLACE), g.hMain,
                                     ReplaceDlgProc, 0);
    if (result == 0) return;
    ReplacePerform(initialSel, result == 2);
}

static INT_PTR CALLBACK GoToLineDlgProc(HWND hDlg, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg)
    {
        case WM_INITDIALOG:
            SetDlgItemInt(hDlg, IDC_GOTOLINE, (UINT)lParam, FALSE);
            SendDlgItemMessageW(hDlg, IDC_GOTOLINE, EM_SETSEL, 0, -1);
            return TRUE;
        case WM_COMMAND:
            if (LOWORD(wParam) == IDOK)
            {
                BOOL ok = FALSE;
                UINT line = GetDlgItemInt(hDlg, IDC_GOTOLINE, &ok, FALSE);
                if (!ok || line == 0)
                    MessageBoxW(hDlg, L"Введите номер строки.", L"Переход к строке", MB_OK | MB_ICONERROR);
                else
                    EndDialog(hDlg, (INT_PTR)line);
                return TRUE;
            }
            if (LOWORD(wParam) == IDCANCEL)
            {
                EndDialog(hDlg, 0);
                return TRUE;
            }
            break;
    }
    return FALSE;
}

void SearchGoToLine()
{
    CHARRANGE cr = {};
    SendMessageW(g.hEdit, EM_EXGETSEL, 0, (LPARAM)&cr);
    int line = (int)SendMessageW(g.hEdit, EM_EXLINEFROMCHAR, 0, cr.cpMin) + 1;
    INT_PTR result = DialogBoxParamW(g.hInstance, MAKEINTRESOURCEW(IDD_GOTOLINE), g.hMain,
                                     GoToLineDlgProc, line);
    if (result <= 0) return;
    long start = (long)SendMessageW(g.hEdit, EM_LINEINDEX, (WPARAM)(result - 1), 0);
    if (start < 0)
    {
        MessageBoxW(g.hMain, L"Строка не найдена.", L"Переход к строке", MB_OK | MB_ICONERROR);
        return;
    }
    CHARRANGE sel = { start, start };
    SendMessageW(g.hEdit, EM_EXSETSEL, 0, (LPARAM)&sel);
    SendMessageW(g.hEdit, EM_SCROLLCARET, 0, 0);
    UpdateStatus();
    SetFocus(g.hEdit);
}

// ------------------------------------------------------------------ Settings

void SettingsFont()
{
    LOGFONTW lf = g.logFont;
    CHOOSEFONTW cf = {};
    cf.lStructSize = sizeof(cf);
    cf.hwndOwner = g.hMain;
    cf.lpLogFont = &lf;
    cf.Flags = CF_INITTOLOGFONTSTRUCT | CF_SCREENFONTS | CF_FORCEFONTEXIST | CF_NOVERTFONTS;
    if (ChooseFontW(&cf))
    {
        g.logFont = lf;
        ApplyEditorFont();
        ApplyThemeToEditor();
        HighlightNow();
        UpdateStatus();
    }
}

static INT_PTR CALLBACK TabDlgProc(HWND hDlg, UINT msg, WPARAM wParam, LPARAM lParam)
{
    (void)lParam;
    switch (msg)
    {
        case WM_INITDIALOG:
            SetDlgItemInt(hDlg, IDC_TAB, (UINT)g.tabSize, FALSE);
            SendDlgItemMessageW(hDlg, IDC_TAB, EM_SETSEL, 0, -1);
            return TRUE;
        case WM_COMMAND:
            if (LOWORD(wParam) == IDOK)
            {
                BOOL ok = FALSE;
                UINT value = GetDlgItemInt(hDlg, IDC_TAB, &ok, FALSE);
                if (!ok || value < 1 || value > 64)
                {
                    MessageBoxW(hDlg, L"Введите число от 1 до 64.", L"Табуляция", MB_OK | MB_ICONERROR);
                    return TRUE;
                }
                EndDialog(hDlg, (INT_PTR)value);
                return TRUE;
            }
            if (LOWORD(wParam) == IDCANCEL)
            {
                EndDialog(hDlg, 0);
                return TRUE;
            }
            break;
    }
    return FALSE;
}

void SettingsTab()
{
    INT_PTR result = DialogBoxParamW(g.hInstance, MAKEINTRESOURCEW(IDD_TAB), g.hMain,
                                     TabDlgProc, 0);
    if (result > 0)
    {
        g.tabSize = (int)result;
        SetTabSizeSetting();
        SaveSettings();
    }
}

void SettingsToggleNewWindow()
{
    g.openInNewWindow = !g.openInNewWindow;
    UpdateMenuChecks();
}

static INT_PTR CALLBACK AboutDlgProc(HWND hDlg, UINT msg, WPARAM wParam, LPARAM lParam)
{
    (void)lParam;
    if (msg == WM_COMMAND && (LOWORD(wParam) == IDOK || LOWORD(wParam) == IDCANCEL))
    {
        EndDialog(hDlg, 0);
        return TRUE;
    }
    return FALSE;
}

void HelpAbout()
{
    DialogBoxParamW(g.hInstance, MAKEINTRESOURCEW(IDD_ABOUT), g.hMain, AboutDlgProc, 0);
}

// ------------------------------------------------------------------ Printing

void InitPrintDefaults()
{
    if (g.printDefaultsReady) return;
    ZeroMemory(&g.psd, sizeof(g.psd));
    g.psd.lStructSize = sizeof(PAGESETUPDLGW);
    g.psd.Flags = PSD_MARGINS;
    g.psd.hwndOwner = g.hMain;
    wchar_t buf[16] = {};
    if (GetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_IMEASURE, buf, 16) && buf[0] == L'0')
    {
        g.psd.rtMargin.left = 1000;
        g.psd.rtMargin.right = 1000;
        g.psd.rtMargin.top = 1000;
        g.psd.rtMargin.bottom = 1000;
        g.psd.Flags |= PSD_INHUNDREDTHSOFMILLIMETERS;
    }
    else
    {
        g.psd.rtMargin.left = 500;
        g.psd.rtMargin.right = 500;
        g.psd.rtMargin.top = 500;
        g.psd.rtMargin.bottom = 500;
        g.psd.Flags |= PSD_INTHOUSANDTHSOFINCHES;
    }
    ZeroMemory(&g.pd, sizeof(g.pd));
    g.pd.lStructSize = sizeof(PRINTDLGW);
    g.pd.Flags = PD_ALLPAGES | PD_NOPAGENUMS | PD_RETURNDC | PD_USEDEVMODECOPIESANDCOLLATE;
    g.pd.nCopies = 1;
    g.printDefaultsReady = true;
}

void FilePageSetup()
{
    InitPrintDefaults();
    g.psd.hwndOwner = g.hMain;
    PageSetupDlgW(&g.psd);
}

void FilePrint()
{
    InitPrintDefaults();
    g.pd.hwndOwner = g.hMain;
    g.pd.hDevMode = g.psd.hDevMode;
    g.pd.hDevNames = g.psd.hDevNames;
    g.pd.Flags |= PD_NOPAGENUMS | PD_RETURNDC | PD_USEDEVMODECOPIESANDCOLLATE;
    g.pd.nCopies = 1;

    if (!PrintDlgW(&g.pd)) return;

    int width = GetDeviceCaps(g.pd.hDC, HORZSIZE) * 56;
    int height = GetDeviceCaps(g.pd.hDC, VERTSIZE) * 56;

    FORMATRANGE fr = {};
    fr.hdc = g.pd.hDC;
    fr.hdcTarget = g.pd.hDC;
    if (g.psd.Flags & PSD_INHUNDREDTHSOFMILLIMETERS)
    {
        fr.rc.left = g.psd.rtMargin.left * 567 / 1000;
        fr.rc.top = g.psd.rtMargin.top * 567 / 1000;
        fr.rc.right = width - g.psd.rtMargin.right * 567 / 1000;
        fr.rc.bottom = height - g.psd.rtMargin.bottom * 567 / 1000;
    }
    else
    {
        fr.rc.left = g.psd.rtMargin.left * 144 / 100;
        fr.rc.top = g.psd.rtMargin.top * 144 / 100;
        fr.rc.right = width - g.psd.rtMargin.right * 144 / 100;
        fr.rc.bottom = height - g.psd.rtMargin.bottom * 144 / 100;
    }
    fr.rcPage.left = 0;
    fr.rcPage.top = 0;
    fr.rcPage.right = width;
    fr.rcPage.bottom = height;

    DOCINFOW di = {};
    di.cbSize = sizeof(di);
    std::wstring docName = g.filePath.empty() ? L"Документ" : g.filePath;
    di.lpszDocName = docName.c_str();
    if (g.pd.Flags & PD_PRINTTOFILE)
        di.lpszOutput = L"FILE:";

    if (StartDocW(g.pd.hDC, &di) <= 0)
    {
        ShowError(L"Ошибка при печати документа.");
        DeleteDC(g.pd.hDC);
        return;
    }

    if (g.pd.Flags & PD_SELECTION)
    {
        SendMessageW(g.hEdit, EM_EXGETSEL, 0, (LPARAM)&fr.chrg);
    }
    else
    {
        fr.chrg.cpMin = 0;
        fr.chrg.cpMax = -1;
    }

    do
    {
        LRESULT next = SendMessageW(g.hEdit, EM_FORMATRANGE, FALSE, (LPARAM)&fr);
        if (next == fr.chrg.cpMin) break;
        fr.chrg.cpMin = (LONG)next;
        StartPage(g.pd.hDC);
        if (!SendMessageW(g.hEdit, EM_DISPLAYBAND, 0, (LPARAM)&fr.rc))
        {
            EndPage(g.pd.hDC);
            ShowError(L"Ошибка при печати документа.");
            break;
        }
        EndPage(g.pd.hDC);
    } while (true);

    SendMessageW(g.hEdit, EM_FORMATRANGE, TRUE, 0);
    EndDoc(g.pd.hDC);
    DeleteDC(g.pd.hDC);
}
