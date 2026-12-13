#pragma once

#include <windows.h>
#include <string>

/*
   Single place that decides where user state lives.

   Everything user-owned lives in a writable "data" folder next to the exe:

     <exe folder>\data\settings.ini   all settings (UTF-16 INI)
     <exe folder>\data\...            downloaded compilers / libraries / symbol cache

   Both the installed build and the portable build use that folder. The installer
   installs into %LOCALAPPDATA%\qingxinotepad (writable without admin), keeps
   "data" on update (keepDirs) and on uninstall (keepData).

   Settings used to live in HKCU\Software\LegacyNotepad; on first start they are
   imported into settings.ini once, so upgrades keep their configuration.
*/

bool StorageIsPortable();
std::wstring StorageExeDir();
std::wstring StorageIniPath();

bool StorageGetDword(const wchar_t *key, const wchar_t *name, DWORD *out);
bool StorageGetString(const wchar_t *key, const wchar_t *name, std::wstring *out);
void StorageSetDword(const wchar_t *key, const wchar_t *name, DWORD value);
void StorageSetString(const wchar_t *key, const wchar_t *name, const std::wstring &value);

// Root folder for downloaded libraries / cached lists.
std::wstring StorageDataRoot();
