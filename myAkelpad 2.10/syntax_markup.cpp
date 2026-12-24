#include "syntax_lexer.h"
#include <cwchar>
#include <cwctype>
#include <string>

static wchar_t LowerW(wchar_t c)
{
    if (c >= L'A' && c <= L'Z') return (wchar_t)(c + 32);
    return c;
}

static bool StartsWithNoCaseAt(const Lexer& lx, size_t pos, const wchar_t* lit, size_t len)
{
    if (pos + len > lx.end) return false;
    for (size_t i = 0; i < len; ++i)
        if (LowerW(lx.s[pos + i]) != LowerW(lit[i])) return false;
    return true;
}

static size_t FindNoCase(const Lexer& lx, size_t from, const wchar_t* needle)
{
    size_t len = wcslen(needle);
    if (len == 0) return from;
    for (size_t p = from; p + len <= lx.end; ++p)
    {
        if (StartsWithNoCaseAt(lx, p, needle, len))
            return p;
    }
    return lx.end;
}

static bool IsHtmlNameChar(wchar_t c)
{
    return iswalnum(c) || c == L':' || c == L'-' || c == L'_' || c == L'.' || c == L'#';
}

static void EmitEntityIfAny(Lexer& lx, size_t& pos, size_t limit)
{
    // pos points at '&'
    size_t p = pos + 1;
    if (p < limit && lx.s[p] == L'#') ++p;
    size_t nameStart = p;
    while (p < limit && (iswalnum(lx.s[p]) || lx.s[p] == L'_' || lx.s[p] == L'-')) ++p;
    if (p > nameStart && p < limit && lx.s[p] == L';')
    {
        lx.emit(pos, p + 1, SYN_CONSTANT);
        pos = p + 1;
    }
    else
    {
        ++pos;
    }
}

static void ScanAttributes(Lexer& lx, size_t& p, bool& selfClosed)
{
    const wchar_t* s = lx.s;
    const size_t n = lx.end;
    selfClosed = false;
    while (p < n)
    {
        while (p < n && iswspace(s[p])) ++p;
        if (p >= n) break;
        wchar_t c = s[p];
        if (c == L'>') { ++p; break; }
        if (c == L'/' && p + 1 < n && s[p + 1] == L'>') { ++p; ++p; selfClosed = true; break; }
        if (c == L'<') break;
        if (c == L'=') { ++p; continue; }

        size_t aStart = p;
        while (p < n && !iswspace(s[p]) && s[p] != L'=' && s[p] != L'>' &&
               s[p] != L'/' && s[p] != L'<') ++p;
        if (p == aStart) { ++p; continue; }
        lx.emit(aStart, p, SYN_ATTRIBUTE);

        while (p < n && iswspace(s[p])) ++p;
        if (p < n && s[p] == L'=')
        {
            ++p;
            while (p < n && iswspace(s[p])) ++p;
            if (p < n && (s[p] == L'"' || s[p] == L'\''))
            {
                wchar_t quote = s[p];
                size_t vStart = p;
                ++p;
                while (p < n && s[p] != quote) ++p;
                if (p < n) ++p;
                lx.emit(vStart, p, SYN_ATTRIBUTE_VALUE);
            }
            else
            {
                size_t vStart = p;
                while (p < n && !iswspace(s[p]) && s[p] != L'>' && s[p] != L'<') ++p;
                if (p > vStart) lx.emit(vStart, p, SYN_ATTRIBUTE_VALUE);
            }
        }
    }
}

