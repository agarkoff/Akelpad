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
    int anchorX = 0;
    int anchorY = 0;
    int anchorSnapX = 0;
    int curLine = 0;
    int curX = 0;
    int curY = 0;
    int curSnapX = 0;
    int dragMode = 0; // 0 = undecided, 1 = vertical carets, 2 = rectangle
    int previewX = 0;
    bool verticalPreview = false;
};

BlockSelectionState s_block;

struct ColumnCaretState
{
    bool active = false;
    int firstLine = 0;
    int lastLine = 0;
    int x = 0;
};

ColumnCaretState s_carets;
bool s_swallowChar = false;
bool s_inScrollUpdate = false;
WNDPROC s_prevEditProc = nullptr;
HWND s_hGutter = nullptr;
int s_gutterScrollX = -1;
int s_gutterScrollY = -1;

int s_gutterWidth = 0;
int s_appliedLeftMargin = 0;

// Persistent back buffer for WM_PAINT. Creating a compatible bitmap for the
// whole client on every scroll tick is expensive and causes visible stutter.
HDC s_backDc = nullptr;
HBITMAP s_backBmp = nullptr;
HGDIOBJ s_backOldBmp = nullptr;
int s_backWidth = 0;
int s_backHeight = 0;

HDC s_gutterDc = nullptr;
HBITMAP s_gutterBmp = nullptr;
HGDIOBJ s_gutterOldBmp = nullptr;
int s_gutterBmpWidth = 0;
int s_gutterBmpHeight = 0;

bool EnsureGutterBackBuffer(HDC hdc, int width, int height)
{
    if (!s_gutterDc)
        s_gutterDc = CreateCompatibleDC(hdc);
    if (!s_gutterDc)
        return false;
    if (s_gutterBmp && width <= s_gutterBmpWidth && height <= s_gutterBmpHeight)
        return true;
    if (s_gutterBmp)
    {
        if (s_gutterOldBmp)
            SelectObject(s_gutterDc, s_gutterOldBmp);
        DeleteObject(s_gutterBmp);
        s_gutterBmp = nullptr;
        s_gutterOldBmp = nullptr;
    }
    s_gutterBmp = CreateCompatibleBitmap(hdc, width, height);
    if (!s_gutterBmp)
        return false;
    s_gutterOldBmp = SelectObject(s_gutterDc, s_gutterBmp);
    if (!s_gutterOldBmp)
    {
        DeleteObject(s_gutterBmp);
        s_gutterBmp = nullptr;
        return false;
    }
    s_gutterBmpWidth = width;
    s_gutterBmpHeight = height;
    return true;
}

void DestroyGutterBackBuffer()
{
    if (s_gutterDc)
    {
        if (s_gutterBmp)
        {
            if (s_gutterOldBmp)
                SelectObject(s_gutterDc, s_gutterOldBmp);
            DeleteObject(s_gutterBmp);
        }
        DeleteDC(s_gutterDc);
    }
    s_gutterDc = nullptr;
    s_gutterBmp = nullptr;
    s_gutterOldBmp = nullptr;
    s_gutterBmpWidth = 0;
    s_gutterBmpHeight = 0;
}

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

// RichEdit 3.0 pointer form: wParam = POINTL*, lParam = character index.
// Unlike the legacy packed return value this keeps full 32-bit coordinates,
// so lines below the 16-bit pixel limit are handled correctly.
bool GetCharPosition(int charIndex, int& x, int& y)
{
    if (charIndex < 0) return false;
    POINTL pt = { 0, 0 };
    SendMessageW(g.hEdit, EM_POSFROMCHAR,
                 (WPARAM)reinterpret_cast<LONG_PTR>(&pt), (LPARAM)charIndex);
    x = (int)pt.x;
    y = (int)pt.y;
    return true;
}

HFONT GetEditFont();
int GetFontLineHeight();

int GetLineTop(int line)
{
    int start = 0, len = 0;
    if (!GetLineInfo(line, start, len)) return -1;
    int x = 0, y = 0;
    if (!GetCharPosition(start, x, y)) return -1;
    // For the empty line after a trailing CRLF the line's start equals the
    // text length, and RichEdit resolves EM_POSFROMCHAR to the caret at the
    // end of the previous line. That gives both lines the same top, so their
    // numbers are painted on top of each other. Derive the last line's top
    // from the previous line(s) instead.
    if (line > 0)
    {
        int prevStart = 0, prevLen = 0;
        if (GetLineInfo(line - 1, prevStart, prevLen))
        {
            int prevX = 0, prevY = 0;
            if (GetCharPosition(prevStart, prevX, prevY) && y <= prevY)
            {
                int spacing = GetFontLineHeight();
                if (line > 1)
                {
                    int ppStart = 0, ppLen = 0;
                    int ppX = 0, ppY = 0;
                    if (GetLineInfo(line - 2, ppStart, ppLen) &&
                        GetCharPosition(ppStart, ppX, ppY) && prevY > ppY)
                        spacing = prevY - ppY;
                }
                y = prevY + spacing;
            }
        }
    }
    return y;
}

HFONT GetEditFont()
{
    if (g.hFont) return g.hFont;
    return (HFONT)SendMessageW(g.hEdit, WM_GETFONT, 0, 0);
}

// Line height taken from the editor font metrics only (no RichEdit line
// queries), safe to call from GetLineTop.
int GetFontLineHeight()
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
    return height > 0 ? height : 16;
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
    int height = GetFontLineHeight();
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
    return GetCaretLineIndex();
}

void PaintGutter(HDC hdc, int width, int height)
{
    if (!hdc || width <= 0 || height <= 0) return;
    if (!g.hEdit || !IsWindow(g.hEdit)) return;

    int count = GetLineCountSafe();
    int currentLine = GetCurrentCaretLine();
    if (currentLine < 0) currentLine = 0;
    if (currentLine >= count) currentLine = count - 1;

    COLORREF gutterBg = RGB(247, 247, 247);
    COLORREF separator = RGB(220, 220, 220);
    COLORREF numberColor = RGB(150, 150, 150);
    COLORREF currentNumberColor = RGB(40, 40, 40);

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

    SCROLLINFO si = {};
    si.cbSize = sizeof(si);
    si.fMask = SIF_POS;
    if (GetScrollInfo(g.hEdit, SB_HORZ, &si))
        s_gutterScrollX = si.nPos;
    si.fMask = SIF_POS;
    if (GetScrollInfo(g.hEdit, SB_VERT, &si))
        s_gutterScrollY = si.nPos;
}

