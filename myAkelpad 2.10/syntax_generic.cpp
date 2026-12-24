#include "syntax_lexer.h"
#include <cwchar>
#include <cwctype>
#include <string>

static bool IsBatchBoundaryBefore(const Lexer& lx)
{
    if (lx.i == lx.begin || lx.lineStart) return true;
    wchar_t prev = lx.s[lx.i - 1];
    return iswspace(prev) || prev == L'&' || prev == L'|' || prev == L'(' || prev == L')' || prev == L'@';
}

void ScanGeneric(Lexer& lx)
{
    const LanguageDef& d = lx.def;
    const uint32_t f = lx.flags;
    const wchar_t* s = lx.s;
    const size_t n = lx.end;
    std::wstring scratch;
    scratch.reserve(64);

    while (lx.i < n)
    {
        size_t start = lx.i;
        wchar_t c = s[lx.i];

        // New lines and whitespace
        if (c == L'\r' || c == L'\n')
        {
            ++lx.i;
            lx.lineStart = true;
            continue;
        }
        if (c == L' ' || c == L'\t' || c == L'\f' || c == L'\v' || c == 0xFEFF)
        {
            ++lx.i;
            continue;
        }

        bool handled = false;

        // Ruby =begin ... =end block comments
        if ((f & LX_RUBY_BLOCK) && lx.lineStart && lx.startsWith(L"=begin"))
        {
            size_t p = lx.i;
            while (p < n)
            {
                size_t ls = p;
                while (p < n && s[p] != L'\r' && s[p] != L'\n') ++p;
                bool isEnd = (p - ls >= 4 && wcsncmp(s + ls, L"=end", 4) == 0);
                if (p < n)
                {
                    if (s[p] == L'\r' && p + 1 < n && s[p + 1] == L'\n') p += 2;
                    else ++p;
                }
                if (isEnd) break;
            }
            lx.emit(start, p, SYN_COMMENT);
            lx.i = p;
            lx.lineStart = true;
            handled = true;
        }

        // Pascal compiler directives {$...} and (*$...*)
        if (!handled && (f & LX_PASCAL_DIRECTIVE) && c == L'{' && lx.i + 1 < n && s[lx.i + 1] == L'$')
        {
            size_t p = lx.i + 2;
            while (p < n && s[p] != L'}') ++p;
            if (p < n) ++p;
            lx.emit(start, p, SYN_PREPROCESSOR);
            lx.i = p;
            lx.lineStart = false;
            handled = true;
        }

        // Block comments
        if (!handled && d.blockStart && *d.blockStart && lx.startsWith(d.blockStart))
        {
            bool doc = false;
            if ((f & LX_DOC_COMMENTS) && d.blockStart[0] == L'/' && d.blockStart[1] == L'*')
            {
                if (lx.i + 2 < n && (s[lx.i + 2] == L'*' || s[lx.i + 2] == L'!') &&
                    !(lx.i + 3 < n && s[lx.i + 3] == L'/'))
                    doc = true;
            }
            size_t p = lx.i + wcslen(d.blockStart);
            int depth = 1;
            while (p < n)
            {
                if ((f & LX_NESTED_COMMENTS) && lx.startsWithAt(p, d.blockStart))
                {
                    ++depth;
                    p += wcslen(d.blockStart);
                    continue;
                }
                if (lx.startsWithAt(p, d.blockEnd))
                {
                    --depth;
                    p += wcslen(d.blockEnd);
                    if (depth == 0) break;
                    continue;
                }
                ++p;
            }
            lx.emit(start, p, doc ? SYN_DOC_COMMENT : SYN_COMMENT);
            lx.i = p;
            lx.lineStart = false;
            handled = true;
        }

        // Pascal (* ... *) comments
        if (!handled && (f & LX_PASCAL) && c == L'(' && lx.i + 1 < n && s[lx.i + 1] == L'*')
        {
            size_t p = lx.i + 2;
            while (p < n && !(s[p] == L'*' && p + 1 < n && s[p + 1] == L')'))
            {
                if (s[p] == L'(' && p + 1 < n && s[p + 1] == L'*' && (f & LX_NESTED_COMMENTS)) {}
                ++p;
            }
            if (p < n) p += 2;
            lx.emit(start, p, SYN_COMMENT);
            lx.i = p;
            lx.lineStart = false;
            handled = true;
        }

        // Ruby / Python / PHP / Shell line comments
        if (!handled)
        {
            for (int li = 0; li < 4 && d.lineComments[li]; ++li)
            {
                const wchar_t* lc = d.lineComments[li];
                if (!lx.startsWith(lc)) continue;
                if ((f & LX_PHP) && lc[0] == L'#' && lx.i + 1 < n && s[lx.i + 1] == L'[')
                    continue; // PHP attribute
                if ((f & LX_SHELL) && lc[0] == L'#' && lx.i > lx.begin)
                {
                    wchar_t prev = s[lx.i - 1];
                    bool boundary = iswspace(prev) || prev == L';' || prev == L'|' ||
                                    prev == L'&' || prev == L'(' || prev == L')' ||
                                    prev == L'{' || prev == L'}';
                    if (!boundary) continue;
                }
                size_t p = lx.i;
                while (p < n && s[p] != L'\r' && s[p] != L'\n') ++p;
                bool doc = false;
                if ((f & LX_DOC_COMMENTS) && lc[0] == L'/' && lc[1] == L'/')
                {
                    if (p > lx.i + 2 && (s[lx.i + 2] == L'/' || s[lx.i + 2] == L'!'))
                        doc = true;
                }
                lx.emit(start, p, doc ? SYN_DOC_COMMENT : SYN_COMMENT);
                lx.i = p;
                lx.lineStart = false;
                handled = true;
                break;
            }
        }

        // Batch special constructs
        if (!handled && (f & LX_BATCH))
        {
            if (c == L':' && lx.i + 1 < n && s[lx.i + 1] == L':')
            {
                size_t p = lx.i;
                while (p < n && s[p] != L'\r' && s[p] != L'\n') ++p;
                lx.emit(start, p, SYN_COMMENT);
                lx.i = p;
                lx.lineStart = false;
                handled = true;
            }
            else if (lx.lineStart && c == L':' && lx.i + 1 < n && IsIdentChar(s[lx.i + 1]))
            {
                size_t p = lx.i + 1;
                while (p < n && (IsIdentChar(s[p]) || s[p] == L'.')) ++p;
                lx.emit(start, p, SYN_ANNOTATION);
                lx.i = p;
                lx.lineStart = false;
                handled = true;
            }
            else if ((c == L'r' || c == L'R') && lx.startsWithAt(lx.i, L"rem") && IsBatchBoundaryBefore(lx))
            {
                wchar_t after = (lx.i + 3 < n) ? s[lx.i + 3] : 0;
                if (after == 0 || after == L'\r' || after == L'\n' || iswspace(after) ||
                    after == L'&' || after == L'|')
                {
                    size_t p = lx.i;
                    while (p < n && s[p] != L'\r' && s[p] != L'\n') ++p;
                    lx.emit(start, p, SYN_COMMENT);
                    lx.i = p;
                    lx.lineStart = false;
                    handled = true;
                }
            }
        }

        // PHP open/close tags
        if (!handled && (f & LX_PHP) && c == L'<')
        {
            if (lx.startsWith(L"<?php") || lx.startsWith(L"<?=") || lx.startsWith(L"<?"))
            {
                size_t len = lx.startsWith(L"<?php") ? 5 : (lx.startsWith(L"<?=") ? 3 : 2);
                lx.emit(start, lx.i + len, SYN_PREPROCESSOR);
                lx.i += len;
                lx.lineStart = false;
                handled = true;
            }
        }
        if (!handled && (f & LX_PHP) && c == L'?' && lx.startsWith(L"?>"))
        {
            lx.emit(start, lx.i + 2, SYN_PREPROCESSOR);
            lx.i += 2;
            lx.lineStart = false;
            handled = true;
        }

        // C/C++/C#/Objective-C preprocessor line
        if (!handled && (f & LX_PREPROCESSOR) && c == L'#' && lx.lineStart)
        {
            size_t p = lx.i;
            while (p < n && s[p] != L'\r' && s[p] != L'\n') ++p;
            lx.emit(start, p, SYN_PREPROCESSOR);
            lx.i = p;
            lx.lineStart = false;
            handled = true;
        }

        // PHP attribute #[...]
        if (!handled && (f & LX_PHP) && c == L'#' && lx.i + 1 < n && s[lx.i + 1] == L'[')
        {
            size_t p = lx.i + 2;
            int depth = 1;
            while (p < n && depth > 0)
            {
                if (s[p] == L'[') ++depth;
                else if (s[p] == L']') --depth;
                ++p;
            }
            lx.emit(start, p, SYN_ANNOTATION);
            lx.i = p;
            lx.lineStart = false;
            handled = true;
        }

        // Rust attributes #[...] / #![...]
        if (!handled && (f & LX_RUST) && c == L'#')
        {
            size_t p = lx.i;
            if (p + 1 < n && s[p + 1] == L'!') ++p;
            if (p + 1 < n && s[p + 1] == L'[')
            {
                p += 2;
                int depth = 1;
                while (p < n && depth > 0)
                {
                    if (s[p] == L'[') ++depth;
                    else if (s[p] == L']') --depth;
                    ++p;
                }
                lx.emit(start, p, SYN_ANNOTATION);
                lx.i = p;
                lx.lineStart = false;
                handled = true;
            }
        }

        // Java/Kotlin/Python/TypeScript decorators and annotations
        if (!handled && (f & LX_ANNOTATION) && c == L'@')
        {
            if (lx.i + 1 < n && (IsIdentStart(s[lx.i + 1]) || s[lx.i + 1] == L'@'))
            {
                size_t p = lx.i + 1;
                if (p < n && s[p] == L'@') ++p;
                while (p < n && (IsIdentChar(s[p]) || s[p] == L'.')) ++p;
                lx.emit(start, p, SYN_ANNOTATION);
                lx.i = p;
                lx.lineStart = false;
                handled = true;
            }
        }

        // Rust strings, byte strings, char literals and lifetimes
        if (!handled && (f & LX_RUST))
        {
            size_t p = lx.i;
            if ((s[p] == L'b' || s[p] == L'B') && p + 1 < n && (s[p + 1] == L'r' || s[p + 1] == L'R'))
                ++p;
            if ((s[p] == L'r' || s[p] == L'R') && p + 1 < n && (s[p + 1] == L'"' || s[p + 1] == L'#'))
            {
                size_t q = p + 1;
                int hashes = 0;
                while (q < n && s[q] == L'#') { ++hashes; ++q; }
                if (q < n && s[q] == L'"')
                {
                    ++q;
                    while (q < n)
                    {
                        if (s[q] == L'"')
                        {
                            int h = 0;
                            size_t r = q + 1;
                            while (r < n && h < hashes && s[r] == L'#') { ++h; ++r; }
                            if (h == hashes) { q = r; break; }
                        }
                        ++q;
                    }
                    lx.emit(start, q, SYN_STRING);
                    lx.i = q;
                    lx.lineStart = false;
                    handled = true;
                }
            }
            if (!handled && (s[p] == L'b' || s[p] == L'B') && p + 1 < n && (s[p + 1] == L'\'' || s[p + 1] == L'"'))
            {
                size_t q = p + 1;
                wchar_t quote = s[q];
                lx.i = q;
                ScanQuotedString(lx, start, quote, false, false, true, false, L'\\');
                lx.lineStart = false;
                handled = true;
            }
            if (!handled && s[p] == L'\'')
            {
                size_t q = p + 1;
                bool isChar = false;
                if (q < n)
                {
                    if (s[q] == L'\\' && q + 2 < n)
                    {
                        size_t r = q + 2;
                        while (r < n && r < q + 12 && s[r] != L'\'' && s[r] != L'\r' && s[r] != L'\n') ++r;
                        if (r < n && s[r] == L'\'') isChar = true;
                    }
                    else if (q + 1 < n && s[q + 1] == L'\'' && s[q] != L'\r' && s[q] != L'\n')
                    {
                        isChar = true;
                    }
                }
                if (isChar)
                {
                    ScanQuotedString(lx, start, L'\'', false, false, true, false, L'\\');
                    lx.lineStart = false;
                    handled = true;
                }
                else if (q < n && (IsIdentStart(s[q]) || s[q] == L'_'))
                {
                    size_t r = q;
                    while (r < n && IsIdentChar(s[r])) ++r;
                    lx.emit(start, r, SYN_TYPE);
                    lx.i = r;
                    lx.lineStart = false;
                    handled = true;
                }
            }
        }

        // Python string prefixes: r"...", f'...', rb"""..."""
        if (!handled && (f & LX_PY_PREFIX))
        {
            auto isPrefixChar = [](wchar_t ch)
            {
                return ch == L'r' || ch == L'R' || ch == L'b' || ch == L'B' ||
                       ch == L'u' || ch == L'U' || ch == L'f' || ch == L'F';
            };
            if (isPrefixChar(c))
            {
                size_t q = lx.i;
                if (q + 2 < n && isPrefixChar(s[q + 1]) && (s[q + 2] == L'"' || s[q + 2] == L'\''))
                    q += 2;
                else if (q + 1 < n && (s[q + 1] == L'"' || s[q + 1] == L'\''))
                    q += 1;
                if (q > lx.i)
                {
                    wchar_t quote = s[q];
                    bool triple = (q + 2 < n && s[q + 1] == quote && s[q + 2] == quote);
                    lx.i = q;
                    ScanQuotedString(lx, start, quote, triple, true, true, false, L'\\');
                    lx.lineStart = false;
                    handled = true;
                }
            }
        }

        // C# verbatim and interpolated strings
        if (!handled && (f & LX_CS_PREFIX) && (c == L'@' || c == L'$') && lx.i + 1 < n)
        {
            size_t q = lx.i + 1;
            bool verbatim = (c == L'@');
            if ((s[q] == L'@' || s[q] == L'$') && q + 1 < n)
            {
                if (s[q] == L'@') verbatim = true;
                ++q;
            }
            if (q < n && s[q] == L'"')
            {
                lx.i = q;
                ScanQuotedString(lx, start, L'"', false, true, !verbatim, verbatim, L'\\');
                lx.lineStart = false;
                handled = true;
            }
        }

        // C/C++ L"", u8"", R"delim(...)delim" prefixes
        if (!handled && (f & LX_CPP_PREFIX))
        {
            if (c == L'R' && lx.i + 1 < n && s[lx.i + 1] == L'"')
            {
                size_t q = lx.i + 2;
                size_t delimStart = q;
                while (q < n && s[q] != L'(' && s[q] != L'\r' && s[q] != L'\n') ++q;
                if (q < n && s[q] == L'(')
                {
                    std::wstring close = L")";
                    close.append(s + delimStart, q - delimStart);
                    close.push_back(L'"');
                    ++q;
                    while (q < n && !lx.startsWithAt(q, close.c_str())) ++q;
                    if (q < n) q += close.size();
                    lx.emit(start, q, SYN_STRING);
                    lx.i = q;
                    lx.lineStart = false;
                    handled = true;
                }
            }
            if (!handled && (c == L'L' || c == L'u' || c == L'U'))
            {
                size_t q = lx.i + 1;
                if (c == L'u' && q < n && s[q] == L'8') ++q;
                if (q < n && (s[q] == L'"' || s[q] == L'\''))
                {
                    wchar_t quote = s[q];
                    bool triple = (quote == L'"' && q + 2 < n && s[q + 1] == L'"' && s[q + 2] == L'"');
                    lx.i = q;
                    ScanQuotedString(lx, start, quote, triple, true, true, false, L'\\');
                    lx.lineStart = false;
                    handled = true;
                }
            }
        }

        // Objective-C @"..." literal
        if (!handled && (f & LX_AT_STRING) && c == L'@' && lx.i + 1 < n && s[lx.i + 1] == L'"')
        {
            lx.i++;
            ScanQuotedString(lx, start, L'"', false, false, true, false, L'\\');
            lx.lineStart = false;
            handled = true;
        }

        // Lua long strings [[...]] and [=[...]=]
        if (!handled && (f & LX_LUA) && c == L'[')
        {
            size_t q = lx.i + 1;
            int eq = 0;
            while (q < n && s[q] == L'=') { ++eq; ++q; }
            if (q < n && s[q] == L'[')
            {
                ++q;
                while (q < n)
                {
                    if (s[q] == L']')
                    {
                        size_t r = q + 1;
                        int h = 0;
                        while (r < n && h < eq && s[r] == L'=') { ++h; ++r; }
                        if (h == eq && r < n && s[r] == L']') { q = r + 1; break; }
                    }
                    ++q;
                }
                lx.emit(start, q, SYN_STRING);
                lx.i = q;
                lx.lineStart = false;
                handled = true;
            }
        }

        // Ordinary quoted strings
        if (!handled && (c == L'"' || c == L'\'' || c == L'`'))
        {
            bool isQuote = false;
            if (c == L'`')
                isQuote = (f & LX_BACKTICK) != 0;
            else
                isQuote = (d.quotes && wcschr(d.quotes, c) != nullptr);
            if (isQuote)
            {
                bool triple = ((f & LX_TRIPLE_QUOTES) && lx.i + 2 < n &&
                               s[lx.i + 1] == c && s[lx.i + 2] == c);
                bool multiline = (c == L'`') || triple;
                bool allowEscape = true;
                if (c == L'`') allowEscape = (f & LX_RAW_BACKTICK) == 0;
                if ((f & LX_DOUBLED_QUOTES) && c != L'"')
                    allowEscape = false;
                bool doubled = ((f & LX_DOUBLED_QUOTES) != 0) &&
                               (c == L'\'' || (f & LX_POWERSHELL) != 0);
                wchar_t esc = d.escapeChar ? d.escapeChar : L'\\';
                if ((f & LX_DOUBLED_QUOTES) && c == L'\'') esc = L'\\';
                ScanQuotedString(lx, start, c, triple, multiline, allowEscape, doubled, esc);
                lx.lineStart = false;
                handled = true;
            }
        }

        // Dollar variables: Shell, PowerShell, Makefile; PHP is handled below.
        if (!handled && (f & LX_DOLLAR_VAR) && c == L'$' && !(f & LX_PHP))
        {
            size_t p = lx.i + 1;
            if (p < n)
            {
                if (s[p] == L'{' || s[p] == L'(')
                {
                    wchar_t open = s[p], close = (open == L'{') ? L'}' : L')';
                    ++p;
                    int depth = 1;
                    while (p < n && depth > 0)
                    {
                        if (s[p] == open) ++depth;
                        else if (s[p] == close) { --depth; if (depth == 0) { ++p; break; } }
                        ++p;
                    }
                }
                else if (IsIdentStart(s[p]) && !IsDigit(s[p]))
                {
                    while (p < n && IsIdentChar(s[p])) ++p;
                }
                else if (IsDigit(s[p]) || wcschr(L"?$#@*!-", s[p]))
                {
                    ++p;
                }
            }
            if (p > lx.i + 1)
            {
                lx.emit(start, p, SYN_VARIABLE);
                lx.i = p;
                lx.lineStart = false;
                handled = true;
            }
        }

        // PHP variables $name
        if (!handled && (f & LX_PHP) && c == L'$' && lx.i + 1 < n && IsIdentStart(s[lx.i + 1]))
        {
            size_t p = lx.i + 1;
            while (p < n && IsIdentChar(s[p])) ++p;
            lx.emit(start, p, SYN_VARIABLE);
            lx.i = p;
            lx.lineStart = false;
            handled = true;
        }

        // Perl variables: $name, @name, %name
        if (!handled && (f & LX_PERL) && (c == L'$' || c == L'@' || c == L'%') && lx.i + 1 < n)
        {
            size_t p = lx.i + 1;
            if (IsIdentStart(s[p]) && !IsDigit(s[p]))
            {
                while (p < n && IsIdentChar(s[p])) ++p;
                lx.emit(start, p, SYN_VARIABLE);
                lx.i = p;
                lx.lineStart = false;
                handled = true;
            }
            else if (IsDigit(s[p]) || wcschr(L"$@%!?^&*+_", s[p]))
            {
                ++p;
                lx.emit(start, p, SYN_VARIABLE);
                lx.i = p;
                lx.lineStart = false;
                handled = true;
            }
        }

        // Batch %VAR%, %1, %~dp0
        if (!handled && (f & LX_PERCENT_VAR) && c == L'%' && lx.i + 1 < n)
        {
            size_t p = lx.i + 1;
            if (s[p] == L'~')
            {
                ++p;
                while (p < n && (IsIdentChar(s[p]) || s[p] == L'-')) ++p;
            }
            else if (s[p] == L'%' || s[p] == L'*' || IsDigit(s[p]))
            {
                ++p;
            }
            else
            {
                size_t q = p;
                while (q < n && (IsIdentChar(s[q]) || s[q] == L'-')) ++q;
                if (q < n && s[q] == L'%') p = q + 1;
                else p = lx.i + 1;
            }
            if (p > lx.i + 1)
            {
                lx.emit(start, p, SYN_VARIABLE);
                lx.i = p;
                lx.lineStart = false;
                handled = true;
            }
        }

        // Ruby symbols :name and @ivars / @@cvars / $globals
        if (!handled && (f & LX_RUBY))
        {
            if (c == L':' && lx.i + 1 < n && IsIdentStart(s[lx.i + 1]) &&
                !(lx.i + 2 < n && s[lx.i + 1] == L':' && s[lx.i + 2] == L':') &&
                !(lx.i > lx.begin && s[lx.i - 1] == L':'))
            {
                size_t p = lx.i + 1;
                while (p < n && IsIdentChar(s[p])) ++p;
                lx.emit(start, p, SYN_CONSTANT);
                lx.i = p;
                lx.lineStart = false;
                handled = true;
            }
            else if (c == L'@')
            {
                size_t p = lx.i + 1;
                if (p < n && s[p] == L'@') ++p;
                if (p < n && IsIdentStart(s[p]))
                {
                    while (p < n && IsIdentChar(s[p])) ++p;
                    lx.emit(start, p, SYN_VARIABLE);
                    lx.i = p;
                    lx.lineStart = false;
                    handled = true;
                }
            }
            else if (c == L'$' && lx.i + 1 < n && IsIdentStart(s[lx.i + 1]))
            {
                size_t p = lx.i + 1;
                while (p < n && IsIdentChar(s[p])) ++p;
                lx.emit(start, p, SYN_VARIABLE);
                lx.i = p;
                lx.lineStart = false;
                handled = true;
            }
        }

        // $hex numbers in Assembler / Pascal
        if (!handled && ((f & LX_ASM) || (f & LX_PASCAL)) && c == L'$' && lx.i + 1 < n && IsHexDigit(s[lx.i + 1]))
        {
            size_t p = lx.i + 1;
            while (p < n && (IsHexDigit(s[p]) || s[p] == L'_')) ++p;
            lx.emit(start, p, SYN_NUMBER);
            lx.i = p;
            lx.lineStart = false;
            handled = true;
        }

        // %binary numbers in Assembler
        if (!handled && (f & LX_ASM) && c == L'%' && lx.i + 1 < n &&
            (s[lx.i + 1] == L'0' || s[lx.i + 1] == L'1'))
        {
            size_t p = lx.i + 1;
            while (p < n && (s[p] == L'0' || s[p] == L'1' || s[p] == L'_')) ++p;
            lx.emit(start, p, SYN_NUMBER);
            lx.i = p;
            lx.lineStart = false;
            handled = true;
        }

        // Numbers
        if (!handled && (IsDigit(c) || (c == L'.' && lx.i + 1 < n && IsDigit(s[lx.i + 1]))))
        {
            ScanNumber(lx);
            lx.lineStart = false;
            handled = true;
        }

        // JavaScript / TypeScript regular expression literal heuristic
        if (!handled && (f & LX_JS_REGEX) && c == L'/')
        {
            bool canRegex = false;
            size_t q = lx.i;
            while (q > lx.begin && (s[q - 1] == L' ' || s[q - 1] == L'\t')) --q;
            if (q == lx.begin)
            {
                canRegex = true;
            }
            else
            {
                wchar_t prev = s[q - 1];
                if (wcschr(L"=(:,![&|?{};~+-*%^<>", prev) != nullptr)
                    canRegex = true;
                else if (IsIdentChar(prev))
                {
                    size_t w = q;
                    while (w > lx.begin && IsIdentChar(s[w - 1])) --w;
                    size_t wl = q - w;
                    canRegex = EqualsNoCase(s + w, wl, L"return") ||
                               EqualsNoCase(s + w, wl, L"case") ||
                               EqualsNoCase(s + w, wl, L"throw") ||
                               EqualsNoCase(s + w, wl, L"typeof") ||
                               EqualsNoCase(s + w, wl, L"instanceof") ||
                               EqualsNoCase(s + w, wl, L"in") ||
                               EqualsNoCase(s + w, wl, L"of") ||
                               EqualsNoCase(s + w, wl, L"new") ||
                               EqualsNoCase(s + w, wl, L"delete") ||
                               EqualsNoCase(s + w, wl, L"void") ||
                               EqualsNoCase(s + w, wl, L"yield") ||
                               EqualsNoCase(s + w, wl, L"await");
                }
            }
            if (canRegex && lx.i + 1 < n && s[lx.i + 1] != L'/' && s[lx.i + 1] != L'*')
            {
                size_t p = lx.i + 1;
                bool inClass = false;
                bool closed = false;
                while (p < n && s[p] != L'\r' && s[p] != L'\n')
                {
                    wchar_t ch = s[p];
                    if (ch == L'\\' && p + 1 < n) { p += 2; continue; }
                    if (ch == L'[') inClass = true;
                    else if (ch == L']') inClass = false;
                    else if (ch == L'/' && !inClass) { ++p; closed = true; break; }
                    ++p;
                }
                if (closed)
                {
                    while (p < n && iswalpha(s[p])) ++p;
                    lx.emit(start, p, SYN_STRING);
                    lx.i = p;
                    lx.lineStart = false;
                    handled = true;
                }
            }
        }

        // Identifiers and keywords
        if (!handled && (IsIdentStart(c) ||
            ((f & LX_ASM) && c == L'.' && lx.i + 1 < n && IsIdentStart(s[lx.i + 1]))))
        {
            size_t p = lx.i + 1;
            while (p < n)
            {
                wchar_t ch = s[p];
                if (IsIdentChar(ch)) { ++p; continue; }
                if ((f & LX_ASM) && (ch == L'.' || ch == L'?' || ch == L'@')) { ++p; continue; }
                if ((f & LX_BATCH) && (ch == L'-' || ch == L'.')) { ++p; continue; }
                if ((f & LX_DOCKER) && (ch == L'-' || ch == L'.')) { ++p; continue; }
                break;
            }
            wchar_t after = (p < n) ? s[p] : 0;
            bool nextIsParen = (after == L'(');
            bool nextIsBang = (after == L'!' && lx.lang == LANG_RUST);
            bool nextIsColon = (after == L':' && (f & LX_ASM));

            int style = LookupWordStyle(lx, s + lx.i, p - lx.i, scratch,
                                        nextIsParen, nextIsBang, nextIsColon);
            if (style != SYN_DEFAULT)
                lx.emit(start, p, style);
            lx.i = p;
            lx.lineStart = false;
            handled = true;
        }

        if (!handled)
        {
            ++lx.i;
            lx.lineStart = false;
        }
    }
}

