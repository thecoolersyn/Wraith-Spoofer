/* Wraith data folder layout: %ProgramData%\Wraith Spoofer\ */
#pragma once

#include <string>

namespace wraith {
namespace paths {

std::wstring widen(const std::string &utf8);
std::string narrow(const std::wstring &wide);

std::wstring programDataWide();          /* %ProgramData%\Wraith Spoofer           */
std::string programData();               /* same, UTF-8                            */
std::string stateFile();                 /* state.json                             */
std::string accountsFile();              /* accounts.json                          */
std::string backupsDir();                /* Backups\                               */
std::string avatarsDir();                /* Avatars\                               */
std::string logFile();                   /* wraith.log                             */
std::string exeDir();                    /* directory of the running executable    */
std::string localAppData();              /* %LOCALAPPDATA%                         */
std::string robloxDir();                 /* %LOCALAPPDATA%\Roblox                  */
std::string tempDir();

void ensureDirectories();
bool readFile(const std::string &path, std::string *out);
bool writeFile(const std::string &path, const std::string &data);
bool fileExists(const std::string &path);
bool removeFile(const std::string &path);
bool removeDir(const std::string &path);
bool makeDir(const std::string &path);
std::string join(const std::string &a, const std::string &b);
std::string baseName(const std::string &path);

}  // namespace paths
}  // namespace wraith
