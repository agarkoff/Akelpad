#include "syntax_internal.h"

// Positional initialisation keeps this table compatible with C++17 compilers.
// Columns: name, extensions, filenames, kind, flags, lineComments[4],
//          blockStart, blockEnd, quotes, escapeChar, caseInsensitive,
//          keywords, types, constants, builtins

const LanguageDef g_languageDefs[LANG_COUNT] =
{
    // LANG_PLAIN
    {
        L"Обычный текст", L"txt log text nfo", L"",
        LK_GENERIC, LX_NONE,
        { nullptr }, nullptr, nullptr, L"", L'\\', false,
        L"", L"", L"", L""
    },
    // LANG_C
    {
        L"C", L"c", L"",
        LK_GENERIC, LX_PREPROCESSOR | LX_FUNC_CALL | LX_UPPER_CONST | LX_DOC_COMMENTS,
        { L"//", nullptr }, L"/*", L"*/", L"\"'", L'\\', false,
        L"auto break case const continue default do else enum extern for goto if inline register restrict return sizeof static struct switch typedef union volatile while "
        L"_Alignas _Alignof _Atomic _Generic _Imaginary _Noreturn _Static_assert _Thread_local",
        L"void char short int long float double signed unsigned bool _Bool _Complex size_t ptrdiff_t "
        L"int8_t int16_t int32_t int64_t uint8_t uint16_t uint32_t uint64_t wchar_t FILE",
        L"NULL true false",
        L"printf scanf sprintf snprintf malloc calloc realloc free memcpy memmove memset strlen strcmp strcpy strncpy"
    },
    // LANG_CPP
    {
        L"C++", L"cpp cc cxx c++ hpp hh hxx h++ h inl ipp tpp", L"",
        LK_GENERIC, LX_PREPROCESSOR | LX_FUNC_CALL | LX_UPPER_CONST | LX_DOC_COMMENTS | LX_CPP_PREFIX,
        { L"//", nullptr }, L"/*", L"*/", L"\"'", L'\\', false,
        L"alignas alignof and and_eq asm auto bitand bitor break case catch class compl concept const consteval constexpr constinit const_cast continue co_await co_return co_yield decltype default delete do dynamic_cast else enum explicit export extern false final friend goto if inline mutable namespace new noexcept not not_eq nullptr operator or or_eq override private protected public reflexpr register reinterpret_cast requires return sizeof static static_assert static_cast struct switch template this thread_local throw true try typedef typeid typename union using virtual volatile while xor xor_eq "
        L"int8_t int16_t int32_t int64_t uint8_t uint16_t uint32_t uint64_t",
        L"void bool char char8_t char16_t char32_t wchar_t short int long float double signed unsigned size_t ptrdiff_t "
        L"std string wstring string_view vector map unordered_map set unordered_set list deque array pair tuple optional variant unique_ptr shared_ptr weak_ptr",
        L"NULL nullptr",
        L"std cout cin cerr endl printf scanf malloc free memcpy memset strlen"
    },
    // LANG_CSHARP
    {
        L"C#", L"cs csx", L"",
        LK_GENERIC, LX_PREPROCESSOR | LX_FUNC_CALL | LX_UPPER_CONST | LX_DOC_COMMENTS | LX_CS_PREFIX,
        { L"//", nullptr }, L"/*", L"*/", L"\"'", L'\\', false,
        L"abstract as async await base break case catch checked class const continue default delegate do else enum event explicit extern finally fixed for foreach goto if implicit in interface internal is lock namespace new operator out override params private protected public readonly ref return sealed sizeof stackalloc static struct switch this throw try typeof unchecked unsafe using virtual volatile while yield var record init with when nameof partial global required file scoped "
        L"true false null",
        L"void bool byte sbyte char decimal double float int uint long ulong short ushort object string dynamic nint nuint",
        L"Console Math Convert Task List Dictionary HashSet IEnumerable IList IDisposable Exception DateTime Guid",
        L"WriteLine ReadLine ToString Parse TryParse"
    },
    // LANG_JAVA
    {
        L"Java", L"java", L"",
        LK_GENERIC, LX_FUNC_CALL | LX_UPPER_CONST | LX_DOC_COMMENTS | LX_ANNOTATION | LX_TRIPLE_QUOTES,
        { L"//", nullptr }, L"/*", L"*/", L"\"'", L'\\', false,
        L"abstract assert break case catch class const continue default do else enum extends final finally for goto if implements import instanceof interface native new package private protected public return static strictfp super switch synchronized this throw throws transient try var record sealed permits yield while "
        L"true false null",
        L"boolean byte char double float int long short void "
        L"String Object Integer Long Double Float Boolean Character Byte Short Math System List Map Set ArrayList HashMap HashSet Optional Stream",
        L"",
        L"System.out.println System.err.println String.valueOf Integer.parseInt Double.parseDouble"
    },
    // LANG_KOTLIN
    {
        L"Kotlin", L"kt kts", L"",
        LK_GENERIC, LX_NESTED_COMMENTS | LX_FUNC_CALL | LX_UPPER_CONST | LX_DOC_COMMENTS | LX_ANNOTATION | LX_TRIPLE_QUOTES,
        { L"//", nullptr }, L"/*", L"*/", L"\"'", L'\\', false,
        L"as break class continue do else false for fun if in interface is null object package return super this throw true try typealias typeof val var when while by catch constructor delegate dynamic field file finally get import init param property receiver set setparam where actual abstract annotation companion const crossinline data enum expect external final infix inline inner internal lateinit noinline open operator out override private protected public reified sealed suspend tailrec vararg",
        L"Any Unit Nothing Boolean Byte Char Double Float Int Long Short String Array List MutableList Map MutableMap Set MutableSet Pair Triple Sequence",
        L"",
        L"println print readLine arrayOf listOf mutableListOf mapOf setOf"
    },
    // LANG_SCALA
    {
        L"Scala", L"scala sc", L"",
        LK_GENERIC, LX_NESTED_COMMENTS | LX_FUNC_CALL | LX_UPPER_CONST | LX_DOC_COMMENTS | LX_ANNOTATION | LX_TRIPLE_QUOTES,
        { L"//", nullptr }, L"/*", L"*/", L"\"'", L'\\', false,
        L"abstract case catch class def do else extends false final finally for forSome if implicit import lazy match new null object override package private protected return sealed super this throw trait true try type val var while with yield given using enum export extension then",
        L"Any AnyRef AnyVal Boolean Byte Char Double Float Int Long Nothing Option Some None String List Seq Map Set Unit Either Future",
        L"",
        L"println print readLine require assert"
    },
    // LANG_GROOVY
    {
        L"Groovy", L"groovy gvy gradle", L"",
        LK_GENERIC, LX_FUNC_CALL | LX_UPPER_CONST | LX_DOC_COMMENTS | LX_ANNOTATION | LX_TRIPLE_QUOTES,
        { L"//", nullptr }, L"/*", L"*/", L"\"'", L'\\', false,
        L"abstract as assert break case catch class const continue def default do else enum extends final finally for goto if implements import in instanceof interface native new package private protected public return static strictfp super switch synchronized this throw throws trait transient try var while "
        L"true false null it",
        L"boolean byte char double float int long short void String Object Integer Long Double Float Boolean Character Byte Short List Map Set ArrayList HashMap",
        L"",
        L"println print each collect findAll"
    },
    // LANG_PYTHON
    {
        L"Python", L"py pyw pyi pyx", L"",
        LK_GENERIC, LX_FUNC_CALL | LX_UPPER_CONST | LX_ANNOTATION | LX_TRIPLE_QUOTES | LX_PY_PREFIX,
        { L"#", nullptr }, nullptr, nullptr, L"\"'", L'\\', false,
        L"False None True and as assert async await break class continue def del elif else except finally for from global if import in is lambda nonlocal not or pass raise return try while with yield match case",
        L"int str float bool list dict set tuple bytes bytearray object type range super property staticmethod classmethod complex frozenset memoryview",
        L"self cls",
        L"len print open input isinstance issubclass hasattr getattr setattr delattr iter next enumerate zip map filter sum min max abs all any sorted reversed round repr eval exec compile id hash dir vars locals globals help divmod pow format chr ord hex oct bin callable Exception BaseException ValueError TypeError KeyError IndexError RuntimeError AttributeError NameError OSError StopIteration"
    },
    // LANG_JAVASCRIPT
    {
        L"JavaScript", L"js mjs cjs jsx", L"",
        LK_GENERIC, LX_FUNC_CALL | LX_DOC_COMMENTS | LX_TRIPLE_QUOTES | LX_BACKTICK | LX_JS_REGEX,
        { L"//", nullptr }, L"/*", L"*/", L"\"'", L'\\', false,
        L"await break case catch class const continue debugger default delete do else export extends false finally for function if import in instanceof let new null return static super switch this throw true try typeof var void while with yield async of get set from as",
        L"Object Array String Number Boolean Symbol BigInt Function Date RegExp Error Promise Proxy Reflect JSON Math Map Set WeakMap WeakSet Int8Array Uint8Array Float32Array Float64Array console window document globalThis",
        L"undefined NaN Infinity",
        L"parseInt parseFloat isNaN isFinite encodeURI decodeURI setTimeout setInterval clearTimeout console.log require module exports"
    },
    // LANG_TYPESCRIPT
    {
        L"TypeScript", L"ts tsx mts cts", L"",
        LK_GENERIC, LX_FUNC_CALL | LX_DOC_COMMENTS | LX_TRIPLE_QUOTES | LX_BACKTICK | LX_JS_REGEX | LX_ANNOTATION,
        { L"//", nullptr }, L"/*", L"*/", L"\"'", L'\\', false,
        L"abstract any as asserts await break case catch class const constructor continue debugger declare default delete do else enum export extends false finally for from function get if implements import in infer instanceof interface is keyof let module namespace new null of override package private protected public readonly return satisfies set static super switch this throw true try type typeof unique using var void while with yield async out",
        L"string number boolean object symbol bigint unknown never void undefined null any "
        L"Object Array String Number Boolean Symbol BigInt Function Date RegExp Error Promise Map Set WeakMap WeakSet",
        L"undefined NaN Infinity",
        L"parseInt parseFloat require console.log"
    },
    // LANG_PHP
    {
        L"PHP", L"php phtml php3 php4 php5 phps", L"",
        LK_GENERIC, LX_FUNC_CALL | LX_UPPER_CONST | LX_DOC_COMMENTS | LX_PHP | LX_DOLLAR_VAR,
        { L"//", L"#", nullptr }, L"/*", L"*/", L"\"'`", L'\\', true,
        L"abstract and array as break callable case catch class clone const continue declare default die do echo else elseif empty enddeclare endfor endforeach endif endswitch endwhile enum eval exit extends final finally fn for foreach function global goto if implements include include_once instanceof insteadof interface isset list match namespace new or print private protected public readonly require require_once return static switch throw trait try unset use var while xor yield true false null",
        L"int float string bool mixed iterable object self parent",
        L"__FILE__ __LINE__ __DIR__ __FUNCTION__ __CLASS__ __METHOD__ __NAMESPACE__",
        L"count strlen strpos substr str_replace explode implode array_map array_filter json_encode json_decode print_r var_dump sprintf printf preg_match preg_replace trim strtolower strtoupper"
    },
    // LANG_GO
    {
        L"Go", L"go", L"",
        LK_GENERIC, LX_FUNC_CALL | LX_DOC_COMMENTS | LX_RAW_BACKTICK | LX_BACKTICK,
        { L"//", nullptr }, L"/*", L"*/", L"\"'", L'\\', false,
        L"break default func interface select case defer go map struct chan else goto package switch const fallthrough if range type continue for import return var",
        L"bool byte complex64 complex128 error float32 float64 int int8 int16 int32 int64 rune string uint uint8 uint16 uint32 uint64 uintptr any",
        L"true false iota nil",
        L"append cap close complex copy delete imag len make new panic print println real recover"
    },
    // LANG_RUST
    {
        L"Rust", L"rs", L"",
        LK_GENERIC, LX_NESTED_COMMENTS | LX_FUNC_CALL | LX_UPPER_CONST | LX_DOC_COMMENTS | LX_RUST,
        { L"//", nullptr }, L"/*", L"*/", L"\"", L'\\', false,
        L"as async await break const continue crate dyn else enum extern false fn for if impl in let loop match mod move mut pub ref return self Self static struct super trait true type unsafe use where while abstract become box do final macro override priv typeof unsized virtual yield try union",
        L"bool char str i8 i16 i32 i64 i128 isize u8 u16 u32 u64 u128 usize f32 f64",
        L"None Some Ok Err",
        L"println print format vec assert assert_eq panic unreachable todo matches write writeln eprintln eprint"
    },
    // LANG_SWIFT
    {
        L"Swift", L"swift", L"",
        LK_GENERIC, LX_NESTED_COMMENTS | LX_FUNC_CALL | LX_DOC_COMMENTS | LX_ANNOTATION | LX_TRIPLE_QUOTES,
        { L"//", nullptr }, L"/*", L"*/", L"\"'", L'\\', false,
        L"associatedtype class deinit enum extension fileprivate func import init inout internal let open operator private precedencegroup protocol public rethrows static struct subscript typealias var break case catch continue default defer do else fallthrough for guard if in repeat return throw switch where while as Any is super throws weak unowned mutating nonmutating override final lazy required convenience dynamic indirect optional",
        L"Int Int8 Int16 Int32 Int64 UInt UInt8 UInt16 UInt32 UInt64 Float Double Bool String Character Array Dictionary Set Optional Void AnyObject Never",
        L"true false nil",
        L"print debugPrint dump abs min max map filter reduce sorted"
    },
    // LANG_DART
    {
        L"Dart", L"dart", L"",
        LK_GENERIC, LX_FUNC_CALL | LX_UPPER_CONST | LX_DOC_COMMENTS | LX_ANNOTATION | LX_TRIPLE_QUOTES,
        { L"//", nullptr }, L"/*", L"*/", L"\"'", L'\\', false,
        L"abstract as assert async await break case catch class const continue covariant default deferred do else enum export extends extension external factory false final finally for Function get hide if implements import in interface is late library mixin new null on operator part required rethrow return set show static super switch sync this throw true try typedef var void while with yield",
        L"bool double int num String List Map Set Iterable Future Stream Object dynamic",
        L"",
        L"print toString"
    },
    // LANG_RUBY
    {
        L"Ruby", L"rb rake gemspec ru", L"",
        LK_GENERIC, LX_FUNC_CALL | LX_DOC_COMMENTS | LX_RUBY | LX_RUBY_BLOCK,
        { L"#", nullptr }, nullptr, nullptr, L"\"'`", L'\\', false,
        L"BEGIN END alias and begin break case class def defined? do else elsif end ensure false for if in module next nil not or redo rescue retry return self super then true undef unless until when while yield require require_relative attr_accessor attr_reader attr_writer include extend new raise puts print p lambda proc",
        L"string integer float array hash",
        L"__FILE__ __LINE__ __ENCODING__",
        L"puts print p raise require loop each map select reject reduce"
    },
    // LANG_LUA
    {
        L"Lua", L"lua", L"",
        LK_GENERIC, LX_FUNC_CALL | LX_LUA | LX_DOC_COMMENTS,
        { L"--", nullptr }, L"--[[", L"]]", L"\"'", L'\\', false,
        L"and break do else elseif end false for function goto if in local nil not or repeat return then true until while",
        L"",
        L"_G _VERSION",
        L"assert collectgarbage dofile error getmetatable ipairs load loadfile next pairs pcall print rawequal rawget rawlen rawset require select setmetatable tonumber tostring type unpack xpcall coroutine string table math io os debug utf8"
    },
    // LANG_PERL
    {
        L"Perl", L"pl pm t", L"",
        LK_GENERIC, LX_FUNC_CALL | LX_PERL,
        { L"#", nullptr }, nullptr, nullptr, L"\"'`", L'\\', false,
        L"my our local state sub if elsif else unless while until for foreach continue last next redo goto return die warn eval do package use no require given when default break",
        L"",
        L"__PACKAGE__ __FILE__ __LINE__ __DATA__",
        L"print say printf open close chomp chop split join map grep sort reverse length substr index sprintf push pop shift unshift keys values each exists delete defined ref bless"
    },
    // LANG_SHELL
    {
        L"Shell (Bash)", L"sh bash zsh ksh fish ash", L".bashrc .zshrc .profile .bash_profile",
        LK_GENERIC, LX_FUNC_CALL | LX_DOLLAR_VAR | LX_SHELL,
        { L"#", nullptr }, nullptr, nullptr, L"\"'", L'\\', false,
        L"if then else elif fi case esac for select while until do done in function time coproc return break continue exit shift export local readonly declare typeset unset source alias unalias trap set eval exec command let test true false",
        L"",
        L"$? $# $@ $* $$ $! $0 $1",
        L"echo cd pwd read printf getopts umask ulimit wait kill jobs fg bg history type hash enable help"
    },
    // LANG_POWERSHELL
    {
        L"PowerShell", L"ps1 psm1 psd1", L"",
        LK_GENERIC, LX_FUNC_CALL | LX_DOLLAR_VAR | LX_POWERSHELL | LX_DOUBLED_QUOTES,
        { L"#", nullptr }, L"<#", L"#>", L"\"'", L'`', true,
        L"begin break catch class continue data define do dynamicparam else elseif end enum exit filter finally for foreach from function if in param process return switch throw trap try until using var while workflow",
        L"void bool byte char decimal double float int uint long ulong short ushort string object",
        L"$true $false $null",
        L"Write-Host Write-Output Write-Error Write-Warning Write-Verbose Write-Debug Get-ChildItem Get-Content Get-Item Get-Command Get-Help Set-Content Set-Item New-Item Remove-Item Copy-Item Move-Item Test-Path Join-Path Split-Path Select-Object Where-Object ForEach-Object Sort-Object Measure-Object Format-Table Format-List Out-File Start-Process Stop-Process"
    },
    // LANG_SQL
    {
        L"SQL", L"sql ddl dml", L"",
        LK_GENERIC, LX_FUNC_CALL | LX_DOUBLED_QUOTES,
        { L"--", nullptr }, L"/*", L"*/", L"'\"`", L'\\', true,
        L"add all alter and any as asc authorization backup begin between by cascade case check column commit constraint create cross database default delete desc distinct drop else end except exists exec execute foreign from full grant group having if in index inner insert intersect into is join key left like limit not null on or order outer primary procedure references restrict revoke right rollback schema select set table then to top transaction trigger union unique update using values view when where while with",
        L"bigint binary bit blob boolean char character clob date datetime decimal double float int integer interval json money nchar nclob numeric nvarchar real smallint text time timestamp tinyint uuid varbinary varchar",
        L"",
        L"count sum avg min max coalesce isnull nullif cast convert substring trim upper lower now getdate row_number rank dense_rank over"
    },
    // LANG_HTML
    {
        L"HTML", L"html htm xhtml shtml vue svelte", L"",
        LK_MARKUP, LX_NONE,
        { nullptr }, nullptr, nullptr, L"", L'\\', false,
        L"", L"", L"", L""
    },
    // LANG_XML
    {
        L"XML", L"xml xsd xsl xslt svg plist xaml csproj vcxproj props targets resx config", L"",
        LK_MARKUP, LX_NONE,
        { nullptr }, nullptr, nullptr, L"", L'\\', false,
        L"", L"", L"", L""
    },
    // LANG_CSS
    {
        L"CSS", L"css", L"",
        LK_CSS, LX_NONE,
        { nullptr }, nullptr, nullptr, L"", L'\\', false,
        L"", L"", L"", L""
    },
    // LANG_SCSS
    {
        L"SCSS/LESS", L"scss sass less", L"",
        LK_CSS, LX_NONE,
        { nullptr }, nullptr, nullptr, L"", L'\\', false,
        L"", L"", L"", L""
    },
    // LANG_JSON
    {
        L"JSON", L"json jsonc", L"",
        LK_JSON, LX_NONE,
        { nullptr }, nullptr, nullptr, L"", L'\\', false,
        L"true false null", L"", L"", L""
    },
    // LANG_YAML
    {
        L"YAML", L"yaml yml", L"",
        LK_YAML, LX_NONE,
        { nullptr }, nullptr, nullptr, L"", L'\\', false,
        L"true false yes no on off null", L"", L"", L""
    },
    // LANG_MARKDOWN
    {
        L"Markdown", L"md markdown mdown mkd", L"",
        LK_MARKDOWN, LX_NONE,
        { nullptr }, nullptr, nullptr, L"", L'\\', false,
        L"", L"", L"", L""
    },
    // LANG_INI
    {
        L"INI", L"ini cfg conf properties env", L"",
        LK_INI, LX_NONE,
        { nullptr }, nullptr, nullptr, L"", L'\\', false,
        L"true false yes no on off null", L"", L"", L""
    },
    // LANG_TOML
    {
        L"TOML", L"toml", L"",
        LK_INI, LX_NONE,
        { nullptr }, nullptr, nullptr, L"", L'\\', false,
        L"true false", L"", L"", L""
    },
    // LANG_BATCH
    {
        L"Batch", L"bat cmd", L"",
        LK_GENERIC, LX_BATCH | LX_PERCENT_VAR,
        { nullptr }, nullptr, nullptr, L"\"", L'^', true,
        L"echo set if else for in do goto call exit rem not exist defined start copy del move dir cd mkdir setlocal endlocal shift pause type choice title color cls pushd popd rd md ren erase find findstr tasklist taskkill attrib xcopy robocopy ping timeout",
        L"", L"", L""
    },
    // LANG_PASCAL
    {
        L"Pascal/Delphi", L"pas dpr dfm pp", L"",
        LK_GENERIC, LX_PASCAL | LX_PASCAL_DIRECTIVE | LX_DOUBLED_QUOTES | LX_FUNC_CALL | LX_UPPER_CONST,
        { L"//", nullptr }, L"{", L"}", L"'", L'\\', true,
        L"and array as asm begin case class const constructor destructor dispinterface div do downto else end except exports file finalization finally for function goto if implementation in inherited initialization inline interface is label library mod nil not object of on operator or out packed procedure program property raise record repeat resourcestring set shl shr string then threadvar to try type unit until uses var while with xor",
        L"integer cardinal int64 longint longword shortint smallint byte word boolean bytebool wordbool longbool char ansichar widechar real single double extended currency tdatetime tdate ttime string ansistring widestring unicodestring tobject tpersistent tcomponent tform",
        L"true false nil",
        L"showmessage writeln readln length setlength copy pos delete insert format inttostr strtoint floattoint"
    },
    // LANG_ASM
    {
        L"Assembler", L"asm s inc lst", L"",
        LK_GENERIC, LX_ASM | LX_FUNC_CALL | LX_PERL,
        { L";", L"#", nullptr }, nullptr, nullptr, L"\"'", L'\\', true,
        L"mov add adc sub sbb mul imul div idiv inc dec neg not and or xor shl shr sal sar rol ror cmp test push pop lea jmp je jne jz jnz jg jge jl jle ja jae jb jbe jc jnc call ret retn iret int into nop hlt wait loop loope loopne enter leave cdq cwd cbw cwde cdqe pusha popa pushad popad xchg bt bts btr btc bsf bsr set eax ebx ecx edx esi edi ebp esp ax bx cx dx si di bp sp al ah bl bh cl ch dl dh rax rbx rcx rdx rsi rdi rbp rsp r8 r9 r10 r11 r12 r13 r14 r15 "
        L"section segment global extern public proc endp model bits use16 use32 use64 org equ db dw dd dq dt resb resw resd resq include macro endm",
        L"eax ebx ecx edx esi edi ebp esp ax bx cx dx si di bp sp al ah bl bh cl ch dl dh rax rbx rcx rdx rsi rdi rbp rsp r8 r9 r10 r11 r12 r13 r14 r15 cs ds es fs gs ss",
        L"",
        L""
    },
    // LANG_OBJC
    {
        L"Objective-C", L"m mm", L"",
        LK_GENERIC, LX_PREPROCESSOR | LX_FUNC_CALL | LX_UPPER_CONST | LX_DOC_COMMENTS | LX_ANNOTATION | LX_AT_STRING,
        { L"//", nullptr }, L"/*", L"*/", L"\"'", L'\\', false,
        L"auto break case char const continue default do double else enum extern float for goto if inline int long register return short signed sizeof static struct switch typedef union unsigned void volatile while "
        L"@interface @implementation @protocol @end @property @synthesize @dynamic @selector @try @catch @finally @throw @autoreleasepool @class @encode @synchronized @optional @required @public @private @protected @package @import",
        L"id SEL IMP Class BOOL NSInteger NSUInteger CGFloat NSString NSObject NSArray NSDictionary NSMutableArray NSMutableDictionary",
        L"YES NO nil Nil NULL self super",
        L"NSLog printf"
    },
    // LANG_DOCKERFILE
    {
        L"Dockerfile", L"dockerfile", L"Dockerfile Containerfile",
        LK_GENERIC, LX_DOCKER | LX_DOLLAR_VAR,
        { L"#", nullptr }, nullptr, nullptr, L"\"'", L'\\', false,
        L"FROM RUN CMD LABEL MAINTAINER EXPOSE ENV ADD COPY ENTRYPOINT VOLUME USER WORKDIR ARG ONBUILD STOPSIGNAL HEALTHCHECK SHELL AS",
        L"", L"", L""
    },
    // LANG_MAKEFILE
    {
        L"Makefile", L"mk mak", L"Makefile makefile GNUmakefile BSDmakefile",
        LK_GENERIC, LX_MAKE | LX_DOLLAR_VAR,
        { L"#", nullptr }, nullptr, nullptr, L"\"'", L'\\', false,
        L"ifeq ifneq ifdef ifndef else endif include -include sinclude define endef export unexport override vpath .PHONY .DEFAULT_GOAL .SUFFIXES",
        L"", L"", L""
    }
};
