#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <string>
#include <vector>

// Token styles used by the highlighter.  The actual colors come from a
// SyntaxTheme so the lexer stays independent of the paint colors.
enum SyntaxStyle
{
    SYN_DEFAULT = 0,
    SYN_KEYWORD,
    SYN_TYPE,
    SYN_STRING,
    SYN_NUMBER,
    SYN_COMMENT,
    SYN_DOC_COMMENT,
    SYN_PREPROCESSOR,
    SYN_ANNOTATION,
    SYN_FUNCTION,
    SYN_CLASS,
    SYN_CONSTANT,
    SYN_TAG,
    SYN_ATTRIBUTE,
    SYN_ATTRIBUTE_VALUE,
    SYN_PROPERTY,
    SYN_VARIABLE,
    SYN_HEADING,
    SYN_LINK,
    SYN_CODE,
    SYN_QUOTE,
    SYN_INVALID,
    SYN_COUNT
};

struct SyntaxTheme
{
    const wchar_t* id;
    const wchar_t* name;
    COLORREF background;
    COLORREF foreground;
    COLORREF colors[SYN_COUNT];
    DWORD boldMask;
    DWORD italicMask;
};

int SyntaxThemeCount();
const SyntaxTheme& GetSyntaxTheme(int index);
int DefaultSyntaxThemeIndex();

enum LanguageId
{
    LANG_PLAIN = 0,
    LANG_C,
    LANG_CPP,
    LANG_CSHARP,
    LANG_JAVA,
    LANG_KOTLIN,
    LANG_SCALA,
    LANG_GROOVY,
    LANG_PYTHON,
    LANG_JAVASCRIPT,
    LANG_TYPESCRIPT,
    LANG_PHP,
    LANG_GO,
    LANG_RUST,
    LANG_SWIFT,
    LANG_DART,
    LANG_RUBY,
    LANG_LUA,
    LANG_PERL,
    LANG_SHELL,
    LANG_POWERSHELL,
    LANG_SQL,
    LANG_HTML,
    LANG_XML,
    LANG_CSS,
    LANG_SCSS,
    LANG_JSON,
    LANG_YAML,
    LANG_MARKDOWN,
    LANG_INI,
    LANG_TOML,
    LANG_BATCH,
    LANG_PASCAL,
    LANG_ASM,
    LANG_OBJC,
    LANG_DOCKERFILE,
    LANG_MAKEFILE,
    LANG_COUNT
};

struct HighlightRun
{
    int start;
    int length;
    int style;
};

int LanguageCount();
const wchar_t* LanguageName(int language);
int DetectLanguage(const wchar_t* path, const std::wstring& text);

// Produces non-overlapping runs in wchar_t offsets for a RichEdit text.
// Text is the plain text returned by TOM (paragraph breaks are \r).
void HighlightText(const std::wstring& text, int language,
                   const SyntaxTheme& theme, std::vector<HighlightRun>& out);
