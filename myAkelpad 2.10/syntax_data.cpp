#include "syntax_lexer.h"
#include <cwchar>
#include <cwctype>
#include <string>

static bool ScanJsonNumber(Lexer& lx)
{
    const wchar_t* s = lx.s;
    size_t n = lx.end;
    size_t p = lx.i;
    if (p < n && s[p] == L'-') ++p;
    if (p >= n || !IsDigit(s[p])) return false;
    while (p < n && (IsDigit(s[p]) || s[p] == L'_')) ++p;
    if (p < n && s[p] == L'.' && p + 1 < n && IsDigit(s[p + 1]))
    {
        ++p;
        while (p < n && IsDigit(s[p])) ++p;
    }
    if (p < n && (s[p] == L'e' || s[p] == L'E'))
    {
        size_t q = p + 1;
        if (q < n && (s[q] == L'+' || s[q] == L'-')) ++q;
        if (q < n && IsDigit(s[q]))
        {
            p = q;
            while (p < n && IsDigit(s[p])) ++p;
        }
    }
    lx.emit(lx.i, p, SYN_NUMBER);
    lx.i = p;
    return true;
}

void ScanJson(Lexer& lx)
{
    const wchar_t* s = lx.s;
    const size_t n = lx.end;
    while (lx.i < n)
    {
        wchar_t c = s[lx.i];
        if (c == L'\r' || c == L'\n' || iswspace(c)) { ++lx.i; continue; }
        if (c == L'/' && lx.i + 1 < n && s[lx.i + 1] == L'/')
        {
            size_t start = lx.i;
            while (lx.i < n && s[lx.i] != L'\r' && s[lx.i] != L'\n') ++lx.i;
            lx.emit(start, lx.i, SYN_COMMENT);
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
        if (c == L'"')
        {
            size_t start = lx.i;
            size_t p = lx.i + 1;
            while (p < n)
            {
                if (s[p] == L'\\' && p + 1 < n) { p += 2; continue; }
                if (s[p] == L'"') { ++p; break; }
                if (s[p] == L'\r' || s[p] == L'\n') break;
                ++p;
            }
            size_t look = p;
            while (look < n && iswspace(s[look])) ++look;
            int style = (look < n && s[look] == L':') ? SYN_PROPERTY : SYN_STRING;
            lx.emit(start, p, style);
            lx.i = p;
            continue;
        }
        if (IsDigit(c) || (c == L'-' && lx.i + 1 < n && IsDigit(s[lx.i + 1])))
        {
            if (ScanJsonNumber(lx)) continue;
        }
        if (iswalpha(c))
        {
            size_t start = lx.i;
            size_t p = lx.i;
            while (p < n && IsIdentChar(s[p])) ++p;
            size_t len = p - start;
            if (EqualsNoCase(s + start, len, L"true") ||
                EqualsNoCase(s + start, len, L"false") ||
                EqualsNoCase(s + start, len, L"null") ||
                EqualsNoCase(s + start, len, L"NaN") ||
                EqualsNoCase(s + start, len, L"Infinity"))
                lx.emit(start, p, SYN_KEYWORD);
            lx.i = p;
            continue;
        }
        ++lx.i;
    }
}

// ------------------------------------------------------------------------ YAML

static bool IsYamlKeyword(const wchar_t* s, size_t len)
{
    static const wchar_t* words[] =
    {
        L"true", L"false", L"yes", L"no", L"on", L"off", L"null", L"~"
    };
    for (const wchar_t* w : words)
    {
        if (wcslen(w) == len && EqualsNoCase(s, len, w))
            return true;
    }
    return false;
}

static bool IsYamlSpace(wchar_t c)
{
    return c == L' ' || c == L'\t';
}

static size_t ScanYamlQuoted(const wchar_t* s, size_t p, size_t limit,
                             bool& ok)
{
    ok = false;
    wchar_t q = s[p];
    size_t i = p + 1;
    while (i < limit)
    {
        if (q == L'"' && s[i] == L'\\' && i + 1 < limit) { i += 2; continue; }
        if (q == L'\'' && s[i] == L'\'') { i += 2; continue; }
        if (s[i] == q) { ok = true; return i + 1; }
        ++i;
    }
    return limit;
}

static void ScanYamlValue(Lexer& lx, size_t from, size_t limit)
{
    const wchar_t* s = lx.s;
    size_t p = from;
    while (p < limit)
    {
        wchar_t c = s[p];
        if (IsYamlSpace(c)) { ++p; continue; }
        if (c == L'#' && (p == from || IsYamlSpace(s[p - 1])))
        {
            lx.emit(p, limit, SYN_COMMENT);
            break;
        }
        if (c == L'"' || c == L'\'')
        {
            bool ok = false;
            size_t e = ScanYamlQuoted(s, p, limit, ok);
            lx.emit(p, e, SYN_STRING);
            p = e;
            if (!ok) break;
            continue;
        }
        if ((c == L'&' || c == L'*') && p + 1 < limit && IsIdentChar(s[p + 1]))
        {
            size_t e = p + 1;
            while (e < limit && (IsIdentChar(s[e]) || s[e] == L'-')) ++e;
            lx.emit(p, e, SYN_VARIABLE);
            p = e;
            continue;
        }
        if (c == L'!' && p + 1 < limit && (IsIdentChar(s[p + 1]) || s[p + 1] == L'!'))
        {
            size_t e = p + 1;
            while (e < limit && (IsIdentChar(s[e]) || s[e] == L'!' || s[e] == L':' || s[e] == L'-')) ++e;
            lx.emit(p, e, SYN_ANNOTATION);
            p = e;
            continue;
        }
        if (IsDigit(c) || (c == L'-' && p + 1 < limit && IsDigit(s[p + 1]) &&
            (p == from || IsYamlSpace(s[p - 1]) || s[p - 1] == L'[' || s[p - 1] == L',')))
        {
            size_t e = p;
            if (s[e] == L'-') ++e;
            if (e + 1 < limit && s[e] == L'0' && (s[e + 1] == L'x' || s[e + 1] == L'X'))
            {
                e += 2;
                while (e < limit && (IsHexDigit(s[e]) || s[e] == L'_')) ++e;
            }
            else
            {
                while (e < limit && (IsDigit(s[e]) || s[e] == L'_')) ++e;
                if (e < limit && s[e] == L'.' && e + 1 < limit && IsDigit(s[e + 1]))
                {
                    ++e;
                    while (e < limit && (IsDigit(s[e]) || s[e] == L'_')) ++e;
                }
                if (e < limit && (s[e] == L'e' || s[e] == L'E'))
                {
                    size_t q = e + 1;
                    if (q < limit && (s[q] == L'+' || s[q] == L'-')) ++q;
                    if (q < limit && IsDigit(s[q]))
                    {
                        e = q;
                        while (e < limit && IsDigit(s[e])) ++e;
                    }
                }
            }
            lx.emit(p, e, SYN_NUMBER);
            p = e;
            continue;
        }
        if (IsIdentChar(c) || c == L'-' || c == L'.')
        {
            size_t e = p;
            while (e < limit && (IsIdentChar(s[e]) || s[e] == L'-' || s[e] == L'.'))
            {
                if (s[e] == L':' && !(e + 1 < limit && (IsYamlSpace(s[e + 1]) || s[e + 1] == L'#')))
                {
                    // part of a URL/time style scalar
                    ++e;
                    continue;
                }
                ++e;
            }
            if (e > p && IsYamlKeyword(s + p, e - p))
                lx.emit(p, e, SYN_KEYWORD);
            p = e > p ? e : p + 1;
            continue;
        }
        ++p;
    }
}

static bool LooksLikeBlockScalar(const wchar_t* s, size_t vs, size_t le, size_t& headEnd)
{
    if (vs >= le || (s[vs] != L'|' && s[vs] != L'>')) return false;
    size_t q = vs + 1;
    if (q < le && (s[q] == L'+' || s[q] == L'-')) ++q;
    while (q < le && IsDigit(s[q])) ++q;
    size_t r = q;
    while (r < le && IsYamlSpace(s[r])) ++r;
    if (r < le && s[r] != L'#') return false;
    headEnd = q;
    return true;
}

void ScanYaml(Lexer& lx)
{
    const wchar_t* s = lx.s;
    const size_t n = lx.end;
    size_t blockIndent = (size_t)-1;

    while (lx.i < n)
    {
        size_t ls = lx.i;
        size_t le = ls;
        while (le < n && s[le] != L'\r' && s[le] != L'\n') ++le;
        size_t nextLine = le;
        if (nextLine < n)
        {
            if (s[nextLine] == L'\r' && nextLine + 1 < n && s[nextLine + 1] == L'\n') nextLine += 2;
            else ++nextLine;
        }

        size_t ws = ls;
        int indent = 0;
        while (ws < le && IsYamlSpace(s[ws]))
        {
            indent += (s[ws] == L'\t') ? 2 : 1;
            ++ws;
        }

        if (blockIndent != (size_t)-1)
        {
            if (ws >= le || (size_t)indent > blockIndent)
            {
                if (ws < le) lx.emit(ws, le, SYN_STRING);
                lx.i = nextLine;
                continue;
            }
            blockIndent = (size_t)-1;
        }

        if (ws >= le) { lx.i = nextLine; continue; }

        if (s[ws] == L'#')
        {
            lx.emit(ws, le, SYN_COMMENT);
            lx.i = nextLine;
            continue;
        }
        if ((le - ws >= 3 && (wcsncmp(s + ws, L"---", 3) == 0 || wcsncmp(s + ws, L"...", 3) == 0)))
        {
            size_t q = ws + 3;
            while (q < le && IsYamlSpace(s[q])) ++q;
            if (q >= le || s[q] == L'#')
            {
                lx.emit(ws, ws + 3, SYN_PREPROCESSOR);
                if (q < le) lx.emit(q, le, SYN_COMMENT);
                lx.i = nextLine;
                continue;
            }
        }
        if (s[ws] == L'%')
        {
            lx.emit(ws, le, SYN_PREPROCESSOR);
            lx.i = nextLine;
            continue;
        }

        size_t p = ws;
        while (p + 1 < le && s[p] == L'-' && IsYamlSpace(s[p + 1]))
        {
            lx.emit(p, p + 1, SYN_KEYWORD);
            p += 2;
            while (p < le && IsYamlSpace(s[p])) ++p;
        }
        if (p >= le) { lx.i = nextLine; continue; }
        if (s[p] == L'#') { lx.emit(p, le, SYN_COMMENT); lx.i = nextLine; continue; }

        bool hasKey = false;
        size_t colon = 0;
        size_t valueStart = p;

        if (s[p] == L'"' || s[p] == L'\'')
        {
            bool ok = false;
            size_t ke = ScanYamlQuoted(s, p, le, ok);
            if (ok)
            {
                size_t q = ke;
                while (q < le && IsYamlSpace(s[q])) ++q;
                if (q < le && s[q] == L':' && (q + 1 >= le || IsYamlSpace(s[q + 1])))
                {
                    hasKey = true;
                    colon = q;
                    lx.emit(p, ke, SYN_PROPERTY);
                    valueStart = colon + 1;
                }
            }
        }
        else
        {
            for (size_t q = p; q < le; ++q)
            {
                if (s[q] == L'#' && q > p && IsYamlSpace(s[q - 1])) break;
                if (s[q] == L':' && (q + 1 >= le || IsYamlSpace(s[q + 1])))
                {
                    hasKey = true;
                    colon = q;
                    break;
                }
            }
            if (hasKey)
            {
                size_t ke = colon;
                while (ke > p && IsYamlSpace(s[ke - 1])) --ke;
                if (ke > p) lx.emit(p, ke, SYN_PROPERTY);
                valueStart = colon + 1;
            }
        }

        size_t vs = valueStart;
        while (vs < le && IsYamlSpace(s[vs])) ++vs;
        if (vs < le && s[vs] != L'#')
        {
            size_t headEnd = 0;
            if (LooksLikeBlockScalar(s, vs, le, headEnd))
            {
                lx.emit(vs, headEnd, SYN_KEYWORD);
                size_t r = headEnd;
                while (r < le && IsYamlSpace(s[r])) ++r;
                if (r < le) lx.emit(r, le, SYN_COMMENT);
                blockIndent = (size_t)indent;
            }
            else
            {
                ScanYamlValue(lx, vs, le);
            }
        }
        else if (vs < le && s[vs] == L'#')
        {
            lx.emit(vs, le, SYN_COMMENT);
        }

        lx.i = nextLine;
    }
}

// ------------------------------------------------------------------ INI / TOML

static void ScanIniValue(Lexer& lx, size_t from, size_t limit, bool toml)
{
    const wchar_t* s = lx.s;
    size_t p = from;
    while (p < limit)
    {
        wchar_t c = s[p];
        if (c == L' ' || c == L'\t') { ++p; continue; }
        if (c == L'#' || (!toml && c == L';'))
        {
            if (p == from || c == L'#' || p == limit || IsYamlSpace(s[p - 1]) || s[p - 1] == L';')
            {
                lx.emit(p, limit, SYN_COMMENT);
                break;
            }
        }
        if (c == L'"' || c == L'\'')
        {
            wchar_t q = c;
            size_t start = p;
            if (toml && p + 2 < limit && s[p + 1] == q && s[p + 2] == q)
            {
                p += 3;
                while (p + 2 < limit && !(s[p] == q && s[p + 1] == q && s[p + 2] == q))
                {
                    if (q == L'"' && s[p] == L'\\' && p + 1 < limit) { p += 2; continue; }
                    ++p;
                }
                if (p + 2 < limit) p += 3; else p = limit;
            }
            else
            {
                ++p;
                while (p < limit)
                {
                    if (q == L'"' && s[p] == L'\\' && p + 1 < limit) { p += 2; continue; }
                    if (q == L'\'' && !toml && s[p] == L'\\' && p + 1 < limit) { p += 2; continue; }
                    if (s[p] == q) { ++p; break; }
                    ++p;
                }
            }
            lx.emit(start, p, SYN_STRING);
            continue;
        }
        if (IsDigit(c) || (c == L'-' && p + 1 < limit && IsDigit(s[p + 1])))
        {
            size_t start = p;
            if (s[p] == L'-') ++p;
            while (p < limit && (IsDigit(s[p]) || s[p] == L'_' || s[p] == L':' || s[p] == L'-' || s[p] == L'.')) ++p;
            if (p < limit && (s[p] == L'e' || s[p] == L'E'))
            {
                size_t q = p + 1;
                if (q < limit && (s[q] == L'+' || s[q] == L'-')) ++q;
                if (q < limit && IsDigit(s[q]))
                {
                    p = q;
                    while (p < limit && IsDigit(s[p])) ++p;
                }
            }
            lx.emit(start, p, SYN_NUMBER);
            continue;
        }
        if (IsIdentStart(c))
        {
            size_t start = p;
            while (p < limit && (IsIdentChar(s[p]) || s[p] == L'-')) ++p;
            size_t len = p - start;
            if (EqualsNoCase(s + start, len, L"true") ||
                EqualsNoCase(s + start, len, L"false") ||
                EqualsNoCase(s + start, len, L"yes") ||
                EqualsNoCase(s + start, len, L"no") ||
                EqualsNoCase(s + start, len, L"on") ||
                EqualsNoCase(s + start, len, L"off") ||
                EqualsNoCase(s + start, len, L"null"))
                lx.emit(start, p, SYN_KEYWORD);
            continue;
        }
        ++p;
    }
}

void ScanIni(Lexer& lx)
{
    const wchar_t* s = lx.s;
    const size_t n = lx.end;
    const bool toml = (lx.lang == LANG_TOML);

    while (lx.i < n)
    {
        size_t ls = lx.i;
        size_t le = ls;
        while (le < n && s[le] != L'\r' && s[le] != L'\n') ++le;
        size_t nextLine = le;
        if (nextLine < n)
        {
            if (s[nextLine] == L'\r' && nextLine + 1 < n && s[nextLine + 1] == L'\n') nextLine += 2;
            else ++nextLine;
        }

        size_t ws = ls;
        while (ws < le && (s[ws] == L' ' || s[ws] == L'\t')) ++ws;
        if (ws >= le) { lx.i = nextLine; continue; }

        if (s[ws] == L'#' || (!toml && (s[ws] == L';' || s[ws] == L'!')))
        {
            lx.emit(ws, le, SYN_COMMENT);
            lx.i = nextLine;
            continue;
        }
        if (s[ws] == L'[')
        {
            size_t p = ws + 1;
            while (p < le && s[p] != L']') ++p;
            if (p < le) ++p;
            if (toml && p < le && s[p] == L']') ++p;
            lx.emit(ws, p, SYN_CLASS);
            size_t q = p;
            while (q < le && (s[q] == L' ' || s[q] == L'\t')) ++q;
            if (q < le && (s[q] == L'#' || (!toml && s[q] == L';')))
                lx.emit(q, le, SYN_COMMENT);
            lx.i = nextLine;
            continue;
        }

        // Find key/value separator outside quotes.
        size_t sep = le;
        wchar_t quote = 0;
        for (size_t p = ws; p < le; ++p)
        {
            wchar_t c = s[p];
            if (quote)
            {
                if (c == L'\\' && quote == L'"' && p + 1 < le) { ++p; continue; }
                if (c == quote) quote = 0;
                continue;
            }
            if (c == L'"' || c == L'\'') { quote = c; continue; }
            if (c == L'=' || c == L':')
            {
                sep = p;
                break;
            }
        }
        if (sep < le)
        {
            size_t ke = sep;
            while (ke > ws && (s[ke - 1] == L' ' || s[ke - 1] == L'\t')) --ke;
            if (ke > ws) lx.emit(ws, ke, SYN_PROPERTY);
            ScanIniValue(lx, sep + 1, le, toml);
        }
        else
        {
            ScanIniValue(lx, ws, le, toml);
        }
        lx.i = nextLine;
    }
}

// -------------------------------------------------------------------- Markdown

static size_t FindRun(const wchar_t* s, size_t from, size_t limit, wchar_t ch, int count)
{
    for (size_t p = from; p + count <= limit; ++p)
    {
        if (s[p] != ch) continue;
        int n = 0;
        size_t q = p;
        while (q < limit && s[q] == ch) { ++n; ++q; }
        if (n >= count) return p;
        p = q - 1;
    }
    return limit;
}

static void ScanMarkdownInline(Lexer& lx, size_t from, size_t limit)
{
    const wchar_t* s = lx.s;
    size_t p = from;
    while (p < limit)
    {
        wchar_t c = s[p];
        if (c == L'\\' && p + 1 < limit) { p += 2; continue; }

        if (c == L'`')
        {
            size_t run = 1;
            while (p + run < limit && s[p + run] == L'`') ++run;
            size_t q = p + run;
            size_t close = limit;
            while (q < limit)
            {
                if (s[q] == L'`')
                {
                    size_t r = 1;
                    while (q + r < limit && s[q + r] == L'`') ++r;
                    if (r == run) { close = q; break; }
                    q += r;
                }
                else ++q;
            }
            if (close < limit)
            {
                lx.emit(p, close + run, SYN_CODE);
                p = close + run;
            }
            else
            {
                p += run;
            }
            continue;
        }

        if ((c == L'*' || c == L'_') && p + 1 < limit && s[p + 1] == c)
        {
            size_t close = FindRun(s, p + 2, limit, c, 2);
            if (close < limit)
            {
                lx.emit(p, close + 2, SYN_HEADING);
                p = close + 2;
            }
            else
            {
                p += 2;
            }
            continue;
        }

        if (c == L'*' || c == L'_')
        {
            bool boundary = (c == L'*') || p == from || IsYamlSpace(s[p - 1]);
            if (boundary)
            {
                size_t q = p + 1;
                while (q < limit && s[q] != c) ++q;
                if (q < limit && q > p + 1)
                {
                    lx.emit(p, q + 1, SYN_QUOTE);
                    p = q + 1;
                    continue;
                }
            }
            ++p;
            continue;
        }

        if (c == L'[' || (c == L'!' && p + 1 < limit && s[p + 1] == L'['))
        {
            size_t open = (c == L'!') ? p + 1 : p;
            size_t rb = open + 1;
            while (rb < limit && s[rb] != L']') ++rb;
            if (rb + 1 < limit && s[rb + 1] == L'(')
            {
                size_t rp = rb + 2;
                while (rp < limit && s[rp] != L')') ++rp;
                if (rp < limit)
                {
                    lx.emit(p, rp + 1, SYN_LINK);
                    p = rp + 1;
                    continue;
                }
            }
            ++p;
            continue;
        }

        if (c == L'<' && p + 1 < limit && iswalpha(s[p + 1]))
        {
            size_t q = p + 1;
            while (q < limit && s[q] != L'>') ++q;
            if (q < limit)
            {
                size_t len = q - (p + 1);
                bool link = (len >= 7 && _wcsnicmp(s + p + 1, L"http://", 7) == 0) ||
                            (len >= 8 && _wcsnicmp(s + p + 1, L"https://", 8) == 0);
                lx.emit(p, q + 1, link ? SYN_LINK : SYN_TAG);
                p = q + 1;
                continue;
            }
        }

        if ((c == L'h' || c == L'H') && p + 7 <= limit &&
            (_wcsnicmp(s + p, L"http://", 7) == 0 || (p + 8 <= limit && _wcsnicmp(s + p, L"https://", 8) == 0)))
        {
            if (p == from || IsYamlSpace(s[p - 1]) || s[p - 1] == L'(' || s[p - 1] == L'<')
            {
                size_t q = p;
                while (q < limit && !iswspace(s[q]) && s[q] != L')' && s[q] != L'>' && s[q] != L']') ++q;
                lx.emit(p, q, SYN_LINK);
                p = q;
                continue;
            }
        }

        if (c == L'~' && p + 1 < limit && s[p + 1] == L'~')
        {
            size_t q = p + 2;
            while (q + 1 < limit && !(s[q] == L'~' && s[q + 1] == L'~')) ++q;
            if (q + 1 < limit)
            {
                lx.emit(p, q + 2, SYN_QUOTE);
                p = q + 2;
            }
            else
            {
                p += 2;
            }
            continue;
        }
        ++p;
    }
}

void ScanMarkdown(Lexer& lx)
{
    const wchar_t* s = lx.s;
    const size_t n = lx.end;
    bool inFence = false;
    wchar_t fenceChar = 0;
    int fenceLen = 0;

    while (lx.i < n)
    {
        size_t ls = lx.i;
        size_t le = ls;
        while (le < n && s[le] != L'\r' && s[le] != L'\n') ++le;
        size_t nextLine = le;
        if (nextLine < n)
        {
            if (s[nextLine] == L'\r' && nextLine + 1 < n && s[nextLine + 1] == L'\n') nextLine += 2;
            else ++nextLine;
        }

        size_t ws = ls;
        int lead = 0;
        while (ws < le && s[ws] == L' ' && lead < 4) { ++ws; ++lead; }

        if (inFence)
        {
            size_t q = ws;
            int count = 0;
            while (q < le && s[q] == fenceChar) { ++count; ++q; }
            size_t r = q;
            while (r < le && IsYamlSpace(s[r])) ++r;
            if (count >= fenceLen && r >= le)
            {
                lx.emit(ws, q, SYN_KEYWORD);
                inFence = false;
            }
            else if (ws < le)
            {
                lx.emit(ws, le, SYN_CODE);
            }
            lx.i = nextLine;
            continue;
        }

        if (ws + 2 < le && (s[ws] == L'`' || s[ws] == L'~'))
        {
            wchar_t fc = s[ws];
            int count = 0;
            size_t q = ws;
            while (q < le && s[q] == fc) { ++count; ++q; }
            if (count >= 3)
            {
                lx.emit(ws, q, SYN_KEYWORD);
                inFence = true;
                fenceChar = fc;
                fenceLen = count;
                lx.i = nextLine;
                continue;
            }
        }

        if (ws >= le) { lx.i = nextLine; continue; }

        if (s[ws] == L'<' && lx.startsWithAt(ws, L"<!--"))
        {
            size_t q = ws + 4;
            while (q + 2 < n && !(s[q] == L'-' && s[q + 1] == L'-' && s[q + 2] == L'>')) ++q;
            if (q + 2 < n) q += 3; else q = n;
            lx.emit(ws, q, SYN_COMMENT);
            lx.i = q;
            continue;
        }

        // ATX heading
        if (s[ws] == L'#')
        {
            size_t q = ws;
            while (q < le && s[q] == L'#' && q - ws < 7) ++q;
            if (q - ws <= 6 && (q >= le || IsYamlSpace(s[q])))
            {
                lx.emit(ws, le, SYN_HEADING);
                lx.i = nextLine;
                continue;
            }
        }

        // Block quote
        if (s[ws] == L'>')
        {
            size_t q = ws;
            while (q < le && s[q] == L'>')
            {
                lx.emit(q, q + 1, SYN_KEYWORD);
                ++q;
            }
            if (q < le && IsYamlSpace(s[q])) ++q;
            ScanMarkdownInline(lx, q, le);
            lx.i = nextLine;
            continue;
        }

        // Horizontal rule
        {
            size_t q = ws;
            wchar_t mark = 0;
            int count = 0;
            bool onlyRule = true;
            for (; q < le; ++q)
            {
                wchar_t c = s[q];
                if (IsYamlSpace(c)) continue;
                if (c == L'-' || c == L'*' || c == L'_')
                {
                    if (!mark) mark = c;
                    if (c != mark) { onlyRule = false; break; }
                    ++count;
                }
                else { onlyRule = false; break; }
            }
            if (onlyRule && count >= 3)
            {
                lx.emit(ws, le, SYN_KEYWORD);
                lx.i = nextLine;
                continue;
            }
        }

        // List marker / task or ordered list
        {
            size_t q = ws;
            bool marker = false;
            if ((s[q] == L'-' || s[q] == L'*' || s[q] == L'+') && q + 1 < le && IsYamlSpace(s[q + 1]))
            {
                lx.emit(q, q + 1, SYN_KEYWORD);
                q += 2;
                marker = true;
            }
            else if (IsDigit(s[q]))
            {
                size_t d = q;
                while (d < le && IsDigit(s[d])) ++d;
                if (d < le && (s[d] == L'.' || s[d] == L')') && d + 1 < le && IsYamlSpace(s[d + 1]))
                {
                    lx.emit(q, d + 1, SYN_KEYWORD);
                    q = d + 2;
                    marker = true;
                }
            }
            if (marker)
            {
                while (q < le && IsYamlSpace(s[q])) ++q;
                if (q + 2 < le && s[q] == L'[' && s[q + 1] != L' ' && s[q + 2] == L']')
                {
                    lx.emit(q, q + 3, SYN_KEYWORD);
                    q += 3;
                    if (q < le && IsYamlSpace(s[q])) ++q;
                }
                ScanMarkdownInline(lx, q, le);
                lx.i = nextLine;
                continue;
            }
        }

        ScanMarkdownInline(lx, ws, le);
        lx.i = nextLine;
    }
}
