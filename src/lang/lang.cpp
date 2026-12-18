#include "lang.h"
#include "en.h"
#include "ja.h"
#include "zh.h"
#include "ru.h"
#include "es.h"
#include "zh_tw.h"
#include "ko.h"
#include "fr.h"
#include "de.h"
#include "pt.h"
#include "ar.h"
#include "hi.h"
#include "it.h"
#include "nl.h"
#include "tr.h"
#include "core/storage.h"
#include <windows.h>

static LangID g_currentLang = LangID::EN;
static const LangStrings* g_currentStrings = &g_langEN;
static bool g_langIsPack = false;
static const wchar_t *kLangKey = L"Software\\LegacyNotepad";

LangID LoadLanguageSetting()
{
    DWORD value = 0;
    if (StorageGetDword(kLangKey, L"Language", &value))
    {
        // 旧版本存过越界值（或注册表被手工改成别的数）时回落到英语
        if (value < static_cast<DWORD>(LangID::COUNT))
            return static_cast<LangID>(value);
    }
    return LangID::EN;
}

void SaveLanguageSetting()
{
    StorageSetDword(kLangKey, L"Language", static_cast<DWORD>(g_currentLang));
}

void InitLanguage()
{
    LangID savedLang = LoadLanguageSetting();
    SetLanguage(savedLang);
}

void SetLanguage(LangID lang)
{
    g_currentLang = lang;
    g_langIsPack = false;

    switch (lang)
    {
    case LangID::JA:
        g_currentStrings = &g_langJA;
        break;
    case LangID::ZH_CN:
        g_currentStrings = &g_langZH;
        break;
    case LangID::RU:
        g_currentStrings = &g_langRU;
        break;
    case LangID::ES:
        g_currentStrings = &g_langES;
        break;
    case LangID::ZH_TW:
        g_currentStrings = &g_langZH_TW;
        break;
    case LangID::KO:
        g_currentStrings = &g_langKO;
        break;
    case LangID::FR:
        g_currentStrings = &g_langFR;
        break;
    case LangID::DE:
        g_currentStrings = &g_langDE;
        break;
    case LangID::PT:
        g_currentStrings = &g_langPT;
        break;
    case LangID::AR:
        g_currentStrings = &g_langAR;
        break;
    case LangID::HI:
        g_currentStrings = &g_langHI;
        break;
    case LangID::IT:
        g_currentStrings = &g_langIT;
        break;
    case LangID::NL:
        g_currentStrings = &g_langNL;
        break;
    case LangID::TR:
        g_currentStrings = &g_langTR;
        break;
    case LangID::EN:
    default:
        g_currentStrings = &g_langEN;
        break;
    }

    SaveLanguageSetting();
}

LangID GetCurrentLanguage()
{
    return g_currentLang;
}

const LangStrings& GetLangStrings()
{
    return *g_currentStrings;
}

const std::wstring& GetString([[maybe_unused]] const std::wstring& key)
{
    static std::wstring empty;
    return empty;
}

/* ---------- 语言包：字段序列表 ---------- */
// 加字段时只能追加到 LangStrings 末尾，并把这里同步追加，否则插件按旧 ABI 拒绝加载。
#define LSF(f) v.push_back(s.f)

