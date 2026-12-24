#include "syntax_lexer.h"
#include <cwctype>
#include <algorithm>

void WordBucket::init(const wchar_t* list, bool caseInsensitive)
{
    words.clear();
    ci = caseInsensitive;
    if (!list) return;
    const wchar_t* p = list;
    while (*p)
    {
        while (*p && iswspace(*p)) ++p;
        if (!*p) break;
        const wchar_t* start = p;
        while (*p && !iswspace(*p)) ++p;
        std::wstring w(start, p - start);
        if (ci)
            for (wchar_t& c : w) c = (wchar_t)towlower(c);
        words.insert(std::move(w));
    }
}

bool WordBucket::contains(const wchar_t* text, size_t len, std::wstring& scratch) const
{
    if (words.empty()) return false;
    scratch.assign(text, len);
    if (ci)
    {
        for (wchar_t& c : scratch)
            c = (wchar_t)towlower(c);
    }
    return words.find(scratch) != words.end();
}

RuntimeLanguage& GetRuntime(int language)
{
    static std::vector<RuntimeLanguage> runtimes(LANG_COUNT);
    if (language < 0 || language >= LANG_COUNT) language = LANG_PLAIN;
    RuntimeLanguage& rt = runtimes[language];
    if (!rt.ready)
    {
        const LanguageDef& d = g_languageDefs[language];
        rt.keywords.init(d.keywords, d.caseInsensitive);
        rt.types.init(d.types, d.caseInsensitive);
        rt.constants.init(d.constants, d.caseInsensitive);
        rt.builtins.init(d.builtins, d.caseInsensitive);
        rt.ready = true;
    }
    return rt;
}

Lexer::Lexer(const std::wstring& text, size_t rangeBegin, size_t rangeEnd,
             int language, const SyntaxTheme& syntaxTheme,
             std::vector<HighlightRun>& runs)
    : Lexer(text.c_str(), text.size(), rangeBegin, rangeEnd, language, syntaxTheme, runs)
{
}

Lexer::Lexer(const wchar_t* text, size_t textLength, size_t rangeBegin, size_t rangeEnd,
             int language, const SyntaxTheme& syntaxTheme,
             std::vector<HighlightRun>& runs)
    : s(text), begin(std::min(rangeBegin, textLength)),
      end(std::min(rangeEnd, textLength)), i(begin), base(begin),
      textLen(textLength),
      lang(language), flags(g_languageDefs[language].flags),
      def(g_languageDefs[language]), rt(GetRuntime(language)),
      theme(syntaxTheme), out(runs), lineStart(begin == 0)
{
    if (i > end) i = end;
    if (begin > 0)
    {
        wchar_t prev = s[begin - 1];
        lineStart = (prev == L'\r' || prev == L'\n');
    }
}

void Lexer::emit(size_t start, size_t stop, int style)
{
    if (style <= SYN_DEFAULT || style >= SYN_COUNT || stop <= start) return;
    if (start < begin) start = begin;
    if (stop > end) stop = end;
    if (stop <= start) return;

    COLORREF color = theme.colors[style];
    bool bold = (theme.boldMask & (1u << style)) != 0;
    bool italic = (theme.italicMask & (1u << style)) != 0;
    if (color == theme.foreground && !bold && !italic)
        return;

    if (!out.empty())
    {
        HighlightRun& back = out.back();
        if (back.style == style && (size_t)(back.start + back.length) == start)
        {
            back.length += (int)(stop - start);
            return;
        }
    }
    HighlightRun r;
    r.start = (int)start;
    r.length = (int)(stop - start);
    r.style = style;
    out.push_back(r);
}

