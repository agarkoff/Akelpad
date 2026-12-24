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

int s_gutterWidth = 0;
int s_appliedLeftMargin = 0;

// Persistent back buffer for WM_PAINT. Creating a compatible bitmap for the
// whole client on every scroll tick is expensive and causes visible stutter.
HDC s_backDc = nullptr;
HBITMAP s_backBmp = nullptr;
HGDIOBJ s_backOldBmp = nullptr;
int s_backWidth = 0;
int s_backHeight = 0;

bool EnsureBackBuffer(HDC hdc, int width, int height)
{
    if (!s_backDc)
        s_backDc = CreateCompatibleDC(hdc);
    if (!s_backDc)
        return false;

    if (s_backBmp && width <= s_backWidth && height <= s_backHeight)
        return true;

    if (s_backBmp)
    {
        if (s_backOldBmp)
            SelectObject(s_backDc, s_backOldBmp);
        DeleteObject(s_backBmp);
        s_backBmp = nullptr;
        s_backOldBmp = nullptr;
    }

    s_backBmp = CreateCompatibleBitmap(hdc, width, height);
    if (!s_backBmp)
        return false;

    s_backOldBmp = SelectObject(s_backDc, s_backBmp);
    if (!s_backOldBmp)
    {
        DeleteObject(s_backBmp);
        s_backBmp = nullptr;
        return false;
    }
    s_backWidth = width;
    s_backHeight = height;
    return true;
}

void DestroyBackBuffer()
{
    if (s_backDc)
    {
        if (s_backBmp)
        {
            if (s_backOldBmp)
                SelectObject(s_backDc, s_backOldBmp);
            DeleteObject(s_backBmp);
        }
        DeleteDC(s_backDc);
    }
    s_backDc = nullptr;
    s_backBmp = nullptr;
    s_backOldBmp = nullptr;
    s_backWidth = 0;
    s_backHeight = 0;
}

// Cached 1x1 DIB used for translucent overlays (current line, block selection).
HDC s_alphaDc = nullptr;
HBITMAP s_alphaBmp = nullptr;
HGDIOBJ s_alphaOldBmp = nullptr;
void* s_alphaBits = nullptr;
DWORD s_alphaPixel = 0;
bool s_alphaHasPixel = false;

bool EnsureAlphaSurface()
{
    if (s_alphaDc && s_alphaBmp && s_alphaBits)
        return true;

    HDC screen = GetDC(nullptr);
    if (!screen)
        return false;
    s_alphaDc = CreateCompatibleDC(screen);
    ReleaseDC(nullptr, screen);
    if (!s_alphaDc)
        return false;

    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = 1;
    bi.bmiHeader.biHeight = 1;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    s_alphaBmp = CreateDIBSection(s_alphaDc, &bi, DIB_RGB_COLORS, &s_alphaBits, nullptr, 0);
    if (!s_alphaBmp || !s_alphaBits)
    {
        if (s_alphaBmp)
            DeleteObject(s_alphaBmp);
        DeleteDC(s_alphaDc);
        s_alphaDc = nullptr;
        s_alphaBmp = nullptr;
        s_alphaBits = nullptr;
        return false;
    }
    s_alphaOldBmp = SelectObject(s_alphaDc, s_alphaBmp);
    s_alphaHasPixel = false;
    return true;
}

void DestroyAlphaSurface()
{
    if (s_alphaDc)
    {
        if (s_alphaBmp)
        {
            if (s_alphaOldBmp)
                SelectObject(s_alphaDc, s_alphaOldBmp);
            DeleteObject(s_alphaBmp);
        }
        DeleteDC(s_alphaDc);
    }
    s_alphaDc = nullptr;
    s_alphaBmp = nullptr;
    s_alphaOldBmp = nullptr;
    s_alphaBits = nullptr;
    s_alphaHasPixel = false;
}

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

int LineFromYWithCount(int y, int count);
void FillRectAlpha(HDC hdc, const RECT& r, COLORREF color, BYTE alpha);

int GetLineNumberDigits(int lineCount)
{
    int digits = 1;
    if (lineCount < 1) lineCount = 1;
    while (lineCount >= 10)
    {
        lineCount /= 10;
        ++digits;
    }
    return digits;
}

int MeasureLineNumberWidth(int digits)
{
    if (digits < 1) digits = 1;
    std::wstring sample((size_t)digits, L'9');
    int width = 0;
    HDC hdc = GetDC(g.hEdit);
    if (hdc)
    {
        HFONT hFont = GetEditFont();
        HGDIOBJ old = hFont ? SelectObject(hdc, hFont) : nullptr;
        SIZE size = {};
        if (GetTextExtentPoint32W(hdc, sample.c_str(), (int)sample.size(), &size) &&
            size.cx > 0)
            width = (int)size.cx;
        if (old) SelectObject(hdc, old);
        ReleaseDC(g.hEdit, hdc);
    }
    if (width <= 0)
        width = digits * 8;
    return width;
}