std::vector<std::wstring> LangStringsToVector(const LangStrings &s)
{
    std::vector<std::wstring> v;
    v.reserve(140);
    LSF(appName);
    LSF(untitled);
    LSF(menuFile);
    LSF(menuNew);
    LSF(menuOpen);
    LSF(menuSave);
    LSF(menuSaveAs);
    LSF(menuPrint);
    LSF(menuPageSetup);
    LSF(menuExit);
    LSF(menuRecentFiles);
    LSF(menuEdit);
    LSF(menuUndo);
    LSF(menuRedo);
    LSF(menuCut);
    LSF(menuCopy);
    LSF(menuPaste);
    LSF(menuDelete);
    LSF(menuFind);
    LSF(menuFindNext);
    LSF(menuFindPrev);
    LSF(menuReplace);
    LSF(menuGoTo);
    LSF(menuSelectAll);
    LSF(menuTimeDate);
    LSF(menuFormat);
    LSF(menuWordWrap);
    LSF(menuFont);
    LSF(menuView);
    LSF(menuZoomIn);
    LSF(menuZoomOut);
    LSF(menuZoomDefault);
    LSF(menuStatusBar);
    LSF(menuDarkMode);
    LSF(menuBackground);
    LSF(menuBgSelect);
    LSF(menuBgClear);
    LSF(menuBgOpacity);
    LSF(menuBgPosition);
    LSF(menuBgPosTopLeft);
    LSF(menuBgPosTopCenter);
    LSF(menuBgPosTopRight);
    LSF(menuBgPosCenterLeft);
    LSF(menuBgPosCenter);
    LSF(menuBgPosCenterRight);
    LSF(menuBgPosBottomLeft);
    LSF(menuBgPosBottomCenter);
    LSF(menuBgPosBottomRight);
    LSF(menuBgPosTile);
    LSF(menuBgPosStretch);
    LSF(menuBgPosFit);
    LSF(menuBgPosFill);
    LSF(menuTransparency);
    LSF(menuAlwaysOnTop);
    LSF(menuHelp);
    LSF(menuAbout);
    LSF(menuCheckUpdates);
    LSF(menuLanguage);
    LSF(menuLangEnglish);
    LSF(menuLangJapanese);
    LSF(menuLangChinese);
    LSF(dialogFind);
    LSF(dialogFindReplace);
    LSF(dialogGoTo);
    LSF(dialogTransparency);
    LSF(dialogFindLabel);
    LSF(dialogReplaceLabel);
    LSF(dialogFindNext);
    LSF(dialogReplace);
    LSF(dialogReplaceAll);
    LSF(dialogClose);
    LSF(dialogLineNumber);
    LSF(dialogOK);
    LSF(dialogCancel);
    LSF(dialogOpacityLabel);
    LSF(msgCannotFind);
    LSF(msgSaveChanges);
    LSF(msgCannotOpenFile);
    LSF(msgCannotSaveFile);
    LSF(msgError);
    LSF(msgAbout);
    LSF(statusLn);
    LSF(statusCol);
    LSF(encodingUTF8);
    LSF(encodingUTF8BOM);
    LSF(encodingUTF16LE);
    LSF(encodingUTF16BE);
    LSF(encodingANSI);
    LSF(lineEndingCRLF);
    LSF(lineEndingLF);
    LSF(lineEndingCR);
    LSF(menuBuild);
    LSF(menuCompile);
    LSF(menuCompileSettings);
    LSF(menuBuildCurrentLang);
    LSF(menuForceCompile);
    LSF(menuEncoding);
    LSF(menuLineEnding);
    LSF(dialogMatchCase);
    LSF(dialogDirection);
    LSF(dialogUp);
    LSF(dialogDown);
    LSF(msgSaveFailed);
    LSF(menuLangRussian);
    LSF(menuLangSpanish);
    LSF(menuIcon);
    LSF(menuIconChange);
    LSF(menuIconReset);
    LSF(menuLibDownload);
    LSF(menuLangKorean);
    LSF(menuLangFrench);
    LSF(menuLangGerman);
    LSF(menuLangPortuguese);
    LSF(menuLangChineseTW);
    LSF(menuLangArabic);
    LSF(menuLangHindi);
    LSF(menuLangItalian);
    LSF(menuLangDutch);
    LSF(menuLangTurkish);
    LSF(menuConsole);
    LSF(menuCompileRun);
    LSF(menuConsoleOpen);
    LSF(menuConsoleClear);
    LSF(menuConsoleClose);
    LSF(menuConsoleSettings);
    LSF(menuCodeCheck);
    LSF(menuNoCodeCheck);
    LSF(msgFileTooLarge);
    LSF(menuToolchain);
    LSF(menuMode);
    LSF(menuModeNotepad);
    LSF(menuModeDeveloper);
    return v;
}

#undef LSF

int LangFieldCount()
{
    static const int n = static_cast<int>(LangStringsToVector(g_langEN).size());
    return n;
}

#define LSF(f) \
    if (p >= v.size()) return false; \
    out->f = v[p++]