void ScanMarkup(Lexer& lx)
{
    const wchar_t* s = lx.s;
    const size_t n = lx.end;

    while (lx.i < n)
    {
        wchar_t c = s[lx.i];
        if (c == L'<' && lx.startsWith(L"<!--"))
        {
            size_t start = lx.i;
            size_t p = lx.i + 4;
            while (p + 2 < n && !(s[p] == L'-' && s[p + 1] == L'-' && s[p + 2] == L'>')) ++p;
            if (p + 2 < n) p += 3; else p = n;
            lx.emit(start, p, SYN_COMMENT);
            lx.i = p;
            continue;
        }
        if (c == L'<' && lx.startsWith(L"<![CDATA["))
        {
            size_t start = lx.i;
            size_t p = lx.i + 9;
            while (p + 2 < n && !(s[p] == L']' && s[p + 1] == L']' && s[p + 2] == L'>')) ++p;
            if (p + 2 < n) p += 3; else p = n;
            lx.emit(start, p, SYN_CODE);
            lx.i = p;
            continue;
        }
        if (c == L'<' && lx.i + 1 < n && (s[lx.i + 1] == L'!' || s[lx.i + 1] == L'?'))
        {
            size_t start = lx.i;
            size_t p = lx.i + 2;
            if (s[lx.i + 1] == L'?')
            {
                while (p + 1 < n && !(s[p] == L'?' && s[p + 1] == L'>')) ++p;
                if (p + 1 < n) p += 2; else p = n;
            }
            else
            {
                while (p < n && s[p] != L'>') ++p;
                if (p < n) ++p;
            }
            lx.emit(start, p, SYN_PREPROCESSOR);
            lx.i = p;
            continue;
        }
        if (c == L'<')
        {
            size_t tagStart = lx.i;
            size_t p = lx.i + 1;
            bool closing = false;
            if (p < n && s[p] == L'/') { closing = true; ++p; }
            while (p < n && iswspace(s[p])) ++p;
            size_t nameStart = p;
            while (p < n && IsHtmlNameChar(s[p])) ++p;
            if (p == nameStart)
            {
                ++lx.i;
                continue;
            }
            size_t nameLen = p - nameStart;
            lx.emit(nameStart, p, SYN_TAG);

            bool selfClosed = false;
            ScanAttributes(lx, p, selfClosed);
            lx.i = p;

            if (!closing && !selfClosed && nameLen > 0)
            {
                bool isScript = (nameLen == 6 && _wcsnicmp(s + nameStart, L"script", 6) == 0);
                bool isStyle = (nameLen == 5 && _wcsnicmp(s + nameStart, L"style", 5) == 0);
                if (isScript || isStyle)
                {
                    const wchar_t* closeNeedle = isScript ? L"</script" : L"</style";
                    size_t closePos = FindNoCase(lx, lx.i, closeNeedle);
                    int subLang = isScript ? LANG_JAVASCRIPT : LANG_CSS;
                    if (closePos > lx.i)
                    {
                        Lexer sub(lx.s, lx.textLen, lx.i, closePos, subLang, lx.theme, lx.out);
                        if (subLang == LANG_CSS) ScanCss(sub);
                        else ScanGeneric(sub);
                    }
                    lx.i = closePos;
                }
            }
            (void)tagStart;
            continue;
        }

        // Text node: only entities are highlighted.
        if (c == L'&')
        {
            size_t p = lx.i;
            EmitEntityIfAny(lx, p, n);
            lx.i = p;
            continue;
        }
        ++lx.i;
    }
}

// ---------------------------------------------------------------- CSS / SCSS

static bool IsCssIdentStart(wchar_t c)
{
    return iswalpha(c) || c == L'_' || c == L'-' || (unsigned)c >= 0x80;
}

static bool IsCssIdentChar(wchar_t c)
{
    return iswalnum(c) || c == L'_' || c == L'-' || (unsigned)c >= 0x80;
}

static bool IsCssValueKeyword(const wchar_t* s, size_t len)
{
    static const wchar_t* words =
        L"auto none normal inherit initial unset revert block inline inline-block flex inline-flex grid none hidden visible scroll fixed absolute relative sticky static left right center top bottom bold italic underline solid dashed dotted double groove ridge inset outset transparent black white red green blue yellow gray grey orange purple pink brown cyan magenta aqua lime maroon navy olive silver teal repeat no-repeat cover contain pointer default move row column nowrap wrap border-box content-box important";
    std::wstring token(s, len);
    for (wchar_t& c : token) c = LowerW(c);
    const wchar_t* p = words;
    while (*p)
    {
        while (*p == L' ') ++p;
        if (!*p) break;
        const wchar_t* start = p;
        while (*p && *p != L' ') ++p;
        if ((size_t)(p - start) == token.size() && token.compare(0, token.size(), start, p - start) == 0)
            return true;
    }
    return false;
}

