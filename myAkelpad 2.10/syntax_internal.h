#pragma once

#include "syntax.h"
#include <cstdint>
#include <unordered_set>
#include <string_view>

enum LexKind
{
    LK_GENERIC = 0,
    LK_MARKUP,
    LK_CSS,
    LK_JSON,
    LK_YAML,
    LK_INI,
    LK_MARKDOWN
};

enum LexFlags : uint32_t
{
    LX_NONE             = 0,
    LX_NESTED_COMMENTS  = 1u << 0,
    LX_DOC_COMMENTS     = 1u << 1,
    LX_PREPROCESSOR     = 1u << 2,
    LX_ANNOTATION       = 1u << 3,
    LX_FUNC_CALL        = 1u << 4,
    LX_UPPER_CONST      = 1u << 5,
    LX_TRIPLE_QUOTES    = 1u << 6,
    LX_BACKTICK         = 1u << 7,
    LX_RAW_BACKTICK     = 1u << 8,
    LX_DOLLAR_VAR       = 1u << 9,
    LX_PERCENT_VAR      = 1u << 10,
    LX_PY_PREFIX        = 1u << 11,
    LX_CS_PREFIX        = 1u << 12,
    LX_CPP_PREFIX       = 1u << 13,
    LX_RUST             = 1u << 14,
    LX_BATCH            = 1u << 15,
    LX_ASM              = 1u << 16,
    LX_DOCKER           = 1u << 17,
    LX_JS_REGEX         = 1u << 18,
    LX_RUBY             = 1u << 19,
    LX_PHP              = 1u << 20,
    LX_PASCAL           = 1u << 21,
    LX_LUA              = 1u << 22,
    LX_PERL             = 1u << 23,
    LX_SHELL            = 1u << 24,
    LX_POWERSHELL       = 1u << 25,
    LX_DOUBLED_QUOTES   = 1u << 26,
    LX_AT_STRING        = 1u << 27,
    LX_OBJC             = 1u << 28,
    LX_RUBY_BLOCK       = 1u << 29,
    LX_MAKE             = 1u << 30,
    LX_PASCAL_DIRECTIVE = 1u << 31
};

struct LanguageDef
{
    const wchar_t* name;
    const wchar_t* extensions;   // space separated, lower case, without dot
    const wchar_t* filenames;    // space separated exact names (optional)
    int kind;
    uint32_t flags;
    const wchar_t* lineComments[4];
    const wchar_t* blockStart;
    const wchar_t* blockEnd;
    const wchar_t* quotes;       // characters that open single-line strings
    wchar_t escapeChar;          // '\' by default
    bool caseInsensitive;
    const wchar_t* keywords;
    const wchar_t* types;
    const wchar_t* constants;
    const wchar_t* builtins;
};

extern const LanguageDef g_languageDefs[LANG_COUNT];

void LexText(const std::wstring& text, int language,
             const SyntaxTheme& theme, std::vector<HighlightRun>& out);
