#pragma once

#include "syntax_internal.h"
#include <unordered_set>
#include <vector>

struct WordBucket
{
    std::unordered_set<std::wstring> words;
    bool ci = false;

    void init(const wchar_t* list, bool caseInsensitive);
    bool contains(const wchar_t* text, size_t len, std::wstring& scratch) const;
};

struct RuntimeLanguage
{
    bool ready = false;
    WordBucket keywords;
    WordBucket types;
    WordBucket constants;
    WordBucket builtins;
};

RuntimeLanguage& GetRuntime(int language);

struct Lexer
{
    const wchar_t* s;
    size_t begin;
    size_t end;
    size_t i;
    size_t base;
    size_t textLen;
    int lang;
    uint32_t flags;
    const LanguageDef& def;
    const RuntimeLanguage& rt;
    const SyntaxTheme& theme;
    std::vector<HighlightRun>& out;
    bool lineStart;

    Lexer(const std::wstring& text, size_t rangeBegin, size_t rangeEnd,
          int language, const SyntaxTheme& syntaxTheme,
          std::vector<HighlightRun>& runs);
    Lexer(const wchar_t* text, size_t textLength, size_t rangeBegin, size_t rangeEnd,
          int language, const SyntaxTheme& syntaxTheme,
          std::vector<HighlightRun>& runs);

    bool startsWith(const wchar_t* lit) const
    {
        size_t pos = i;
        if (!lit) return false;
        for (; *lit; ++lit, ++pos)
        {
            if (pos >= end || s[pos] != *lit) return false;
        }
        return true;
    }

    bool startsWithAt(size_t pos, const wchar_t* lit) const
    {
        if (!lit) return false;
        for (; *lit; ++lit, ++pos)
        {
            if (pos >= end || s[pos] != *lit) return false;
        }
        return true;
    }

    void emit(size_t start, size_t stop, int style);
    void emitToken(size_t stop, int style) { emit(i, stop, style); i = stop; }
    void skipLine();
};

bool IsIdentStart(wchar_t c);
bool IsIdentChar(wchar_t c);
bool IsHexDigit(wchar_t c);
bool IsDigit(wchar_t c);
wchar_t ToLowerCh(wchar_t c);
bool EqualsNoCase(const wchar_t* s, size_t len, const wchar_t* literal);

// Shared scanners; they advance lx.i past the consumed token.
void ScanNumber(Lexer& lx);
void ScanQuotedString(Lexer& lx, size_t start, wchar_t quote, bool triple,
                      bool multiline, bool allowEscape, bool doubled,
                      wchar_t escapeChar);
int LookupWordStyle(Lexer& lx, const wchar_t* text, size_t len,
                    std::wstring& scratch, bool nextIsParen, bool nextIsBang,
                    bool nextIsColon);
void ScanGeneric(Lexer& lx);
void ScanMarkup(Lexer& lx);
void ScanCss(Lexer& lx);
void ScanJson(Lexer& lx);
void ScanYaml(Lexer& lx);
void ScanIni(Lexer& lx);
void ScanMarkdown(Lexer& lx);
void ScanMake(Lexer& lx);