static void ScanCssString(Lexer& lx, size_t start, wchar_t quote)
{
    const wchar_t* s = lx.s;
    size_t n = lx.end;
    size_t p = lx.i + 1;
    while (p < n)
    {
        if (s[p] == L'\\' && p + 1 < n) { p += 2; continue; }
        if (s[p] == quote) { ++p; break; }
        if (s[p] == L'\r' || s[p] == L'\n') break;
        ++p;
    }
    lx.emit(start, p, SYN_STRING);
    lx.i = p;
}

void ScanCss(Lexer& lx)
{
    const wchar_t* s = lx.s;
    const size_t n = lx.end;
    const bool scss = (lx.lang == LANG_SCSS);
    int depth = 0;
    bool inValue = false;

    while (lx.i < n)
    {
        wchar_t c = s[lx.i];
        if (c == L'\r' || c == L'\n' || c == L' ' || c == L'\t' || c == L'\f')
        {
            ++lx.i;
            continue;
        }
        if (c == L'/' && lx.i + 1 < n && s[lx.i + 1] == L'*')
        {
            size_t start = lx.i;
            size_t p = lx.i + 2;
            while (p + 1 < n && !(s[p] == L'*' && s[p + 1] == L'/')) ++p;
            if (p + 1 < n) p += 2; else p = n;
            lx.emit(start, p, SYN_COMMENT);
            lx.i = p;
            continue;
        }
        if (scss && c == L'/' && lx.i + 1 < n && s[lx.i + 1] == L'/')
        {
            size_t start = lx.i;
            size_t p = lx.i;
            while (p < n && s[p] != L'\r' && s[p] != L'\n') ++p;
            lx.emit(start, p, SYN_COMMENT);
            lx.i = p;
            continue;
        }
        if (c == L'"' || c == L'\'')
        {
            ScanCssString(lx, lx.i, c);
            continue;
        }
        if (c == L'{')
        {
            ++depth;
            inValue = false;
            ++lx.i;
            continue;
        }
        if (c == L'}')
        {
            if (depth > 0) --depth;
            inValue = false;
            ++lx.i;
            continue;
        }
        if (c == L';')
        {
            inValue = false;
            ++lx.i;
            continue;
        }
        if (c == L'@')
        {
            size_t start = lx.i;
            size_t p = lx.i + 1;
            while (p < n && IsCssIdentChar(s[p])) ++p;
            if (p > start + 1)
            {
                lx.emit(start, p, SYN_KEYWORD);
                lx.i = p;
            }
            else
            {
                ++lx.i;
            }
            continue;
        }
        if (scss && c == L'$' && lx.i + 1 < n && IsCssIdentStart(s[lx.i + 1]))
        {
            size_t start = lx.i;
            size_t p = lx.i + 1;
            while (p < n && IsCssIdentChar(s[p])) ++p;
            lx.emit(start, p, SYN_VARIABLE);
            lx.i = p;
            continue;
        }

        if (depth == 0)
        {
            if (c == L'.' && lx.i + 1 < n && IsCssIdentStart(s[lx.i + 1]))
            {
                size_t start = lx.i;
                size_t p = lx.i + 1;
                while (p < n && IsCssIdentChar(s[p])) ++p;
                lx.emit(start, p, SYN_CLASS);
                lx.i = p;
                continue;
            }
            if (c == L'#' && lx.i + 1 < n && IsCssIdentChar(s[lx.i + 1]))
            {
                size_t start = lx.i;
                size_t p = lx.i + 1;
                while (p < n && IsCssIdentChar(s[p])) ++p;
                lx.emit(start, p, SYN_CONSTANT);
                lx.i = p;
                continue;
            }
            if (c == L':')
            {
                size_t start = lx.i;
                size_t p = lx.i + 1;
                if (p < n && s[p] == L':') ++p;
                size_t name = p;
                while (p < n && IsCssIdentChar(s[p])) ++p;
                if (p > name)
                {
                    lx.emit(start, p, SYN_KEYWORD);
                    lx.i = p;
                }
                else
                {
                    ++lx.i;
                }
                continue;
            }
            if (c == L'[')
            {
                size_t start = lx.i;
                size_t p = lx.i + 1;
                while (p < n && s[p] != L']') ++p;
                if (p < n) ++p;
                // attribute selector: name colored as attribute, whole part as attribute
                lx.emit(start, p, SYN_ATTRIBUTE);
                lx.i = p;
                continue;
            }
            if (IsCssIdentStart(c))
            {
                size_t start = lx.i;
                size_t p = lx.i + 1;
                while (p < n && IsCssIdentChar(s[p])) ++p;
                lx.emit(start, p, SYN_TAG);
                lx.i = p;
                continue;
            }
            ++lx.i;
            continue;
        }

        // Inside a declaration block
        if (!inValue)
        {
            if (c == L'&' || c == L'>' || c == L'+' || c == L'~' || c == L'.' || c == L'#' || c == L':')
            {
                // Nested selector: let normal rules handle colors.
                if (c == L'.' && lx.i + 1 < n && IsCssIdentStart(s[lx.i + 1]))
                {
                    size_t start = lx.i, p = lx.i + 1;
                    while (p < n && IsCssIdentChar(s[p])) ++p;
                    lx.emit(start, p, SYN_CLASS);
                    lx.i = p;
                    continue;
                }
                ++lx.i;
                continue;
            }
            if (IsCssIdentStart(c))
            {
                size_t start = lx.i;
                size_t p = lx.i + 1;
                while (p < n && (IsCssIdentChar(s[p]) || (scss && s[p] == L'#'))) ++p;
                size_t q = p;
                while (q < n && (s[q] == L' ' || s[q] == L'\t' || s[q] == L'\r' || s[q] == L'\n')) ++q;
                if (q < n && s[q] == L':')
                {
                    lx.emit(start, p, SYN_PROPERTY);
                    lx.i = q + 1;
                    inValue = true;
                }
                else
                {
                    // nested selector or interpolation
                    lx.emit(start, p, SYN_TAG);
                    lx.i = p;
                }
                continue;
            }
            ++lx.i;
            continue;
        }

        // Value context
        if (c == L'#' && lx.i + 1 < n && IsHexDigit(s[lx.i + 1]))
        {
            size_t start = lx.i, p = lx.i + 1;
            while (p < n && (IsHexDigit(s[p]) || s[p] == L'_')) ++p;
            lx.emit(start, p, SYN_NUMBER);
            lx.i = p;
            continue;
        }
        if (c == L'!' && lx.i + 1 < n)
        {
            size_t p = lx.i + 1;
            while (p < n && iswspace(s[p])) ++p;
            size_t w = p;
            while (p < n && IsCssIdentChar(s[p])) ++p;
            if (p > w && IsCssValueKeyword(s + w, p - w))
            {
                lx.emit(lx.i, p, SYN_KEYWORD);
                lx.i = p;
                continue;
            }
        }
        if (IsDigit(c) || (c == L'.' && lx.i + 1 < n && IsDigit(s[lx.i + 1])))
        {
            size_t start = lx.i;
            ScanNumber(lx);
            // unit directly after number, e.g. px, %, rem
            size_t p = lx.i;
            while (p < n && (iswalpha(s[p]) || s[p] == L'%')) ++p;
            if (p > lx.i)
            {
                lx.emit(lx.i, p, SYN_NUMBER);
                lx.i = p;
            }
            (void)start;
            continue;
        }
        if (IsCssIdentStart(c))
        {
            size_t start = lx.i;
            size_t p = lx.i + 1;
            while (p < n && IsCssIdentChar(s[p])) ++p;
            size_t len = p - start;
            if (p < n && s[p] == L'(')
            {
                std::wstring name(s + start, len);
                for (wchar_t& ch : name) ch = LowerW(ch);
                lx.emit(start, p, SYN_FUNCTION);
                lx.i = p;
                if (name == L"url")
                {
                    // Colored string-like body up to closing parenthesis.
                    size_t q = p + 1;
                    while (q < n && s[q] != L')' && s[q] != L'\r' && s[q] != L'\n') ++q;
                    if (q > p + 1)
                    {
                        // trim spaces/quotes handled visually as one string
                        lx.emit(p + 1, q, SYN_STRING);
                    }
                    if (q < n && s[q] == L')') ++q;
                    lx.i = q;
                }
                continue;
            }
            if (IsCssValueKeyword(s + start, len))
                lx.emit(start, p, SYN_KEYWORD);
            lx.i = p;
            continue;
        }
        ++lx.i;
    }
}
