#include "syntax_internal.h"
#include <algorithm>
#include <cwctype>
#include <initializer_list>

static SyntaxTheme MakeTheme(const wchar_t* id, const wchar_t* name,
                             COLORREF bg, COLORREF fg,
                             std::initializer_list<COLORREF> colors,
                             DWORD boldMask, DWORD italicMask)
{
    SyntaxTheme t = {};
    t.id = id;
    t.name = name;
    t.background = bg;
    t.foreground = fg;
    int i = 0;
    for (COLORREF c : colors)
    {
        if (i < SYN_COUNT)
            t.colors[i++] = c;
    }
    while (i < SYN_COUNT)
        t.colors[i++] = fg;
    t.boldMask = boldMask;
    t.italicMask = italicMask;
    return t;
}

static const SyntaxTheme g_themes[] =
{
    // IDEA Light (IntelliJ default light scheme)
    MakeTheme(L"idea-light", L"IDEA Light", RGB(255, 255, 255), RGB(8, 8, 8),
    {
        RGB(8, 8, 8),       // SYN_DEFAULT
        RGB(0, 51, 179),    // SYN_KEYWORD       #0033B3
        RGB(0, 51, 179),    // SYN_TYPE          #0033B3
        RGB(6, 125, 23),    // SYN_STRING        #067D17
        RGB(23, 80, 235),   // SYN_NUMBER        #1750EB
        RGB(140, 140, 140), // SYN_COMMENT       #8C8C8C
        RGB(140, 140, 140), // SYN_DOC_COMMENT   #8C8C8C
        RGB(158, 136, 13),  // SYN_PREPROCESSOR  #9E880D
        RGB(158, 136, 13),  // SYN_ANNOTATION    #9E880D
        RGB(0, 98, 122),    // SYN_FUNCTION      #00627A
        RGB(0, 0, 0),       // SYN_CLASS
        RGB(135, 16, 148),  // SYN_CONSTANT      #871094
        RGB(0, 51, 179),    // SYN_TAG           #0033B3
        RGB(23, 74, 212),   // SYN_ATTRIBUTE     #174AD4
        RGB(6, 125, 23),    // SYN_ATTRIBUTE_VALUE #067D17
        RGB(135, 16, 148),  // SYN_PROPERTY      #871094
        RGB(135, 16, 148),  // SYN_VARIABLE      #871094
        RGB(0, 51, 179),    // SYN_HEADING       #0033B3
        RGB(23, 80, 235),   // SYN_LINK          #1750EB
        RGB(6, 125, 23),    // SYN_CODE          #067D17
        RGB(140, 140, 140), // SYN_QUOTE         #8C8C8C
        RGB(200, 30, 30)    // SYN_INVALID
    },
    (1u << SYN_KEYWORD) | (1u << SYN_HEADING) | (1u << SYN_TAG),
    (1u << SYN_DOC_COMMENT) | (1u << SYN_QUOTE)),

    // IDEA Dark (Darcula / new dark UI palette)
    MakeTheme(L"idea-dark", L"IDEA Dark", RGB(43, 43, 43), RGB(169, 183, 198),
    {
        RGB(169, 183, 198), // SYN_DEFAULT       #A9B7C6
        RGB(204, 120, 50),  // SYN_KEYWORD       #CC7832
        RGB(204, 120, 50),  // SYN_TYPE          #CC7832
        RGB(106, 135, 89),  // SYN_STRING        #6A8759
        RGB(104, 151, 187), // SYN_NUMBER        #6897BB
        RGB(128, 128, 128), // SYN_COMMENT       #808080
        RGB(128, 128, 128), // SYN_DOC_COMMENT   #808080
        RGB(187, 181, 41),  // SYN_PREPROCESSOR  #BBB529
        RGB(187, 181, 41),  // SYN_ANNOTATION    #BBB529
        RGB(255, 198, 109), // SYN_FUNCTION      #FFC66D
        RGB(169, 183, 198), // SYN_CLASS
        RGB(152, 118, 170), // SYN_CONSTANT      #9876AA
        RGB(232, 191, 106), // SYN_TAG           #E8BF6A
        RGB(186, 186, 186), // SYN_ATTRIBUTE     #BABABA
        RGB(106, 135, 89),  // SYN_ATTRIBUTE_VALUE #6A8759
        RGB(152, 118, 170), // SYN_PROPERTY      #9876AA
        RGB(152, 118, 170), // SYN_VARIABLE      #9876AA
        RGB(255, 198, 109), // SYN_HEADING       #FFC66D
        RGB(40, 123, 222),  // SYN_LINK          #287BDE
        RGB(165, 194, 97),  // SYN_CODE          #A5C261
        RGB(128, 128, 128), // SYN_QUOTE         #808080
        RGB(255, 107, 104)  // SYN_INVALID
    },
    (1u << SYN_KEYWORD) | (1u << SYN_HEADING) | (1u << SYN_TAG),
    (1u << SYN_DOC_COMMENT) | (1u << SYN_QUOTE))
};