bool IsIdentStart(wchar_t c)
{
    return (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') ||
           c == L'_' || c == L'$' || (unsigned)c >= 0x80;
}

bool IsIdentChar(wchar_t c)
{
    return IsIdentStart(c) || IsDigit(c);
}

bool IsHexDigit(wchar_t c)
{
    return (c >= L'0' && c <= L'9') || (c >= L'a' && c <= L'f') ||
           (c >= L'A' && c <= L'F');
}

bool IsDigit(wchar_t c)
{
    return c >= L'0' && c <= L'9';
}

wchar_t ToLowerCh(wchar_t c)
{
    if (c >= L'A' && c <= L'Z') return (wchar_t)(c + 32);
    return c;
}

bool EqualsNoCase(const wchar_t* s, size_t len, const wchar_t* literal)
{
    size_t i = 0;
    for (; i < len && literal[i]; ++i)
    {
        if (ToLowerCh(s[i]) != ToLowerCh(literal[i]))
            return false;
    }
    return i == len && literal[i] == 0;
}

void Lexer::skipLine()
{
    while (i < end && s[i] != L'\r' && s[i] != L'\n')
        ++i;
}

void ScanNumber(Lexer& lx)
{
    size_t start = lx.i;
    const wchar_t* s = lx.s;
    size_t n = lx.end;
    size_t p = lx.i;

    auto digits = [&](bool (*pred)(wchar_t))
    {
        while (p < n)
        {
            wchar_t c = s[p];
            if (pred(c) || c == L'_')
            {
                ++p;
            }
            else if (c == L'\'' && p + 1 < n && pred(s[p + 1]))
            {
                ++p;
            }
            else break;
        }
    };

    if (s[p] == L'0' && p + 1 < n && (s[p + 1] == L'x' || s[p + 1] == L'X'))
    {
        p += 2;
        digits(IsHexDigit);
    }
    else if (s[p] == L'0' && p + 1 < n && (s[p + 1] == L'b' || s[p + 1] == L'B'))
    {
        p += 2;
        while (p < n && (s[p] == L'0' || s[p] == L'1' || s[p] == L'_')) ++p;
    }
    else if (s[p] == L'0' && p + 1 < n && (s[p + 1] == L'o' || s[p + 1] == L'O'))
    {
        p += 2;
        while (p < n && ((s[p] >= L'0' && s[p] <= L'7') || s[p] == L'_')) ++p;
    }
    else
    {
        digits(IsDigit);
        if (p < n && s[p] == L'.' && p + 1 < n && IsDigit(s[p + 1]))
        {
            ++p;
            digits(IsDigit);
        }
        if (p < n && (s[p] == L'e' || s[p] == L'E'))
        {
            size_t q = p + 1;
            if (q < n && (s[q] == L'+' || s[q] == L'-')) ++q;
            if (q < n && IsDigit(s[q]))
            {
                p = q;
                digits(IsDigit);
            }
        }
    }

    // Type suffixes: u, l, f, f32, m, d, j, ul, etc.
    while (p < n)
    {
        wchar_t c = s[p];
        if ((c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') ||
            (c >= L'0' && c <= L'9') || c == L'_')
        {
            // Do not swallow a dot-separated member name, and keep '.' out.
            ++p;
        }
        else break;
    }

    lx.emit(start, p, SYN_NUMBER);
    lx.i = p;
}

void ScanQuotedString(Lexer& lx, size_t start, wchar_t quote, bool triple,
                      bool multiline, bool allowEscape, bool doubled,
                      wchar_t escapeChar)
{
    const wchar_t* s = lx.s;
    size_t n = lx.end;
    size_t p = lx.i;

    if (triple)
    {
        p += 3;
        while (p < n)
        {
            if (s[p] == quote && p + 2 < n && s[p + 1] == quote && s[p + 2] == quote)
            {
                p += 3;
                break;
            }
            if (allowEscape && s[p] == escapeChar && p + 1 < n)
            {
                p += 2;
                continue;
            }
            ++p;
        }
    }
    else
    {
        ++p; // opening quote
        while (p < n)
        {
            wchar_t c = s[p];
            if (allowEscape && c == escapeChar && p + 1 < n)
            {
                p += 2;
                continue;
            }
            if (c == quote)
            {
                if (doubled && p + 1 < n && s[p + 1] == quote)
                {
                    p += 2;
                    continue;
                }
                ++p;
                break;
            }
            if (!multiline && (c == L'\r' || c == L'\n'))
                break;
            ++p;
        }
    }

    lx.emit(start, p, SYN_STRING);
    lx.i = p;
}

static bool IsUpperConstant(const wchar_t* s, size_t len)
{
    if (len < 2) return false;
    bool hasLetter = false;
    for (size_t i = 0; i < len; ++i)
    {
        wchar_t c = s[i];
        if (c >= L'a' && c <= L'z') return false;
        if (c >= L'A' && c <= L'Z') hasLetter = true;
        else if (!(IsDigit(c) || c == L'_')) return false;
    }
    return hasLetter;
}

int LookupWordStyle(Lexer& lx, const wchar_t* text, size_t len,
                    std::wstring& scratch, bool nextIsParen, bool nextIsBang,
                    bool nextIsColon)
{
    const RuntimeLanguage& rt = lx.rt;
    if (rt.keywords.contains(text, len, scratch))
        return SYN_KEYWORD;
    if (rt.types.contains(text, len, scratch))
        return SYN_TYPE;
    if (rt.constants.contains(text, len, scratch))
        return SYN_CONSTANT;
    if (rt.builtins.contains(text, len, scratch))
        return SYN_FUNCTION;
    if ((lx.flags & LX_UPPER_CONST) && IsUpperConstant(text, len))
        return SYN_CONSTANT;
    if (nextIsBang && lx.lang == LANG_RUST)
        return SYN_FUNCTION;
    if (nextIsColon && (lx.flags & LX_ASM))
        return SYN_FUNCTION;
    if (nextIsParen && (lx.flags & LX_FUNC_CALL))
        return SYN_FUNCTION;
    return SYN_DEFAULT;
}

void LexText(const std::wstring& text, int language,
             const SyntaxTheme& theme, std::vector<HighlightRun>& out)
{
    if (language <= LANG_PLAIN || language >= LANG_COUNT)
        return;
    Lexer lx(text, 0, text.size(), language, theme, out);
    const LanguageDef& d = g_languageDefs[language];
    switch (d.kind)
    {
        case LK_MARKUP:   ScanMarkup(lx); break;
        case LK_CSS:      ScanCss(lx); break;
        case LK_JSON:     ScanJson(lx); break;
        case LK_YAML:     ScanYaml(lx); break;
        case LK_INI:      ScanIni(lx); break;
        case LK_MARKDOWN: ScanMarkdown(lx); break;
        default:
            if (d.flags & LX_MAKE)
                ScanMake(lx);
            else
                ScanGeneric(lx);
            break;
    }
}
