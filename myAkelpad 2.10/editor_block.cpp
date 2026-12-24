#include "editor.h"
#include <richedit.h>
#include <algorithm>
#include <cwchar>
#include <cstring>
#include <string>
#include <vector>

namespace
{

struct BlockSelectionState
{
    bool active = false;
    bool dragging = false;
    bool suppressAltUp = false;

    int anchorLine = 0;
    int anchorLeft = 0;
    int anchorRight = 0;
    int curLine = 0;
    int curLeft = 0;
    int curRight = 0;
};

BlockSelectionState s_block;
WNDPROC s_prevEditProc = nullptr;

bool IsLeftAltDown()
{
    return (GetKeyState(VK_LMENU) & 0x8000) != 0;
}

int GetLineCountSafe()
{
    LRESULT count = SendMessageW(g.hEdit, EM_GETLINECOUNT, 0, 0);
    return count > 0 ? (int)count : 1;
}

bool GetLineInfo(int line, int& start, int& length)
{
    if (line < 0) return false;
    LRESULT pos = SendMessageW(g.hEdit, EM_LINEINDEX, (WPARAM)line, 0);
    if (pos < 0) return false;
    start = (int)pos;
    LRESULT len = SendMessageW(g.hEdit, EM_LINELENGTH, (WPARAM)pos, 0);
    length = len > 0 ? (int)len : 0;
    return true;
}

// RichEdit 2.0-compatible syntax accepted by Msftedit: wParam = character
// index, lParam = 0, packed x/y coordinates in the return value.
bool GetCharPosition(int charIndex, int& x, int& y)
{
    if (charIndex < 0) return false;
    LRESULT res = SendMessageW(g.hEdit, EM_POSFROMCHAR, (WPARAM)charIndex, 0);
    x = (int)(short)LOWORD(res);
    y = (int)(short)HIWORD(res);
    return true;
}

int GetLineTop(int line)
{
    int start = 0, len = 0;
    if (!GetLineInfo(line, start, len)) return -1;
    int x = 0, y = 0;
    if (!GetCharPosition(start, x, y)) return -1;
    return y;
}

HFONT GetEditFont()
{
    if (g.hFont) return g.hFont;
    return (HFONT)SendMessageW(g.hEdit, WM_GETFONT, 0, 0);
}

int GetSpaceWidth()
{
    int width = 0;
    HDC hdc = GetDC(g.hEdit);
    if (hdc)
    {
        HFONT hFont = GetEditFont();
        HGDIOBJ old = hFont ? SelectObject(hdc, hFont) : nullptr;
        SIZE size = {};
        if (GetTextExtentPoint32W(hdc, L" ", 1, &size) && size.cx > 0)
            width = (int)size.cx;
        else
        {
            TEXTMETRICW tm = {};
            if (GetTextMetricsW(hdc, &tm) && tm.tmAveCharWidth > 0)
                width = (int)tm.tmAveCharWidth;
        }
        if (old) SelectObject(hdc, old);
        ReleaseDC(g.hEdit, hdc);
    }
    return width > 0 ? width : 8;
}

int GetLineHeight()
{
    int height = 0;
    HDC hdc = GetDC(g.hEdit);
    if (hdc)
    {
        HFONT hFont = GetEditFont();
        HGDIOBJ old = hFont ? SelectObject(hdc, hFont) : nullptr;
        TEXTMETRICW tm = {};
        if (GetTextMetricsW(hdc, &tm) && tm.tmHeight > 0)
            height = (int)tm.tmHeight + (int)tm.tmExternalLeading;
        if (old) SelectObject(hdc, old);
        ReleaseDC(g.hEdit, hdc);
    }
    int count = GetLineCountSafe();
    if (count > 1)
    {
        int top0 = GetLineTop(0);
        int top1 = GetLineTop(1);
        if (top0 >= 0 && top1 > top0) height = top1 - top0;
    }
    return height > 0 ? height : 16;
}

int LineFromY(int y)
{
    int count = GetLineCountSafe();
    if (count <= 1) return 0;
    int lo = 0, hi = count - 1;
    while (lo < hi)
    {
        int mid = lo + (hi - lo + 1) / 2;
        int top = GetLineTop(mid);
        if (top < 0) top = GetLineTop(lo);
        if (top <= y) lo = mid;
        else hi = mid - 1;
    }
    return lo;
}

int LineFromClientY(int y)
{
    RECT rc = {};
    GetClientRect(g.hEdit, &rc);
    int count = GetLineCountSafe();
    if (y < rc.top) return 0;
    if (y >= rc.bottom) return count - 1;
    return LineFromY(y);
}

int CharOffsetFromLineStart(int lineStart, int offset)
{
    int x = 0, y = 0;
    GetCharPosition(lineStart + offset, x, y);
    return x;
}

// Determines the horizontal cell of a line that contains x.  cellLeft..cellRight
// is the cell's pixel range; charOffset receives the character offset inside
// the line (it can be >= line length for virtual cells past the end of line).
void GetCellAtX(int line, int x, int& cellLeft, int& cellRight, int& charOffset)
{
    int start = 0, len = 0;
    int spaceWidth = GetSpaceWidth();
    if (!GetLineInfo(line, start, len))
    {
        cellLeft = x;
        cellRight = x + spaceWidth;
        charOffset = 0;
        return;
    }

    auto XAt = [&](int offset) -> int
    {
        return CharOffsetFromLineStart(start, offset);
    };

    int startX = XAt(0);
    int endX = XAt(len);
    if (len <= 0) endX = startX;

    if (x < startX)
    {
        if (len > 0)
        {
            int nextX = XAt(1);
            cellLeft = startX;
            cellRight = nextX > startX ? nextX : startX + spaceWidth;
        }
        else
        {
            cellLeft = startX;
            cellRight = startX + spaceWidth;
        }
        charOffset = 0;
        return;
    }

    if (x >= endX)
    {
        int delta = x - endX;
        int n = delta / spaceWidth;
        cellLeft = endX + n * spaceWidth;
        cellRight = cellLeft + spaceWidth;
        charOffset = len + n;
        return;
    }

    int lo = 0, hi = len - 1;
    while (lo < hi)
    {
        int mid = lo + (hi - lo + 1) / 2;
        if (XAt(mid) <= x) lo = mid;
        else hi = mid - 1;
    }
    int index = lo;
    int left = XAt(index);
    int right = (index + 1 <= len) ? XAt(index + 1) : left + spaceWidth;
    if (right <= left) right = left + spaceWidth;
    cellLeft = left;
    cellRight = right;
    charOffset = index;
}

void GetNormalizedRect(int& firstLine, int& lastLine, int& left, int& right)
{
    firstLine = s_block.anchorLine < s_block.curLine ? s_block.anchorLine : s_block.curLine;
    lastLine = s_block.anchorLine > s_block.curLine ? s_block.anchorLine : s_block.curLine;
    left = s_block.anchorLeft < s_block.curLeft ? s_block.anchorLeft : s_block.curLeft;
    int ar = s_block.anchorRight > s_block.curRight ? s_block.anchorRight : s_block.curRight;
    right = ar;
}

void FillRectAlpha(HDC hdc, const RECT& r, COLORREF color, BYTE alpha)
{
    if (!hdc || r.right <= r.left || r.bottom <= r.top) return;

    HDC mem = CreateCompatibleDC(hdc);
    if (!mem) return;
    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = 1;
    bi.bmiHeader.biHeight = 1;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(mem, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bmp)
    {
        DeleteDC(mem);
        return;
    }
    if (bits)
    {
        DWORD pixel = (DWORD)GetBValue(color) |
                      ((DWORD)GetGValue(color) << 8) |
                      ((DWORD)GetRValue(color) << 16);
        memcpy(bits, &pixel, sizeof(pixel));
    }
    HGDIOBJ old = SelectObject(mem, bmp);
    BLENDFUNCTION bf = {};
    bf.BlendOp = AC_SRC_OVER;
    bf.SourceConstantAlpha = alpha;
    bf.AlphaFormat = 0;
    AlphaBlend(hdc, r.left, r.top, r.right - r.left, r.bottom - r.top,
               mem, 0, 0, 1, 1, bf);
    SelectObject(mem, old);
    DeleteObject(bmp);
    DeleteDC(mem);
}

void PaintBlockOverlay(HDC hdc)
{
    if (!s_block.active || !hdc) return;
    int firstLine = 0, lastLine = 0, left = 0, right = 0;
    GetNormalizedRect(firstLine, lastLine, left, right);
    if (right <= left) return;

    int count = GetLineCountSafe();
    if (firstLine < 0) firstLine = 0;
    if (lastLine >= count) lastLine = count - 1;
    if (firstLine > lastLine) return;

    RECT rc = {};
    GetClientRect(g.hEdit, &rc);
    int visibleFirst = LineFromY(rc.top);
    int visibleLast = LineFromY(rc.bottom > rc.top ? rc.bottom - 1 : rc.top);
    int drawFirst = firstLine > visibleFirst ? firstLine : visibleFirst;
    int drawLast = lastLine < visibleLast ? lastLine : visibleLast;
    if (drawFirst > drawLast) return;

    int top = GetLineTop(drawFirst);
    if (top < 0) return;
    int bottom = 0;
    if (drawLast + 1 < count)
        bottom = GetLineTop(drawLast + 1);
    if (bottom <= top)
        bottom = top + (drawLast - drawFirst + 1) * GetLineHeight();

    RECT r = { left, top, right, bottom };
    RECT clipped = {};
    if (!IntersectRect(&clipped, &r, &rc)) return;

    COLORREF color = (g.theme == 1) ? RGB(58, 110, 165) : RGB(0, 120, 215);
    BYTE alpha = (g.theme == 1) ? 96 : 64;
    FillRectAlpha(hdc, clipped, color, alpha);
}

struct LineSelection
{
    int absStart = 0;
    int absEnd = 0;
    int padSpaces = 0;
};

LineSelection GetLineSelection(int line, int left, int right)
{
    LineSelection result;
    int start = 0, len = 0;
    if (!GetLineInfo(line, start, len)) return result;

    auto XAt = [&](int offset) -> int
    {
        return CharOffsetFromLineStart(start, offset);
    };

    int spaceWidth = GetSpaceWidth();
    int endX = XAt(len);
    if (len <= 0) endX = XAt(0);

    if (len > 0)
    {
        // First character whose right edge is to the right of the rectangle's left edge.
        int lo = 0, hi = len - 1, first = len;
        while (lo <= hi)
        {
            int mid = lo + (hi - lo) / 2;
            if (XAt(mid + 1) > left)
            {
                first = mid;
                hi = mid - 1;
            }
            else
            {
                lo = mid + 1;
            }
        }
        if (first < len && XAt(first) < right)
        {
            // First character whose left edge is at or after the rectangle's right edge.
            int l2 = first, r2 = len - 1, lastExclusive = len;
            while (l2 <= r2)
            {
                int mid = l2 + (r2 - l2) / 2;
                if (XAt(mid) >= right)
                {
                    lastExclusive = mid;
                    r2 = mid - 1;
                }
                else
                {
                    l2 = mid + 1;
                }
            }
            result.absStart = start + first;
            result.absEnd = start + lastExclusive;
        }
    }

    int missingStart = left > endX ? left : endX;
    if (right > missingStart)
    {
        int width = right - missingStart;
        int spaces = (width + spaceWidth / 2) / spaceWidth;
        if (spaces > 0) result.padSpaces = spaces;
    }
    return result;
}

std::wstring GetLineSelectedText(const LineSelection& sel)
{
    std::wstring result;
    if (sel.absEnd > sel.absStart)
    {
        int len = sel.absEnd - sel.absStart;
        result.resize((size_t)len + 1, L'\0');
        TEXTRANGEW tr = {};
        tr.chrg.cpMin = sel.absStart;
        tr.chrg.cpMax = sel.absEnd;
        tr.lpstrText = result.data();
        LRESULT got = SendMessageW(g.hEdit, EM_GETTEXTRANGE, 0, (LPARAM)&tr);
        if (got < 0) got = 0;
        result.resize((size_t)got);
    }
    if (sel.padSpaces > 0)
        result.append((size_t)sel.padSpaces, L' ');
    return result;
}

std::wstring BuildBlockText()
{
    std::wstring text;
    if (!s_block.active) return text;
    int firstLine = 0, lastLine = 0, left = 0, right = 0;
    GetNormalizedRect(firstLine, lastLine, left, right);
    int count = GetLineCountSafe();
    if (firstLine < 0) firstLine = 0;
    if (lastLine >= count) lastLine = count - 1;
    if (firstLine > lastLine) return text;
    for (int line = firstLine; line <= lastLine; ++line)
    {
        LineSelection sel = GetLineSelection(line, left, right);
        text += GetLineSelectedText(sel);
        if (line < lastLine)
            text += L"\r\n";
    }
    return text;
}

bool SetClipboardText(const std::wstring& text)
{
    if (!OpenClipboard(g.hMain))
        return false;
    EmptyClipboard();
    size_t chars = text.size() + 1;
    HGLOBAL data = GlobalAlloc(GMEM_MOVEABLE, chars * sizeof(wchar_t));
    if (!data)
    {
        CloseClipboard();
        return false;
    }
    void* dst = GlobalLock(data);
    if (!dst)
    {
        GlobalFree(data);
        CloseClipboard();
        return false;
    }
    memcpy(dst, text.c_str(), chars * sizeof(wchar_t));
    GlobalUnlock(data);
    if (!SetClipboardData(CF_UNICODETEXT, data))
    {
        GlobalFree(data);
        CloseClipboard();
        return false;
    }
    CloseClipboard();
    return true;
}

void CollapseSelectionAtCell(int line, int charOffset)
{
    int start = 0, len = 0;
    if (!GetLineInfo(line, start, len)) return;
    if (charOffset < 0) charOffset = 0;
    if (charOffset > len) charOffset = len;
    CHARRANGE cr = { start + charOffset, start + charOffset };
    SendMessageW(g.hEdit, EM_EXSETSEL, 0, (LPARAM)&cr);
}

void ClearBlockInternal(bool repaint)
{
    if (!s_block.active && !s_block.dragging) return;
    s_block.active = false;
    s_block.dragging = false;
    if (g.hEdit && GetCapture() == g.hEdit)
        ReleaseCapture();
    if (repaint && g.hEdit)
        InvalidateRect(g.hEdit, nullptr, FALSE);
}

void DeleteBlockTextInternal()
{
    if (!s_block.active) return;
    int firstLine = 0, lastLine = 0, left = 0, right = 0;
    GetNormalizedRect(firstLine, lastLine, left, right);
    int count = GetLineCountSafe();
    if (firstLine < 0) firstLine = 0;
    if (lastLine >= count) lastLine = count - 1;

    std::vector<std::pair<int, int>> ranges;
    for (int line = firstLine; line <= lastLine; ++line)
    {
        LineSelection sel = GetLineSelection(line, left, right);
        if (sel.absEnd > sel.absStart)
            ranges.push_back(std::make_pair(sel.absStart, sel.absEnd));
    }

    s_block.active = false;
    s_block.dragging = false;
    if (GetCapture() == g.hEdit)
        ReleaseCapture();

    if (!ranges.empty())
    {
        g.suppressChange = true;
        for (auto it = ranges.rbegin(); it != ranges.rend(); ++it)
        {
            CHARRANGE cr = { it->first, it->second };
            SendMessageW(g.hEdit, EM_EXSETSEL, 0, (LPARAM)&cr);
            SendMessageW(g.hEdit, EM_REPLACESEL, TRUE, (LPARAM)L"");
        }
        g.suppressChange = false;
        SetDocumentModified(true);
        UpdateStatus();
        ScheduleHighlight();
    }
    InvalidateRect(g.hEdit, nullptr, FALSE);
}

void StartBlockDrag(HWND hwnd, int x, int y)
{
    if (s_block.active || s_block.dragging)
        ClearBlockInternal(false);

    int line = LineFromClientY(y);
    int cellLeft = x, cellRight = x + GetSpaceWidth(), charOffset = 0;
    GetCellAtX(line, x, cellLeft, cellRight, charOffset);

    // Collapse the normal RichEdit selection while block selection is not yet
    // marked active, so EN_SELCHANGE does not immediately clear it.
    CollapseSelectionAtCell(line, charOffset);

    s_block.anchorLine = line;
    s_block.anchorLeft = cellLeft;
    s_block.anchorRight = cellRight;
    s_block.curLine = line;
    s_block.curLeft = cellLeft;
    s_block.curRight = cellRight;
    s_block.active = true;
    s_block.dragging = true;
    s_block.suppressAltUp = true;

    SetFocus(hwnd);
    SetCapture(hwnd);
    InvalidateRect(hwnd, nullptr, FALSE);
}

void UpdateBlockDrag(int x, int y)
{
    if (!s_block.dragging) return;
    int line = LineFromClientY(y);
    int cellLeft = x, cellRight = x + GetSpaceWidth(), charOffset = 0;
    GetCellAtX(line, x, cellLeft, cellRight, charOffset);
    if (line == s_block.curLine && cellLeft == s_block.curLeft &&
        cellRight == s_block.curRight)
        return;
    s_block.curLine = line;
    s_block.curLeft = cellLeft;
    s_block.curRight = cellRight;
    InvalidateRect(g.hEdit, nullptr, FALSE);
}

LRESULT CALLBACK BlockEditProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg)
    {
        case WM_LBUTTONDOWN:
        case WM_LBUTTONDBLCLK:
        {
            if (IsLeftAltDown())
            {
                int x = (short)LOWORD(lParam);
                int y = (short)HIWORD(lParam);
                StartBlockDrag(hwnd, x, y);
                return 0;
            }
            if (s_block.active || s_block.dragging)
                ClearBlockInternal(true);
            break;
        }
        case WM_MOUSEMOVE:
        {
            if (s_block.dragging)
            {
                int x = (short)LOWORD(lParam);
                int y = (short)HIWORD(lParam);
                UpdateBlockDrag(x, y);
                return 0;
            }
            break;
        }
        case WM_LBUTTONUP:
        {
            if (s_block.dragging)
            {
                int x = (short)LOWORD(lParam);
                int y = (short)HIWORD(lParam);
                UpdateBlockDrag(x, y);
                s_block.dragging = false;
                if (GetCapture() == hwnd)
                    ReleaseCapture();
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            break;
        }
        case WM_CAPTURECHANGED:
        {
            if (s_block.dragging)
            {
                s_block.dragging = false;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            break;
        }
        case WM_KEYDOWN:
        {
            if (s_block.active)
            {
                bool modifierOnly =
                    wParam == VK_SHIFT || wParam == VK_LSHIFT || wParam == VK_RSHIFT ||
                    wParam == VK_CONTROL || wParam == VK_LCONTROL || wParam == VK_RCONTROL ||
                    wParam == VK_MENU || wParam == VK_LMENU || wParam == VK_RMENU ||
                    wParam == VK_LWIN || wParam == VK_RWIN ||
                    wParam == VK_CAPITAL || wParam == VK_NUMLOCK || wParam == VK_SCROLL;
                if (!modifierOnly)
                {
                    if (wParam == VK_DELETE || wParam == VK_BACK)
                    {
                        DeleteBlockTextInternal();
                        return 0;
                    }
                    ClearBlockInternal(true);
                }
            }
            break;
        }
        case WM_CHAR:
        {
            if (s_block.active || s_block.dragging)
                ClearBlockInternal(true);
            break;
        }
        case WM_SYSKEYUP:
        {
            if (wParam == VK_MENU && s_block.suppressAltUp)
            {
                s_block.suppressAltUp = false;
                return 0;
            }
            break;
        }
        case WM_ERASEBKGND:
        {
            // While a block selection is active the whole client is repainted
            // from an offscreen bitmap in WM_PAINT; erase directly to the
            // window here would flash the background before that frame.
            if (s_block.active)
                return 1;
            break;
        }
        case WM_PAINT:
        {
            if (!s_block.active)
                return CallWindowProcW(s_prevEditProc, hwnd, msg, wParam, lParam);

            PAINTSTRUCT ps = {};
            HDC hdc = BeginPaint(hwnd, &ps);
            if (!hdc)
                return 0;

            RECT rc = {};
            GetClientRect(hwnd, &rc);
            int width = rc.right - rc.left;
            int height = rc.bottom - rc.top;
            if (width <= 0 || height <= 0)
            {
                EndPaint(hwnd, &ps);
                return 0;
            }

            // Render RichEdit and the selection rectangle into one offscreen
            // bitmap, then copy the finished frame to the window once.
            HDC mem = CreateCompatibleDC(hdc);
            HBITMAP bmp = mem ? CreateCompatibleBitmap(hdc, width, height) : nullptr;
            if (mem && bmp)
            {
                HGDIOBJ old = SelectObject(mem, bmp);
                RECT local = { 0, 0, width, height };
                const SyntaxTheme& theme = GetSyntaxTheme(g.theme);
                HBRUSH bg = CreateSolidBrush(theme.background);
                if (bg)
                {
                    FillRect(mem, &local, bg);
                    DeleteObject(bg);
                }
                CallWindowProcW(s_prevEditProc, hwnd, WM_PRINTCLIENT, (WPARAM)mem,
                                PRF_CLIENT | PRF_ERASEBKGND);
                PaintBlockOverlay(mem);
                BitBlt(hdc, rc.left, rc.top, width, height, mem, rc.left, rc.top, SRCCOPY);
                SelectObject(mem, old);
            }
            if (bmp) DeleteObject(bmp);
            if (mem) DeleteDC(mem);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_VSCROLL:
        case WM_HSCROLL:
        case WM_MOUSEWHEEL:
        case WM_SIZE:
        case WM_SETFONT:
        {
            LRESULT res = CallWindowProcW(s_prevEditProc, hwnd, msg, wParam, lParam);
            if (s_block.active)
                InvalidateRect(hwnd, nullptr, FALSE);
            return res;
        }
        default:
            break;
    }
    return CallWindowProcW(s_prevEditProc, hwnd, msg, wParam, lParam);
}

} // namespace

void InitBlockSelection()
{
    if (!g.hEdit || s_prevEditProc) return;
    s_block = BlockSelectionState();
    LONG_PTR prev = SetWindowLongPtrW(g.hEdit, GWLP_WNDPROC, (LONG_PTR)BlockEditProc);
    s_prevEditProc = (WNDPROC)prev;
}

void ShutdownBlockSelection()
{
    s_block = BlockSelectionState();
    if (g.hEdit && s_prevEditProc && IsWindow(g.hEdit))
    {
        SetWindowLongPtrW(g.hEdit, GWLP_WNDPROC, (LONG_PTR)s_prevEditProc);
    }
    s_prevEditProc = nullptr;
}

bool BlockSelectionActive()
{
    return s_block.active || s_block.dragging;
}

void BlockSelectionRefresh()
{
    if (g.hEdit && s_block.active)
        InvalidateRect(g.hEdit, nullptr, FALSE);
}

void BlockSelectionClear()
{
    ClearBlockInternal(true);
}

bool BlockSelectionCopy()
{
    if (!s_block.active) return false;
    std::wstring text = BuildBlockText();
    SetClipboardText(text);
    return true;
}

bool BlockSelectionCut()
{
    if (!s_block.active) return false;
    std::wstring text = BuildBlockText();
    SetClipboardText(text);
    DeleteBlockTextInternal();
    return true;
}

bool BlockSelectionDelete()
{
    if (!s_block.active) return false;
    DeleteBlockTextInternal();
    return true;
}