bool LangStringsFromVector(const std::vector<std::wstring> &v, LangStrings *out)
{
    if (!out)
        return false;
    size_t p = 0;
    LSF(appName);
    LSF(untitled);
    LSF(menuFile);
    LSF(menuNew);
    LSF(menuOpen);
    LSF(menuSave);
    LSF(menuSaveAs);
    LSF(menuPrint);
    LSF(menuPageSetup);
    LSF(menuExit);
    LSF(menuRecentFiles);
    LSF(menuEdit);
    LSF(menuUndo);
    LSF(menuRedo);
    LSF(menuCut);
    LSF(menuCopy);
    LSF(menuPaste);
    LSF(menuDelete);
    LSF(menuFind);
    LSF(menuFindNext);
    LSF(menuFindPrev);
    LSF(menuReplace);
    LSF(menuGoTo);
    LSF(menuSelectAll);
    LSF(menuTimeDate);
    LSF(menuFormat);
    LSF(menuWordWrap);
    LSF(menuFont);
    LSF(menuView);
    LSF(menuZoomIn);
    LSF(menuZoomOut);
    LSF(menuZoomDefault);
    LSF(menuStatusBar);
    LSF(menuDarkMode);
    LSF(menuBackground);
    LSF(menuBgSelect);
    LSF(menuBgClear);
    LSF(menuBgOpacity);
    LSF(menuBgPosition);
    LSF(menuBgPosTopLeft);
    LSF(menuBgPosTopCenter);
    LSF(menuBgPosTopRight);
    LSF(menuBgPosCenterLeft);
    LSF(menuBgPosCenter);
    LSF(menuBgPosCenterRight);
    LSF(menuBgPosBottomLeft);
    LSF(menuBgPosBottomCenter);
    LSF(menuBgPosBottomRight);
    LSF(menuBgPosTile);
    LSF(menuBgPosStretch);
    LSF(menuBgPosFit);
    LSF(menuBgPosFill);
    LSF(menuTransparency);
    LSF(menuAlwaysOnTop);
    LSF(menuHelp);
    LSF(menuAbout);
    LSF(menuCheckUpdates);
    LSF(menuLanguage);
    LSF(menuLangEnglish);
    LSF(menuLangJapanese);
    LSF(menuLangChinese);
    LSF(dialogFind);
    LSF(dialogFindReplace);
    LSF(dialogGoTo);
    LSF(dialogTransparency);
    LSF(dialogFindLabel);
    LSF(dialogReplaceLabel);
    LSF(dialogFindNext);
    LSF(dialogReplace);
    LSF(dialogReplaceAll);
    LSF(dialogClose);
    LSF(dialogLineNumber);
    LSF(dialogOK);
    LSF(dialogCancel);
    LSF(dialogOpacityLabel);
    LSF(msgCannotFind);
    LSF(msgSaveChanges);
    LSF(msgCannotOpenFile);
    LSF(msgCannotSaveFile);
    LSF(msgError);
    LSF(msgAbout);
    LSF(statusLn);
    LSF(statusCol);
    LSF(encodingUTF8);
    LSF(encodingUTF8BOM);
    LSF(encodingUTF16LE);
    LSF(encodingUTF16BE);
    LSF(encodingANSI);
    LSF(lineEndingCRLF);
    LSF(lineEndingLF);
    LSF(lineEndingCR);
    LSF(menuBuild);
    LSF(menuCompile);
    LSF(menuCompileSettings);
    LSF(menuBuildCurrentLang);
    LSF(menuForceCompile);
    LSF(menuEncoding);
    LSF(menuLineEnding);
    LSF(dialogMatchCase);
    LSF(dialogDirection);
    LSF(dialogUp);
    LSF(dialogDown);
    LSF(msgSaveFailed);
    LSF(menuLangRussian);
    LSF(menuLangSpanish);
    LSF(menuIcon);
    LSF(menuIconChange);
    LSF(menuIconReset);
    LSF(menuLibDownload);
    LSF(menuLangKorean);
    LSF(menuLangFrench);
    LSF(menuLangGerman);
    LSF(menuLangPortuguese);
    LSF(menuLangChineseTW);
    LSF(menuLangArabic);
    LSF(menuLangHindi);
    LSF(menuLangItalian);
    LSF(menuLangDutch);
    LSF(menuLangTurkish);
    LSF(menuConsole);
    LSF(menuCompileRun);
    LSF(menuConsoleOpen);
    LSF(menuConsoleClear);
    LSF(menuConsoleClose);
    LSF(menuConsoleSettings);
    LSF(menuCodeCheck);
    LSF(menuNoCodeCheck);
    LSF(msgFileTooLarge);
    LSF(menuToolchain);
    LSF(menuMode);
    LSF(menuModeNotepad);
    LSF(menuModeDeveloper);
    return p == v.size();
}

#undef LSF

const LangStrings *LangStringsFor(LangID id)
{
    switch (id)
    {
    case LangID::JA: return &g_langJA;
    case LangID::ZH_CN: return &g_langZH;
    case LangID::RU: return &g_langRU;
    case LangID::ES: return &g_langES;
    case LangID::ZH_TW: return &g_langZH_TW;
    case LangID::KO: return &g_langKO;
    case LangID::FR: return &g_langFR;
    case LangID::DE: return &g_langDE;
    case LangID::PT: return &g_langPT;
    case LangID::AR: return &g_langAR;
    case LangID::HI: return &g_langHI;
    case LangID::IT: return &g_langIT;
    case LangID::NL: return &g_langNL;
    case LangID::TR: return &g_langTR;
    case LangID::EN:
    case LangID::COUNT:
    default: return &g_langEN;
    }
}

void SetLanguageExternal(const LangStrings *s)
{
    if (!s)
        return;
    g_currentStrings = s;
    g_langIsPack = true;
}

bool LanguageIsPack()
{
    return g_langIsPack;
}