int SyntaxThemeCount()
{
    return (int)(sizeof(g_themes) / sizeof(g_themes[0]));
}

const SyntaxTheme& GetSyntaxTheme(int index)
{
    if (index < 0 || index >= SyntaxThemeCount())
        index = 0;
    return g_themes[index];
}

int DefaultSyntaxThemeIndex()
{
    return 0; // IDEA Light
}

int LanguageCount()
{
    return LANG_COUNT;
}

const wchar_t* LanguageName(int language)
{
    if (language < 0 || language >= LANG_COUNT)
        language = LANG_PLAIN;
    return g_languageDefs[language].name;
}

static std::wstring LowerCopy(const std::wstring& s)
{
    std::wstring r = s;
    for (wchar_t& c : r)
        c = (wchar_t)towlower(c);
    return r;
}

int DetectLanguage(const wchar_t* path, const std::wstring& text)
{
    std::wstring ext;
    std::wstring fileName;
    if (path && *path)
    {
        std::wstring p = path;
        size_t slash = p.find_last_of(L"\\/");
        fileName = (slash == std::wstring::npos) ? p : p.substr(slash + 1);
        size_t dot = fileName.find_last_of(L'.');
        if (dot != std::wstring::npos)
            ext = LowerCopy(fileName.substr(dot + 1));
        std::wstring lowerName = LowerCopy(fileName);

        for (int lang = 1; lang < LANG_COUNT; ++lang)
        {
            const LanguageDef& d = g_languageDefs[lang];
            if (d.filenames && *d.filenames)
            {
                std::wstring names = d.filenames;
                size_t pos = 0;
                while (pos < names.size())
                {
                    size_t end = names.find(L' ', pos);
                    if (end == std::wstring::npos) end = names.size();
                    if (end > pos)
                    {
                        std::wstring one = LowerCopy(names.substr(pos, end - pos));
                        if (lowerName == one || lowerName.rfind(one + L".", 0) == 0)
                            return lang;
                    }
                    pos = end + 1;
                }
            }
        }
        if (!ext.empty())
        {
            for (int lang = 1; lang < LANG_COUNT; ++lang)
            {
                const LanguageDef& d = g_languageDefs[lang];
                if (!d.extensions || !*d.extensions) continue;
                std::wstring exts = d.extensions;
                size_t pos = 0;
                while (pos < exts.size())
                {
                    size_t end = exts.find(L' ', pos);
                    if (end == std::wstring::npos) end = exts.size();
                    if (end > pos && exts.compare(pos, end - pos, ext) == 0)
                        return lang;
                    pos = end + 1;
                }
            }
        }
    }

    // Shebang detection for extension-less scripts.
    if (text.size() >= 2 && text[0] == L'#' && text[1] == L'!')
    {
        size_t eol = text.find_first_of(L"\r\n");
        std::wstring line = LowerCopy(text.substr(0, eol == std::wstring::npos ? 160 : std::min<size_t>(eol, 160)));
        struct { const wchar_t* needle; int lang; } shebangs[] =
        {
            { L"python", LANG_PYTHON }, { L"pypy", LANG_PYTHON },
            { L"node", LANG_JAVASCRIPT }, { L"deno", LANG_TYPESCRIPT }, { L"bun", LANG_TYPESCRIPT },
            { L"bash", LANG_SHELL }, { L"/sh", LANG_SHELL }, { L"zsh", LANG_SHELL }, { L"fish", LANG_SHELL },
            { L"ruby", LANG_RUBY }, { L"perl", LANG_PERL }, { L"php", LANG_PHP },
            { L"lua", LANG_LUA }, { L"pwsh", LANG_POWERSHELL }, { L"powershell", LANG_POWERSHELL },
            { L"groovy", LANG_GROOVY }, { L"scala", LANG_SCALA }
        };
        for (const auto& s : shebangs)
        {
            if (line.find(s.needle) != std::wstring::npos)
                return s.lang;
        }
    }
    return LANG_PLAIN;
}

void HighlightText(const std::wstring& text, int language,
                   const SyntaxTheme& theme, std::vector<HighlightRun>& out)
{
    out.clear();
    if (language <= LANG_PLAIN || language >= LANG_COUNT || text.empty())
        return;
    LexText(text, language, theme, out);
}