void SyncGutterWithScroll()
{
    if (!s_hGutter || !IsWindow(s_hGutter) || !g.hEdit || !IsWindow(g.hEdit)) return;
    SCROLLINFO si = {};
    si.cbSize = sizeof(si);
    si.fMask = SIF_POS;
    int x = -1, y = -1;
    if (GetScrollInfo(g.hEdit, SB_HORZ, &si)) x = si.nPos;
    si.fMask = SIF_POS;
    if (GetScrollInfo(g.hEdit, SB_VERT, &si)) y = si.nPos;
    if (x != s_gutterScrollX || y != s_gutterScrollY)
        InvalidateRect(s_hGutter, nullptr, FALSE);
}

void PaintEditorDecorations(HDC hdc, int width, int height)
{
    if (!hdc || width <= 0 || height <= 0) return;

    int count = GetLineCountSafe();
    int currentLine = GetCurrentCaretLine();
    if (currentLine < 0) currentLine = 0;
    if (currentLine >= count) currentLine = count - 1;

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
    left = s_block.anchorSnapX < s_block.curSnapX ? s_block.anchorSnapX : s_block.curSnapX;
    right = s_block.anchorSnapX > s_block.curSnapX ? s_block.anchorSnapX : s_block.curSnapX;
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

void PaintCaretColumn(HDC hdc, int firstLine, int lastLine, int x)
{
    if (!hdc) return;
    int count = GetLineCountSafe();
    if (firstLine > lastLine)
    {
        int tmp = firstLine;
        firstLine = lastLine;
        lastLine = tmp;
    }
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

    if (x < rc.left) x = rc.left;
    if (x + 2 > rc.right) return;

    HBRUSH brush = CreateSolidBrush(RGB(0, 120, 215));
    if (!brush) return;
    for (int line = drawFirst; line <= drawLast; ++line)
    {
        int top = GetLineTop(line);
        if (top < 0) continue;
        int bottom = (line + 1 < count) ? GetLineTop(line + 1) : top + GetLineHeight();
        if (bottom <= top)
            bottom = top + GetLineHeight();
        RECT bar = { x, top, x + 2, bottom };
        RECT clipped = {};
        if (IntersectRect(&clipped, &bar, &rc))
            FillRect(hdc, &clipped, brush);
    }
    DeleteObject(brush);
}

void SnapXAtLine(int line, int x, int& boundaryX, int& charOffset)
{
    int cellLeft = x, cellRight = x + GetSpaceWidth(), cellOffset = 0;
    GetCellAtX(line, x, cellLeft, cellRight, cellOffset);
    if (x - cellLeft > cellRight - x)
    {
        boundaryX = cellRight;
        charOffset = cellOffset + 1;
    }
    else
    {
        boundaryX = cellLeft;
        charOffset = cellOffset;
    }
}

void PaintColumnCarets(HDC hdc)
{
    if (!s_carets.active || !hdc) return;
    PaintCaretColumn(hdc, s_carets.firstLine, s_carets.lastLine, s_carets.x);
}

void PaintVerticalDragPreview(HDC hdc)
{
    if (!s_block.active || !s_block.verticalPreview || !hdc) return;
    PaintCaretColumn(hdc, s_block.anchorLine, s_block.curLine, s_block.previewX);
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

int MeasureTextWidth(const std::wstring& text)
{
    if (text.empty()) return 0;
    int width = 0;
    HDC hdc = GetDC(g.hEdit);
    if (hdc)
    {
        HFONT hFont = GetEditFont();
        HGDIOBJ old = hFont ? SelectObject(hdc, hFont) : nullptr;
        SIZE size = {};
        if (GetTextExtentPoint32W(hdc, text.c_str(), (int)text.size(), &size) && size.cx > 0)
            width = (int)size.cx;
        if (old) SelectObject(hdc, old);
        ReleaseDC(g.hEdit, hdc);
    }
    if (width <= 0)
        width = (int)text.size() * GetSpaceWidth();
    return width;
}

// Finds the character offset in a line where insertion at horizontal pixel x
// should happen.  padSpaces receives the number of virtual spaces needed when
// x is to the right of the end of the line.
int GetInsertOffsetAtX(int line, int x, int& padSpaces)
{
    padSpaces = 0;
    int start = 0, len = 0;
    if (!GetLineInfo(line, start, len)) return 0;

    auto XAt = [&](int offset) -> int
    {
        return CharOffsetFromLineStart(start, offset);
    };
    int spaceWidth = GetSpaceWidth();
    int startX = XAt(0);
    int endX = XAt(len);
    if (len <= 0) endX = startX;

    if (x <= startX) return 0;
    if (x >= endX)
    {
        int delta = x - endX;
        padSpaces = (delta + spaceWidth / 2) / spaceWidth;
        if (padSpaces < 0) padSpaces = 0;
        return len;
    }

    int lo = 0, hi = len;
    while (lo < hi)
    {
        int mid = lo + (hi - lo) / 2;
        if (XAt(mid) >= x) hi = mid;
        else lo = mid + 1;
    }
    return lo;
}

struct ColumnEditInfo
{
    int deleteStart = 0;
    int deleteEnd = 0;
    int insertOffset = 0;
    int padLeft = 0;
};

struct PendingLineEdit
{
    ColumnEditInfo info;
    std::wstring text;
};

// Describes how one line is replaced inside the block rectangle [left, right).
ColumnEditInfo GetColumnEditInfo(int line, int left, int right)
{
    ColumnEditInfo info;
    int start = 0, len = 0;
    if (!GetLineInfo(line, start, len))
        return info;

    auto XAt = [&](int offset) -> int
    {
        return CharOffsetFromLineStart(start, offset);
    };
    int spaceWidth = GetSpaceWidth();
    int endX = XAt(len);
    if (len <= 0) endX = XAt(0);

    LineSelection sel = GetLineSelection(line, left, right);
    if (sel.absEnd > sel.absStart)
    {
        info.deleteStart = sel.absStart;
        info.deleteEnd = sel.absEnd;
        info.insertOffset = sel.absStart - start;
        info.padLeft = 0;
        return info;
    }

    if (left >= endX)
    {
        info.deleteStart = start + len;
        info.deleteEnd = start + len;
        info.insertOffset = len;
        int padPx = left - endX;
        info.padLeft = (padPx + spaceWidth / 2) / spaceWidth;
        if (info.padLeft < 0) info.padLeft = 0;
        return info;
    }

    int pad = 0;
    int offset = GetInsertOffsetAtX(line, left, pad);
    info.deleteStart = start + offset;
    info.deleteEnd = start + offset;
    info.insertOffset = offset;
    info.padLeft = pad;
    return info;
}

std::wstring MakeColumnReplacement(const ColumnEditInfo& info, const std::wstring& text)
{
    std::wstring replacement;
    if (info.padLeft > 0)
        replacement.assign((size_t)info.padLeft, L' ');
    replacement += text;
    return replacement;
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

bool GetClipboardText(std::wstring& text)
{
    text.clear();
    if (!OpenClipboard(g.hMain))
        return false;
    HANDLE data = GetClipboardData(CF_UNICODETEXT);
    if (!data)
    {
        CloseClipboard();
        return false;
    }
    const wchar_t* src = (const wchar_t*)GlobalLock(data);
    if (src)
    {
        text = src;
        GlobalUnlock(data);
    }
    CloseClipboard();
    return true;
}

std::vector<std::wstring> SplitClipboardLines(const std::wstring& text)
{
    std::vector<std::wstring> lines;
    std::wstring cur;
    for (size_t i = 0; i < text.size(); ++i)
    {
        wchar_t c = text[i];
        if (c == L'\r' || c == L'\n')
        {
            if (c == L'\r' && i + 1 < text.size() && text[i + 1] == L'\n')
                ++i;
            lines.push_back(cur);
            cur.clear();
        }
        else
        {
            cur.push_back(c);
        }
    }
    lines.push_back(cur);
    if (lines.size() > 1 && lines.back().empty() && !text.empty() &&
        (text.back() == L'\r' || text.back() == L'\n'))
        lines.pop_back();
    return lines;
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
    s_block.dragMode = 0;
    s_block.verticalPreview = false;
    if (g.hEdit && GetCapture() == g.hEdit)
        ReleaseCapture();
    if (repaint && g.hEdit)
        InvalidateRect(g.hEdit, nullptr, FALSE);
}

void ClearColumnCaretsInternal(bool repaint)
{
    if (!s_carets.active) return;
    s_carets = ColumnCaretState();
    if (repaint && g.hEdit)
        InvalidateRect(g.hEdit, nullptr, FALSE);
}

bool ApplyPendingEdits(const std::vector<PendingLineEdit>& edits)
{
    struct Op
    {
        int start;
        int end;
        std::wstring replacement;
    };
    std::vector<Op> ops;
    ops.reserve(edits.size());
    for (const PendingLineEdit& edit : edits)
    {
        std::wstring replacement = MakeColumnReplacement(edit.info, edit.text);
        if (replacement.empty() && edit.info.deleteEnd <= edit.info.deleteStart)
            continue;
        Op op;
        op.start = edit.info.deleteStart;
        op.end = edit.info.deleteEnd;
        if (op.end < op.start) op.end = op.start;
        op.replacement = std::move(replacement);
        ops.push_back(std::move(op));
    }
    if (ops.empty()) return false;

    std::sort(ops.begin(), ops.end(), [](const Op& a, const Op& b)
    {
        if (a.start != b.start) return a.start < b.start;
        return a.end < b.end;
    });

    int spanStart = ops.front().start;
    int spanEnd = ops.back().end;
    for (const Op& op : ops)
    {
        if (op.start < spanStart) spanStart = op.start;
        if (op.end > spanEnd) spanEnd = op.end;
    }

    std::wstring original;
    if (spanEnd > spanStart)
    {
        original.resize((size_t)(spanEnd - spanStart), L'\0');
        TEXTRANGEW tr = {};
        tr.chrg.cpMin = spanStart;
        tr.chrg.cpMax = spanEnd;
        tr.lpstrText = original.data();
        LRESULT got = SendMessageW(g.hEdit, EM_GETTEXTRANGE, 0, (LPARAM)&tr);
        if (got < 0) got = 0;
        if ((size_t)got < original.size())
            original.resize((size_t)got);
        else if ((size_t)got > original.size())
            original.resize((size_t)got);
    }

    std::wstring replacement;
    replacement.reserve(original.size() + 64);
    int cursor = spanStart;
    for (const Op& op : ops)
    {
        if (op.start < cursor) continue;
        if (op.start > cursor)
        {
            size_t from = (size_t)(cursor - spanStart);
            size_t count = (size_t)(op.start - cursor);
            if (from < original.size())
            {
                if (from + count > original.size())
                    count = original.size() - from;
                replacement.append(original, from, count);
            }
            cursor = op.start;
        }
        replacement += op.replacement;
        if (op.end > cursor)
            cursor = op.end;
    }
    if (cursor < spanEnd)
    {
        size_t from = (size_t)(cursor - spanStart);
        if (from < original.size())
            replacement.append(original, from, original.size() - from);
    }

    g.suppressChange = true;
    SendMessageW(g.hEdit, WM_SETREDRAW, FALSE, 0);
    CHARRANGE cr = { spanStart, spanEnd };
    SendMessageW(g.hEdit, EM_EXSETSEL, 0, (LPARAM)&cr);
    SendMessageW(g.hEdit, EM_REPLACESEL, TRUE, (LPARAM)replacement.c_str());
    SendMessageW(g.hEdit, WM_SETREDRAW, TRUE, 0);
    g.suppressChange = false;
    return true;
}

int CharOffsetToClientX(int line, int offset)
{
    int start = 0, len = 0;
    if (!GetLineInfo(line, start, len)) return 0;
    if (offset < 0) offset = 0;
    if (offset > len) offset = len;
    int x = 0, y = 0;
    GetCharPosition(start + offset, x, y);
    return x;
}

void FinishedColumnEdit(bool changed)
{
    if (changed)
    {
        SetDocumentModified(true);
        UpdateStatus();
        ScheduleHighlight();
    }
    if (g.hEdit)
        InvalidateRect(g.hEdit, nullptr, FALSE);
}

void ReplaceBlockWithText(const std::wstring& text)
{
    if (!s_block.active) return;
    int firstLine = 0, lastLine = 0, left = 0, right = 0;
    GetNormalizedRect(firstLine, lastLine, left, right);
    int count = GetLineCountSafe();
    if (firstLine < 0) firstLine = 0;
    if (lastLine >= count) lastLine = count - 1;
    if (firstLine > lastLine) return;

    std::vector<PendingLineEdit> edits;
    edits.reserve((size_t)(lastLine - firstLine + 1));
    for (int line = firstLine; line <= lastLine; ++line)
    {
        PendingLineEdit edit;
        edit.info = GetColumnEditInfo(line, left, right);
        edit.text = text;
        edits.push_back(edit);
    }

    s_block.active = false;
    s_block.dragging = false;
    if (GetCapture() == g.hEdit)
        ReleaseCapture();
    ClearColumnCaretsInternal(false);

    bool changed = ApplyPendingEdits(edits);
    if (changed && !edits.empty())
    {
        int newOffset = edits.front().info.insertOffset + edits.front().info.padLeft +
                        (int)text.size();
        int newX = CharOffsetToClientX(firstLine, newOffset);
        s_carets.active = true;
        s_carets.firstLine = firstLine;
        s_carets.lastLine = lastLine;
        s_carets.x = newX;
    }
    FinishedColumnEdit(changed);
}

void ColumnInsertText(const std::wstring& text)
{
    if (!s_carets.active || text.empty()) return;
    int count = GetLineCountSafe();
    int firstLine = s_carets.firstLine < s_carets.lastLine ? s_carets.firstLine : s_carets.lastLine;
    int lastLine = s_carets.firstLine > s_carets.lastLine ? s_carets.firstLine : s_carets.lastLine;
    if (firstLine < 0) firstLine = 0;
    if (lastLine >= count) lastLine = count - 1;
    if (firstLine > lastLine) return;

    std::vector<PendingLineEdit> edits;
    edits.reserve((size_t)(lastLine - firstLine + 1));
    for (int line = firstLine; line <= lastLine; ++line)
    {
        int start = 0, len = 0;
        if (!GetLineInfo(line, start, len)) continue;
        PendingLineEdit edit;
        int pad = 0;
        int offset = GetInsertOffsetAtX(line, s_carets.x, pad);
        edit.info.deleteStart = start + offset;
        edit.info.deleteEnd = start + offset;
        edit.info.insertOffset = offset;
        edit.info.padLeft = pad;
        edit.text = text;
        edits.push_back(edit);
    }

    bool changed = ApplyPendingEdits(edits);
    if (changed && !edits.empty())
    {
        int newOffset = edits.front().info.insertOffset + edits.front().info.padLeft +
                        (int)text.size();
        s_carets.x = CharOffsetToClientX(firstLine, newOffset);
    }
    FinishedColumnEdit(changed);
}

void ColumnBackspaceText()
{
    if (!s_carets.active) return;
    int count = GetLineCountSafe();
    int firstLine = s_carets.firstLine < s_carets.lastLine ? s_carets.firstLine : s_carets.lastLine;
    int lastLine = s_carets.firstLine > s_carets.lastLine ? s_carets.firstLine : s_carets.lastLine;
    if (firstLine < 0) firstLine = 0;
    if (lastLine >= count) lastLine = count - 1;
    if (firstLine > lastLine) return;

    std::vector<PendingLineEdit> edits;
    bool gotNewX = false;
    int newX = s_carets.x;
    for (int line = firstLine; line <= lastLine; ++line)
    {
        int start = 0, len = 0;
        if (!GetLineInfo(line, start, len)) continue;
        int pad = 0;
        int offset = GetInsertOffsetAtX(line, s_carets.x, pad);
        if (pad > 0) continue; // caret is beyond the end of this line
        if (offset > 0)
        {
            int abs = start + offset - 1;
            PendingLineEdit edit;
            edit.info.deleteStart = abs;
            edit.info.deleteEnd = abs + 1;
            edits.push_back(edit);
            if (!gotNewX)
            {
                int cx = 0, cy = 0;
                GetCharPosition(abs, cx, cy);
                newX = cx;
                gotNewX = true;
            }
        }
        else if (!gotNewX)
        {
            int cx = 0, cy = 0;
            GetCharPosition(start, cx, cy);
            newX = cx;
            gotNewX = true;
        }
    }

    bool changed = ApplyPendingEdits(edits);
    if (changed)
        s_carets.x = newX;
    FinishedColumnEdit(changed);
}

void ColumnDeleteText()
{
    if (!s_carets.active) return;
    int count = GetLineCountSafe();
    int firstLine = s_carets.firstLine < s_carets.lastLine ? s_carets.firstLine : s_carets.lastLine;
    int lastLine = s_carets.firstLine > s_carets.lastLine ? s_carets.firstLine : s_carets.lastLine;
    if (firstLine < 0) firstLine = 0;
    if (lastLine >= count) lastLine = count - 1;
    if (firstLine > lastLine) return;

    std::vector<PendingLineEdit> edits;
    for (int line = firstLine; line <= lastLine; ++line)
    {
        int start = 0, len = 0;
        if (!GetLineInfo(line, start, len)) continue;
        int pad = 0;
        int offset = GetInsertOffsetAtX(line, s_carets.x, pad);
        if (pad > 0) continue;
        if (offset < len)
        {
            PendingLineEdit edit;
            edit.info.deleteStart = start + offset;
            edit.info.deleteEnd = start + offset + 1;
            edits.push_back(edit);
        }
    }

    bool changed = ApplyPendingEdits(edits);
    FinishedColumnEdit(changed);
}

bool HandleColumnShortcut(HWND hwnd, WPARAM key)
{
    bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    bool alt = (GetKeyState(VK_LMENU) & 0x8000) != 0;
    if (!ctrl || !shift || !alt) return false;
    if (key != VK_UP && key != VK_DOWN) return false;

    int delta = (key == VK_DOWN) ? 1 : -1;
    int count = GetLineCountSafe();

    if (s_block.active)
    {
        int newLine = s_block.curLine + delta;
        if (newLine < 0) newLine = 0;
        if (newLine >= count) newLine = count - 1;
        if (newLine == s_block.curLine) return true;

        int firstLine = 0, lastLine = 0, left = 0, right = 0;
        GetNormalizedRect(firstLine, lastLine, left, right);
        bool curOnRight = s_block.curSnapX >= s_block.anchorSnapX;
        int targetX = curOnRight ? right : left;
        int snapX = targetX, snapOffset = 0;
        SnapXAtLine(newLine, targetX, snapX, snapOffset);
        s_block.curLine = newLine;
        s_block.curSnapX = snapX;
        InvalidateRect(hwnd, nullptr, FALSE);
        return true;
    }

    if (s_carets.active)
    {
        if (delta > 0)
        {
            if (s_carets.lastLine + 1 < count)
                s_carets.lastLine++;
        }
        else
        {
            if (s_carets.firstLine - 1 >= 0)
                s_carets.firstLine--;
        }
        InvalidateRect(hwnd, nullptr, FALSE);
        return true;
    }

    CHARRANGE cr = {};
    SendMessageW(g.hEdit, EM_EXGETSEL, 0, (LPARAM)&cr);
    int line = (int)SendMessageW(g.hEdit, EM_EXLINEFROMCHAR, 0, cr.cpMin);
    if (line < 0) line = 0;
    if (line >= count) line = count - 1;
    int target = line + delta;
    if (target < 0) target = 0;
    if (target >= count) target = count - 1;
    if (target == line) return true;

    int start = 0, len = 0;
    if (!GetLineInfo(line, start, len)) return true;
    int offset = cr.cpMin - start;
    if (offset < 0) offset = 0;
    if (offset > len) offset = len;
    int x = CharOffsetToClientX(line, offset);

    // Collapse the normal selection before activating column carets so the
    // resulting EN_SELCHANGE notification does not clear the new state.
    g.suppressChange = true;
    CHARRANGE collapsed = { cr.cpMin, cr.cpMin };
    SendMessageW(g.hEdit, EM_EXSETSEL, 0, (LPARAM)&collapsed);
    g.suppressChange = false;

    ClearColumnCaretsInternal(false);
    s_carets.active = true;
    s_carets.firstLine = line < target ? line : target;
    s_carets.lastLine = line > target ? line : target;
    s_carets.x = x;
    InvalidateRect(hwnd, nullptr, FALSE);
    return true;
}

void DeleteBlockTextInternal()
{
    if (!s_block.active) return;
    int firstLine = 0, lastLine = 0, left = 0, right = 0;
    GetNormalizedRect(firstLine, lastLine, left, right);
    int count = GetLineCountSafe();
    if (firstLine < 0) firstLine = 0;
    if (lastLine >= count) lastLine = count - 1;

    std::vector<PendingLineEdit> edits;
    for (int line = firstLine; line <= lastLine; ++line)
    {
        LineSelection sel = GetLineSelection(line, left, right);
        if (sel.absEnd > sel.absStart)
        {
            PendingLineEdit edit;
            edit.info.deleteStart = sel.absStart;
            edit.info.deleteEnd = sel.absEnd;
            edits.push_back(edit);
        }
    }
    if (edits.empty())
        return;

    s_block.active = false;
    s_block.dragging = false;
    if (GetCapture() == g.hEdit)
        ReleaseCapture();
    ClearColumnCaretsInternal(false);

    bool changed = ApplyPendingEdits(edits);
    if (changed)
    {
        // Keep the vertical cursor column after deleting a rectangular
        // selection, so repeated Delete/typing continues across the lines.
        s_carets.active = true;
        s_carets.firstLine = firstLine;
        s_carets.lastLine = lastLine;
        s_carets.x = left;
    }
    FinishedColumnEdit(changed);
}

void StartBlockDrag(HWND hwnd, int x, int y)
{
    if (s_block.active || s_block.dragging)
        ClearBlockInternal(false);
    ClearColumnCaretsInternal(false);

    int line = LineFromClientY(y);
    int snapX = x, snapOffset = 0;
    SnapXAtLine(line, x, snapX, snapOffset);

    // Collapse the normal RichEdit selection while block selection is not yet
    // marked active, so EN_SELCHANGE does not immediately clear it.
    CollapseSelectionAtCell(line, snapOffset);

    s_block.anchorLine = line;
    s_block.anchorX = x;
    s_block.anchorY = y;
    s_block.anchorSnapX = snapX;
    s_block.curLine = line;
    s_block.curX = x;
    s_block.curY = y;
    s_block.curSnapX = snapX;
    s_block.dragMode = 0;
    s_block.previewX = snapX;
    s_block.verticalPreview = false;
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
    int snapX = x, snapOffset = 0;
    SnapXAtLine(line, x, snapX, snapOffset);

    int oldLine = s_block.curLine;
    int oldSnapX = s_block.curSnapX;
    int oldMode = s_block.dragMode;
    int oldPreviewX = s_block.previewX;
    bool oldPreview = s_block.verticalPreview;

    s_block.curX = x;
    s_block.curY = y;
    s_block.curSnapX = snapX;

    {
        int dx = x >= s_block.anchorX ? x - s_block.anchorX : s_block.anchorX - x;
        int dy = y >= s_block.anchorY ? y - s_block.anchorY : s_block.anchorY - y;
        int halfColumn = GetSpaceWidth() / 2;
        if (halfColumn < 1) halfColumn = 1;
        bool snapChanged = snapX != s_block.anchorSnapX;

        if (s_block.dragMode == 0 && (dx > 3 || dy > 3))
        {
            if (snapChanged && dx >= halfColumn)
                s_block.dragMode = 2;
            else if (dy > 3)
                s_block.dragMode = 1;
        }
        else if (s_block.dragMode == 1)
        {
            // Crossing into another column starts a rectangular selection.
            if (snapChanged && dx >= halfColumn)
                s_block.dragMode = 2;
        }
        else if (s_block.dragMode == 2)
        {
            // Returning to the original column brings the vertical carets back.
            if (!snapChanged && (line != s_block.anchorLine || dy > 3))
                s_block.dragMode = 1;
        }
    }

    if (s_block.dragMode == 1)
    {
        s_block.curLine = line;
        s_block.verticalPreview = true;
        s_block.previewX = s_block.anchorSnapX;
    }
    else
    {
        s_block.curLine = line;
        s_block.verticalPreview = false;
    }

    bool changed = line != oldLine || oldMode != s_block.dragMode ||
                   oldPreview != s_block.verticalPreview;
    if (s_block.dragMode != 1)
        changed = changed || snapX != oldSnapX;
    if (s_block.verticalPreview && oldPreviewX != s_block.previewX)
        changed = true;
    if (!changed)
        return;
    InvalidateRect(g.hEdit, nullptr, FALSE);
}

void UpdateGutterWindow()
{
    if (!s_hGutter || !g.hEdit || !g.hMain || !IsWindow(s_hGutter)) return;
    RECT client = {};
    GetClientRect(g.hEdit, &client);
    POINT origin = { 0, 0 };
    MapWindowPoints(g.hEdit, g.hMain, &origin, 1);
    int width = s_gutterWidth + 1;
    int height = client.bottom - client.top;
    SetWindowPos(s_hGutter, HWND_TOP, origin.x, origin.y, width, height, SWP_NOACTIVATE);
}

LRESULT CALLBACK GutterWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg)
    {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT:
        {
            PAINTSTRUCT ps = {};
            HDC hdc = BeginPaint(hwnd, &ps);
            if (!hdc)
                return 0;
            RECT rc = {};
            GetClientRect(hwnd, &rc);
            int width = rc.right - rc.left;
            int height = rc.bottom - rc.top;
            if (width > 0 && height > 0)
            {
                if (EnsureGutterBackBuffer(hdc, width, height))
                {
                    PaintGutter(s_gutterDc, width, height);
                    BitBlt(hdc, 0, 0, width, height, s_gutterDc, 0, 0, SRCCOPY);
                }
                else
                {
                    PaintGutter(hdc, width, height);
                }
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_LBUTTONDOWN:
        case WM_LBUTTONUP:
        case WM_LBUTTONDBLCLK:
        case WM_MOUSEMOVE:
        case WM_RBUTTONDOWN:
        case WM_RBUTTONUP:
        case WM_RBUTTONDBLCLK:
        case WM_MOUSEWHEEL:
        case WM_MOUSEHWHEEL:
        {
            if (g.hEdit && IsWindow(g.hEdit))
            {
                if (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK || msg == WM_RBUTTONDOWN)
                    SetFocus(g.hEdit);
                return SendMessageW(g.hEdit, msg, wParam, lParam);
            }
            break;
        }
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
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
            if (s_carets.active)
                ClearColumnCaretsInternal(true);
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

                // A vertical Alt-drag inside one column creates a column of
                // insertion carets instead of a one-cell-wide selection.
                bool makeColumnCarets = s_block.dragMode == 1;
                int caretX = s_block.previewX;
                int firstLine = s_block.anchorLine < s_block.curLine ?
                                s_block.anchorLine : s_block.curLine;
                int lastLine = s_block.anchorLine > s_block.curLine ?
                               s_block.anchorLine : s_block.curLine;
                bool hasRectangle = !makeColumnCarets && s_block.curSnapX != s_block.anchorSnapX;

                s_block.dragging = false;
                s_block.dragMode = 0;
                s_block.verticalPreview = false;
                if (GetCapture() == hwnd)
                    ReleaseCapture();
                if (makeColumnCarets)
                {
                    int count = GetLineCountSafe();
                    if (firstLine < 0) firstLine = 0;
                    if (lastLine >= count) lastLine = count - 1;
                    s_block.active = false;
                    ClearColumnCaretsInternal(false);
                    s_carets.active = true;
                    s_carets.firstLine = firstLine;
                    s_carets.lastLine = lastLine;
                    s_carets.x = caretX;
                }
                else if (!hasRectangle)
                {
                    // Alt-click without horizontal movement is just a caret
                    // placement, not an invisible zero-width block.
                    s_block.active = false;
                }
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
        case WM_SYSKEYDOWN:
        case WM_KEYDOWN:
        {
            if (HandleColumnShortcut(hwnd, wParam))
            {
                s_block.suppressAltUp = true;
                return 0;
            }
            if (msg == WM_SYSKEYDOWN)
                break;
            if (!s_block.active && !s_carets.active)
                break;

            bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
            bool alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
            bool modifierOnly =
                wParam == VK_SHIFT || wParam == VK_LSHIFT || wParam == VK_RSHIFT ||
                wParam == VK_CONTROL || wParam == VK_LCONTROL || wParam == VK_RCONTROL ||
                wParam == VK_MENU || wParam == VK_LMENU || wParam == VK_RMENU ||
                wParam == VK_LWIN || wParam == VK_RWIN ||
                wParam == VK_CAPITAL || wParam == VK_NUMLOCK || wParam == VK_SCROLL;
            if (modifierOnly)
                break;

            bool clearKey =
                wParam == VK_LEFT || wParam == VK_RIGHT || wParam == VK_UP || wParam == VK_DOWN ||
                wParam == VK_HOME || wParam == VK_END || wParam == VK_PRIOR || wParam == VK_NEXT ||
                wParam == VK_INSERT || wParam == VK_ESCAPE || wParam == VK_TAB || wParam == VK_RETURN ||
                (wParam >= VK_F1 && wParam <= VK_F24);

            if (s_block.active)
            {
                if (wParam == VK_DELETE)
                {
                    DeleteBlockTextInternal();
                    return 0;
                }
                if (wParam == VK_BACK)
                {
                    DeleteBlockTextInternal();
                    s_swallowChar = true;
                    return 0;
                }
                if (!ctrl && !alt && !clearKey)
                    break; // printable character: handled in WM_CHAR
                ClearBlockInternal(true);
                break;
            }

            if (s_carets.active)
            {
                if (wParam == VK_DELETE)
                {
                    ColumnDeleteText();
                    return 0;
                }
                if (wParam == VK_BACK)
                {
                    ColumnBackspaceText();
                    s_swallowChar = true;
                    return 0;
                }
                if (!ctrl && !alt && !clearKey)
                    break; // printable character: handled in WM_CHAR
                ClearColumnCaretsInternal(true);
                break;
            }
            break;
        }
        case WM_CHAR:
        {
            if (s_swallowChar)
            {
                s_swallowChar = false;
                return 0;
            }
            if (wParam < 0x20 || wParam == 0x7F)
            {
                if (s_block.active)
                    ClearBlockInternal(true);
                if (s_carets.active)
                    ClearColumnCaretsInternal(true);
                break;
            }
            wchar_t ch = (wchar_t)wParam;
            if (s_block.active)
            {
                ReplaceBlockWithText(std::wstring(1, ch));
                return 0;
            }
            if (s_carets.active)
            {
                ColumnInsertText(std::wstring(1, ch));
                return 0;
            }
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
            if (s_inScrollUpdate)
            {
                // RichEdit scrolls by bit-blitting the client itself and may
                // repaint synchronously while handling a scroll message, before
                // it finishes moving the pixels. Skip that intermediate frame;
                // the scroll handler invalidates the whole client afterwards so
                // a single correct frame is rendered from the back buffer.
                PAINTSTRUCT skip = {};
                HDC skipDc = BeginPaint(hwnd, &skip);
                if (skipDc)
                    EndPaint(hwnd, &skip);
                return 0;
            }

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
                {
                    if (s_block.verticalPreview)
                        PaintVerticalDragPreview(mem);
                    else
                        PaintBlockOverlay(mem);
                }
                if (s_carets.active)
                    PaintColumnCarets(mem);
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
                {
                    if (s_block.verticalPreview)
                        PaintVerticalDragPreview(hdc);
                    else
                        PaintBlockOverlay(hdc);
                }
                if (s_carets.active)
                    PaintColumnCarets(hdc);
            }
            if (bg) DeleteObject(bg);
            SyncGutterWithScroll();
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_VSCROLL:
        case WM_HSCROLL:
        case WM_MOUSEWHEEL:
        case WM_MOUSEHWHEEL:
        {
            // RichEdit scrolls by bit-blitting its own client pixels. The
            // gutter lives in a separate clipped sibling window, so the
            // scrolled pixels never include line numbers; skip RichEdit's
            // intermediate paint and render one clean frame afterwards.
            s_inScrollUpdate = true;
            LRESULT res = CallWindowProcW(s_prevEditProc, hwnd, msg, wParam, lParam);
            s_inScrollUpdate = false;
            if (s_hGutter && IsWindow(s_hGutter))
            {
                RedrawWindow(s_hGutter, nullptr, nullptr,
                             RDW_INVALIDATE | RDW_UPDATENOW | RDW_NOERASE);
            }
            RedrawWindow(hwnd, nullptr, nullptr,
                         RDW_INVALIDATE | RDW_UPDATENOW | RDW_NOERASE);
            return res;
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

// Zero-based index of the line containing the caret. RichEdit maps the
// position at the end of text (right after a trailing line break) to the
// previous line, while drawing the caret on the empty last line; advance to
// the line that actually starts at that offset.
int GetCaretLineIndex()
{
    if (!g.hEdit) return 0;
    CHARRANGE cr = {};
    SendMessageW(g.hEdit, EM_EXGETSEL, 0, (LPARAM)&cr);
    long cpMin = cr.cpMin < 0 ? 0 : cr.cpMin;
    LRESULT line = SendMessageW(g.hEdit, EM_EXLINEFROMCHAR, 0, (LPARAM)cpMin);
    if (line < 0) line = 0;
    int count = GetLineCountSafe();
    while ((int)line + 1 < count)
    {
        LRESULT next = SendMessageW(g.hEdit, EM_LINEINDEX, (WPARAM)((int)line + 1), 0);
        if (next < 0 || (long)next > cpMin) break;
        ++line;
    }
    if (line >= count) line = count - 1;
    return (int)line;
}

void InitBlockSelection()
{
    if (!g.hEdit || s_prevEditProc) return;
    s_block = BlockSelectionState();
    s_carets = ColumnCaretState();
    s_swallowChar = false;
    s_inScrollUpdate = false;
    s_gutterScrollX = -1;
    s_gutterScrollY = -1;

    // The gutter is a separate child window layered over the editor's left
    // margin. With WS_CLIPSIBLINGS on the editor, RichEdit's scroll bit-blits
    // are clipped away from the gutter, so line numbers can never be shifted
    // or duplicated by scrolling.
    LONG_PTR style = GetWindowLongPtrW(g.hEdit, GWL_STYLE);
    SetWindowLongPtrW(g.hEdit, GWL_STYLE, style | WS_CLIPSIBLINGS);

    WNDCLASSW gutterClass = {};
    gutterClass.style = CS_HREDRAW | CS_VREDRAW;
    gutterClass.lpfnWndProc = GutterWndProc;
    gutterClass.hInstance = GetModuleHandleW(nullptr);
    gutterClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    gutterClass.lpszClassName = L"myAkelPadGutter";
    RegisterClassW(&gutterClass);

    if (g.hMain)
    {
        s_hGutter = CreateWindowExW(0, L"myAkelPadGutter", L"",
            WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS,
            0, 0, 0, 0, g.hMain, nullptr, GetModuleHandleW(nullptr), nullptr);
    }

    LONG_PTR prev = SetWindowLongPtrW(g.hEdit, GWLP_WNDPROC, (LONG_PTR)BlockEditProc);
    s_prevEditProc = (WNDPROC)prev;
}

void ShutdownBlockSelection()
{
    s_block = BlockSelectionState();
    s_carets = ColumnCaretState();
    s_swallowChar = false;
    s_inScrollUpdate = false;
    s_gutterScrollX = -1;
    s_gutterScrollY = -1;
    if (s_hGutter && IsWindow(s_hGutter))
        DestroyWindow(s_hGutter);
    s_hGutter = nullptr;
    if (g.hEdit && s_prevEditProc && IsWindow(g.hEdit))
    {
        SetWindowLongPtrW(g.hEdit, GWLP_WNDPROC, (LONG_PTR)s_prevEditProc);
    }
    s_prevEditProc = nullptr;
    DestroyBackBuffer();
    DestroyGutterBackBuffer();
    DestroyAlphaSurface();
}

bool BlockSelectionActive()
{
    return s_block.active || s_block.dragging;
}

void BlockSelectionRefresh()
{
    if (g.hEdit && (s_block.active || s_carets.active))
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
    bool changed = gutterWidth != s_gutterWidth || leftMargin != s_appliedLeftMargin;
    s_gutterWidth = gutterWidth;
    s_appliedLeftMargin = leftMargin;
    if (changed)
    {
        SendMessageW(g.hEdit, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN,
                     MAKELONG(leftMargin, 6));
    }
    UpdateGutterWindow();
    if (changed)
        InvalidateRect(g.hEdit, nullptr, FALSE);
    if (s_hGutter && IsWindow(s_hGutter))
        InvalidateRect(s_hGutter, nullptr, FALSE);
}

void RefreshEditorView()
{
    if (g.hEdit)
        InvalidateRect(g.hEdit, nullptr, FALSE);
    if (s_hGutter && IsWindow(s_hGutter))
        InvalidateRect(s_hGutter, nullptr, FALSE);
}

void ScrollRangeIntoView(long cpMin, long cpMax)
{
    if (!g.hEdit || cpMin < 0) return;
    if (cpMax < cpMin) cpMax = cpMin;
    if (cpMax == cpMin) cpMax = cpMin;

    LRESULT firstLineResult = SendMessageW(g.hEdit, EM_EXLINEFROMCHAR, 0, (LPARAM)cpMin);
    int firstLine = firstLineResult < 0 ? 0 : (int)firstLineResult;
    long lastCp = cpMax > cpMin ? cpMax - 1 : cpMin;
    LRESULT lastLineResult = SendMessageW(g.hEdit, EM_EXLINEFROMCHAR, 0, (LPARAM)lastCp);
    int lastLine = lastLineResult < 0 ? firstLine : (int)lastLineResult;
    if (lastLine < firstLine) lastLine = firstLine;

    int count = GetLineCountSafe();
    if (firstLine >= count) firstLine = count - 1;
    if (lastLine >= count) lastLine = count - 1;

    RECT rc = {};
    GetClientRect(g.hEdit, &rc);
    int clientWidth = rc.right - rc.left;
    int clientHeight = rc.bottom - rc.top;
    if (clientWidth <= 0 || clientHeight <= 0) return;

    int firstVisible = (int)SendMessageW(g.hEdit, EM_GETFIRSTVISIBLELINE, 0, 0);
    int visibleLast = LineFromY(rc.bottom - 1);
    // LineFromY may return a line with only a few pixels visible at the
    // bottom edge; such a line is not really readable.
    int lineHeight = GetFontLineHeight();
    if (lineHeight <= 0) lineHeight = 16;
    while (visibleLast > firstVisible)
    {
        int top = GetLineTop(visibleLast);
        if (top >= 0 && top + lineHeight <= rc.bottom)
            break;
        --visibleLast;
    }

    bool visible = firstLine >= firstVisible && lastLine <= visibleLast;
    if (visible)
    {
        // Avoid leaving the match on the very edge of the viewport where it
        // can look clipped while the caret/selection is still "visible".
        if (firstLine <= firstVisible && firstVisible > 0)
            visible = false;
        if (lastLine >= visibleLast && visibleLast < count - 1)
            visible = false;
    }
    if (!visible)
    {
        int desiredFirst = firstLine - 2;
        if (desiredFirst < 0) desiredFirst = 0;
        int delta = desiredFirst - firstVisible;
        if (delta != 0)
            SendMessageW(g.hEdit, EM_LINESCROLL, 0, (LPARAM)(INT_PTR)delta);
    }

    // Horizontal position: use the match start/end positions after the vertical
    // scroll. Show the whole match when it fits, otherwise show its beginning.
    int startX = 0, startY = 0;
    GetCharPosition((int)cpMin, startX, startY);
    int endX = startX;
    int endY = startY;
    GetCharPosition((int)cpMax, endX, endY);
    if (endX <= startX)
    {
        long length = cpMax - cpMin;
        if (length <= 0) length = 1;
        int spaceWidth = GetSpaceWidth();
        endX = startX + (int)length * spaceWidth;
    }

    // Text starts to the right of the line-number gutter, so the left margin
    // must be counted from the actual text origin, not from client x = 0.
    int leftBound = s_appliedLeftMargin;
    if (leftBound < s_gutterWidth + 1)
        leftBound = s_gutterWidth + 1;
    int rightBound = clientWidth - 24;
    int targetLeft = leftBound + 12;
    int matchWidth = endX - startX;
    bool horizontalVisible = false;
    if (matchWidth <= rightBound - leftBound)
        horizontalVisible = startX >= leftBound && endX <= rightBound;
    else
        horizontalVisible = startX >= leftBound && startX <= clientWidth - 120;

    if (!horizontalVisible)
    {
        POINT scrollPos = {};
        SendMessageW(g.hEdit, EM_GETSCROLLPOS, 0, (LPARAM)&scrollPos);
        int desiredX = (int)scrollPos.x + startX - targetLeft;
        if (desiredX < 0) desiredX = 0;
        if (desiredX != scrollPos.x)
        {
            POINT target = { desiredX, scrollPos.y };
            SendMessageW(g.hEdit, EM_SETSCROLLPOS, 0, (LPARAM)&target);
        }
    }
    RefreshEditorView();
}

void BlockSelectionClear()
{
    ClearBlockInternal(true);
    ClearColumnCaretsInternal(true);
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

bool BlockSelectionPaste()
{
    if (!s_block.active && !s_carets.active) return false;
    std::wstring clipboard;
    if (!GetClipboardText(clipboard)) return false;
    if (clipboard.empty()) return false;
    std::vector<std::wstring> clipLines = SplitClipboardLines(clipboard);
    if (clipLines.empty()) return false;
    bool singleLine = (clipLines.size() == 1);
    int count = GetLineCountSafe();

    if (s_block.active)
    {
        int firstLine = 0, lastLine = 0, left = 0, right = 0;
        GetNormalizedRect(firstLine, lastLine, left, right);
        if (firstLine < 0) firstLine = 0;
        if (lastLine >= count) lastLine = count - 1;
        if (firstLine > lastLine) return true;

        std::vector<PendingLineEdit> edits;
        if (singleLine)
        {
            for (int line = firstLine; line <= lastLine; ++line)
            {
                PendingLineEdit edit;
                edit.info = GetColumnEditInfo(line, left, right);
                edit.text = clipLines[0];
                edits.push_back(edit);
            }
        }
        else
        {
            int selCount = lastLine - firstLine + 1;
            int n = selCount < (int)clipLines.size() ? selCount : (int)clipLines.size();
            for (int i = 0; i < n; ++i)
            {
                int line = firstLine + i;
                PendingLineEdit edit;
                edit.info = GetColumnEditInfo(line, left, right);
                edit.text = clipLines[(size_t)i];
                edits.push_back(edit);
            }
        }
        if (edits.empty()) return true;

        s_block.active = false;
        s_block.dragging = false;
        if (GetCapture() == g.hEdit)
            ReleaseCapture();
        ClearColumnCaretsInternal(false);

        bool changed = ApplyPendingEdits(edits);
        if (singleLine && changed)
        {
            int newOffset = edits.front().info.insertOffset + edits.front().info.padLeft +
                            (int)clipLines[0].size();
            s_carets.active = true;
            s_carets.firstLine = firstLine;
            s_carets.lastLine = lastLine;
            s_carets.x = CharOffsetToClientX(firstLine, newOffset);
        }
        else if (changed)
        {
            const PendingLineEdit& lastEdit = edits.back();
            int line = firstLine + (int)edits.size() - 1;
            int offset = lastEdit.info.insertOffset + lastEdit.info.padLeft +
                         (int)lastEdit.text.size();
            g.suppressChange = true;
            CollapseSelectionAtCell(line, offset);
            g.suppressChange = false;
        }
        FinishedColumnEdit(changed);
        return true;
    }

    if (s_carets.active)
    {
        int firstLine = s_carets.firstLine < s_carets.lastLine ? s_carets.firstLine : s_carets.lastLine;
        int lastLine = s_carets.firstLine > s_carets.lastLine ? s_carets.firstLine : s_carets.lastLine;
        if (firstLine < 0) firstLine = 0;
        if (lastLine >= count) lastLine = count - 1;
        if (firstLine > lastLine) return true;

        std::vector<PendingLineEdit> edits;
        int selCount = lastLine - firstLine + 1;
        int n = singleLine ? selCount :
                (selCount < (int)clipLines.size() ? selCount : (int)clipLines.size());
        for (int i = 0; i < n; ++i)
        {
            int line = firstLine + i;
            int start = 0, len = 0;
            if (!GetLineInfo(line, start, len)) continue;
            PendingLineEdit edit;
            int pad = 0;
            int offset = GetInsertOffsetAtX(line, s_carets.x, pad);
            edit.info.deleteStart = start + offset;
            edit.info.deleteEnd = start + offset;
            edit.info.insertOffset = offset;
            edit.info.padLeft = pad;
            edit.text = singleLine ? clipLines[0] : clipLines[(size_t)i];
            edits.push_back(edit);
        }
        if (edits.empty()) return true;

        if (!singleLine)
            ClearColumnCaretsInternal(false);
        bool changed = ApplyPendingEdits(edits);
        if (singleLine)
        {
            if (changed && !edits.empty())
            {
                int newOffset = edits.front().info.insertOffset + edits.front().info.padLeft +
                                (int)clipLines[0].size();
                s_carets.x = CharOffsetToClientX(firstLine, newOffset);
            }
        }
        else if (changed)
        {
            const PendingLineEdit& lastEdit = edits.back();
            int line = firstLine + (int)edits.size() - 1;
            int offset = lastEdit.info.insertOffset + lastEdit.info.padLeft +
                         (int)lastEdit.text.size();
            g.suppressChange = true;
            CollapseSelectionAtCell(line, offset);
            g.suppressChange = false;
        }
        FinishedColumnEdit(changed);
        return true;
    }
    return false;
}

bool BlockSelectionDelete()
{
    if (s_block.active)
    {
        DeleteBlockTextInternal();
        return true;
    }
    if (s_carets.active)
    {
        ColumnDeleteText();
        return true;
    }
    return false;
}