// Line oriented Makefile lexer: targets, variable assignments, recipes.
void ScanMake(Lexer& lx)
{
    const wchar_t* s = lx.s;
    const size_t n = lx.end;
    std::wstring scratch;

    while (lx.i < n)
    {
        size_t lineStart = lx.i;
        size_t lineEnd = lineStart;
        while (lineEnd < n && s[lineEnd] != L'\r' && s[lineEnd] != L'\n') ++lineEnd;

        size_t p = lineStart;
        // Comment-only line
        size_t ws = p;
        while (ws < lineEnd && (s[ws] == L' ' || s[ws] == L'\t')) ++ws;
        if (ws >= lineEnd)
        {
            lx.i = (lineEnd < n) ? lineEnd + 1 : lineEnd;
            continue;
        }

        if (s[ws] == L'#')
        {
            lx.emit(ws, lineEnd, SYN_COMMENT);
            lx.i = (lineEnd < n) ? lineEnd + 1 : lineEnd;
            continue;
        }

        if (s[lineStart] == L'\t')
        {
            // Recipe line: handle variables and comments; leave commands plain.
            size_t q = lineStart;
            while (q < lineEnd)
            {
                if (s[q] == L'$' && q + 1 < lineEnd)
                {
                    size_t v = q + 1;
                    if (s[v] == L'(' || s[v] == L'{')
                    {
                        wchar_t close = (s[v] == L'(') ? L')' : L'}';
                        ++v;
                        while (v < lineEnd && s[v] != close) ++v;
                        if (v < lineEnd) ++v;
                    }
                    else if (s[v] == L'@' || s[v] == L'<' || s[v] == L'^' || s[v] == L'?')
                    {
                        ++v;
                    }
                    else if (IsIdentStart(s[v]))
                    {
                        while (v < lineEnd && IsIdentChar(s[v])) ++v;
                    }
                    lx.emit(q, v, SYN_VARIABLE);
                    q = v;
                    continue;
                }
                if (s[q] == L'#')
                {
                    lx.emit(q, lineEnd, SYN_COMMENT);
                    break;
                }
                ++q;
            }
            lx.i = (lineEnd < n) ? lineEnd + 1 : lineEnd;
            continue;
        }

        // Find assignment or rule colon at top level.
        size_t assign = lineEnd;
        size_t colon = lineEnd;
        for (size_t q = ws; q < lineEnd; ++q)
        {
            if (s[q] == L'#' && (q == ws || s[q - 1] == L' ' || s[q - 1] == L'\t')) break;
            if (s[q] == L'=' || (s[q] == L':' && q + 1 < lineEnd && s[q + 1] == L'='))
            {
                if (assign == lineEnd) assign = q;
            }
            if (s[q] == L':' && colon == lineEnd && !(q + 1 < lineEnd && s[q + 1] == L'='))
                colon = q;
        }

        if (assign < colon && assign < lineEnd)
        {
            // Variable assignment: left side is property, right side generic-ish values.
            lx.emit(ws, assign, SYN_PROPERTY);
            size_t q = assign;
            while (q < lineEnd)
            {
                if (s[q] == L'#')
                {
                    lx.emit(q, lineEnd, SYN_COMMENT);
                    break;
                }
                if (s[q] == L'$' && q + 1 < lineEnd)
                {
                    size_t v = q + 1;
                    if (s[v] == L'(' || s[v] == L'{')
                    {
                        wchar_t close = (s[v] == L'(') ? L')' : L'}';
                        ++v;
                        while (v < lineEnd && s[v] != close) ++v;
                        if (v < lineEnd) ++v;
                    }
                    else if (IsIdentStart(s[v]))
                    {
                        while (v < lineEnd && IsIdentChar(s[v])) ++v;
                    }
                    lx.emit(q, v, SYN_VARIABLE);
                    q = v;
                    continue;
                }
                if (s[q] == L'"' || s[q] == L'\'')
                {
                    wchar_t quote = s[q];
                    size_t e = q + 1;
                    while (e < lineEnd && s[e] != quote)
                    {
                        if (s[e] == L'\\' && e + 1 < lineEnd) ++e;
                        ++e;
                    }
                    if (e < lineEnd) ++e;
                    lx.emit(q, e, SYN_STRING);
                    q = e;
                    continue;
                }
                ++q;
            }
        }
        else if (colon < lineEnd)
        {
            // Rule target(s) before colon.
            size_t q = ws;
            while (q < colon)
            {
                while (q < colon && (s[q] == L' ' || s[q] == L'\t')) ++q;
                size_t t = q;
                while (q < colon && s[q] != L' ' && s[q] != L'\t') ++q;
                if (q > t)
                {
                    int style = LookupWordStyle(lx, s + t, q - t, scratch, false, false, false);
                    lx.emit(t, q, style != SYN_DEFAULT ? style : SYN_FUNCTION);
                }
            }
            // Prerequisites and inline command after colon.
            size_t e = lineEnd;
            for (size_t k = colon + 1; k < lineEnd; ++k)
            {
                if (s[k] == L'#')
                {
                    e = k;
                    lx.emit(k, lineEnd, SYN_COMMENT);
                    break;
                }
                if (s[k] == L'$' && k + 1 < lineEnd)
                {
                    size_t v = k + 1;
                    if (s[v] == L'(' || s[v] == L'{')
                    {
                        wchar_t close = (s[v] == L'(') ? L')' : L'}';
                        ++v;
                        while (v < e && s[v] != close) ++v;
                        if (v < e) ++v;
                    }
                    else if (IsIdentStart(s[v]))
                    {
                        while (v < e && IsIdentChar(s[v])) ++v;
                    }
                    lx.emit(k, v, SYN_VARIABLE);
                    k = v - 1;
                    continue;
                }
            }
            (void)e;
        }
        else
        {
            // Standalone directive or word
            size_t q = ws;
            size_t t = q;
            while (q < lineEnd && !iswspace(s[q])) ++q;
            if (q > t)
            {
                int style = LookupWordStyle(lx, s + t, q - t, scratch, false, false, false);
                if (style != SYN_DEFAULT) lx.emit(t, q, style);
            }
        }

        lx.i = (lineEnd < n) ? lineEnd + 1 : lineEnd;
    }
}