int GetCurrentCaretLine()
{
    CHARRANGE cr = {};
    SendMessageW(g.hEdit, EM_EXGETSEL, 0, (LPARAM)&cr);
    LRESULT line = SendMessageW(g.hEdit, EM_EXLINEFROMCHAR, 0, (LPARAM)cr.cpMin);
    return line >= 0 ? (int)line : 0;
}

void PaintEditorDecorations(HDC hdc, int width, int height)
{
    if (!hdc || width <= 0 || height <= 0) return;

    int count = GetLineCountSafe();
    int currentLine = GetCurrentCaretLine();
    if (currentLine < 0) currentLine = 0;
    if (currentLine >= count) currentLine = count - 1;

    COLORREF gutterBg = RGB(247, 247, 247);
    COLORREF separator = RGB(220, 220, 220);
    COLORREF numberColor = RGB(150, 150, 150);
    COLORREF currentNumberColor = RGB(40, 40, 40);
    COLORREF lineColor = RGB(0, 120, 215);
    BYTE lineAlpha = 18;

    // Subtle current-line background in the text area.
    int top = GetLineTop(currentLine);
    if (top >= 0)
    {
        int bottom = 0;
        if (currentLine + 1 < count)
            bottom = GetLineTop(currentLine + 1);
        if (bottom <= top)
            bottom = top + GetLineHeight();
        RECT lineRect = { s_gutterWidth + 1, top, width, bottom };
        RECT clipped = {};
        RECT client = { 0, 0, width, height };
        if (IntersectRect(&clipped, &lineRect, &client))
            FillRectAlpha(hdc, clipped, lineColor, lineAlpha);
    }

    int gutter = s_gutterWidth;
    if (gutter > width) gutter = width;
    if (gutter > 0)
    {
        RECT bg = { 0, 0, gutter, height };
        HBRUSH brush = CreateSolidBrush(gutterBg);
        if (brush)
        {
            FillRect(hdc, &bg, brush);
            DeleteObject(brush);
        }
        if (gutter < width)
        {
            RECT sep = { gutter, 0, gutter + 1, height };
            HBRUSH sepBrush = CreateSolidBrush(separator);
            if (sepBrush)
            {
                FillRect(hdc, &sep, sepBrush);
                DeleteObject(sepBrush);
            }
        }
    }

    int firstVisible = LineFromYWithCount(0, count);
    int lastVisible = LineFromYWithCount(height - 1, count);
    if (firstVisible < 0) firstVisible = 0;
    if (lastVisible >= count) lastVisible = count - 1;
    if (firstVisible > lastVisible) return;

    HFONT hFont = GetEditFont();
    HGDIOBJ oldFont = hFont ? SelectObject(hdc, hFont) : nullptr;
    int oldBk = SetBkMode(hdc, TRANSPARENT);
    COLORREF oldColor = SetTextColor(hdc, numberColor);

    int lineTop = GetLineTop(firstVisible);
    for (int line = firstVisible; line <= lastVisible; ++line)
    {
        int nextTop = (line + 1 < count) ? GetLineTop(line + 1) : -1;
        int lineBottom = nextTop;
        if (lineBottom <= lineTop)
            lineBottom = lineTop + GetLineHeight();
        if (lineTop >= height) break;
        if (lineBottom > 0)
        {
            wchar_t buf[32] = {};
            wsprintfW(buf, L"%d", line + 1);
            RECT r = { 0, lineTop, gutter > 8 ? gutter - 8 : gutter, lineBottom };
            SetTextColor(hdc, line == currentLine ? currentNumberColor : numberColor);
            DrawTextW(hdc, buf, -1, &r, DT_RIGHT | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
        }
        lineTop = nextTop >= 0 ? nextTop : lineBottom;
    }

    SetTextColor(hdc, oldColor);
    SetBkMode(hdc, oldBk);
    if (oldFont) SelectObject(hdc, oldFont);
}

int LineFromYWithCount(int y, int count)
{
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

int LineFromY(int y)
{
    return LineFromYWithCount(y, GetLineCountSafe());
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
    if (!EnsureAlphaSurface()) return;

    DWORD pixel = (DWORD)GetBValue(color) |
                  ((DWORD)GetGValue(color) << 8) |
                  ((DWORD)GetRValue(color) << 16);
    if (!s_alphaHasPixel || s_alphaPixel != pixel)
    {
        memcpy(s_alphaBits, &pixel, sizeof(pixel));
        s_alphaPixel = pixel;
        s_alphaHasPixel = true;
        GdiFlush();
    }
    BLENDFUNCTION bf = {};
    bf.BlendOp = AC_SRC_OVER;
    bf.SourceConstantAlpha = alpha;
    bf.AlphaFormat = 0;
    AlphaBlend(hdc, r.left, r.top, r.right - r.left, r.bottom - r.top,
               s_alphaDc, 0, 0, 1, 1, bf);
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

    FillRectAlpha(hdc, clipped, RGB(0, 120, 215), 64);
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
            // The whole client is painted from an offscreen bitmap in
            // WM_PAINT; erasing directly to the window here would flicker.
            return 1;
        }
        case WM_PAINT:
        {
            PAINTSTRUCT ps = {};
            HDC hdc = BeginPaint(hwnd, &ps);
            if (!hdc)
                return 0;

            // RichEdit only invalidates the text area it scrolled, but the
            // frame below is rendered in full and may change anywhere in the
            // client (gutter line numbers included). Without resetting the
            // paint clip the old pixels outside RichEdit's invalidation stay
            // on screen, leaving overlaid line numbers while scrolling.
            SelectClipRgn(hdc, nullptr);

            RECT rc = {};
            GetClientRect(hwnd, &rc);
            int width = rc.right - rc.left;
            int height = rc.bottom - rc.top;
            if (width <= 0 || height <= 0)
            {
                EndPaint(hwnd, &ps);
                return 0;
            }

            // Render RichEdit, line numbers, the current-line marker and the
            // block selection into one reusable back buffer, then copy the
            // finished frame to the window once.
            RECT local = { 0, 0, width, height };
            const SyntaxTheme& theme = GetSyntaxTheme(DefaultSyntaxThemeIndex());
            HBRUSH bg = CreateSolidBrush(theme.background);
            if (EnsureBackBuffer(hdc, width, height))
            {
                HDC mem = s_backDc;
                if (bg) FillRect(mem, &local, bg);
                CallWindowProcW(s_prevEditProc, hwnd, WM_PRINTCLIENT, (WPARAM)mem,
                                PRF_CLIENT | PRF_ERASEBKGND);
                PaintEditorDecorations(mem, width, height);
                if (s_block.active)
                    PaintBlockOverlay(mem);
                BitBlt(hdc, 0, 0, width, height, mem, 0, 0, SRCCOPY);
            }
            else
            {
                // Fallback if a back buffer could not be allocated: still draw
                // a complete frame directly.
                if (bg) FillRect(hdc, &local, bg);
                CallWindowProcW(s_prevEditProc, hwnd, WM_PRINTCLIENT, (WPARAM)hdc,
                                PRF_CLIENT | PRF_ERASEBKGND);
                PaintEditorDecorations(hdc, width, height);
                if (s_block.active)
                    PaintBlockOverlay(hdc);
            }
            if (bg) DeleteObject(bg);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_VSCROLL:
        case WM_HSCROLL:
        case WM_MOUSEWHEEL:
        {
            // RichEdit invalidates the scrolled area itself. Our WM_PAINT
            // always repaints the full client with the decorations, so an
            // extra InvalidateRect here would only schedule a second repaint
            // per wheel tick / scrollbar step and make scrolling flicker.
            return CallWindowProcW(s_prevEditProc, hwnd, msg, wParam, lParam);
        }
        case WM_SIZE:
        case WM_SETFONT:
        {
            LRESULT res = CallWindowProcW(s_prevEditProc, hwnd, msg, wParam, lParam);
            UpdateEditorGutter();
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
    DestroyBackBuffer();
    DestroyAlphaSurface();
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

void UpdateEditorGutter()
{
    if (!g.hEdit) return;
    int count = GetLineCountSafe();
    int digits = GetLineNumberDigits(count);
    int digitsWidth = MeasureLineNumberWidth(digits);
    int gutterWidth = digitsWidth + 16;
    if (gutterWidth < 28) gutterWidth = 28;
    int leftMargin = gutterWidth + 6;
    if (gutterWidth == s_gutterWidth && leftMargin == s_appliedLeftMargin)
        return;
    s_gutterWidth = gutterWidth;
    s_appliedLeftMargin = leftMargin;
    SendMessageW(g.hEdit, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN,
                 MAKELONG(leftMargin, 6));
    InvalidateRect(g.hEdit, nullptr, FALSE);
}

void RefreshEditorView()
{
    if (g.hEdit)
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
