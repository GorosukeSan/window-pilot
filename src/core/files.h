#pragma once
#include <filesystem>
#include <fstream>
#include <string>

// WINDOW_PILOT_HOME, or %LOCALAPPDATA%\WindowPilotCli. Created on first use.
std::filesystem::path dataFolder();

void createParentFolders(const std::filesystem::path& file);
std::filesystem::path absolutePath(const std::wstring& path);

// JSON Lines file for watch and testwindow. Missing parent folders are created.
std::ofstream openLog(const std::filesystem::path& file, bool append);

// UTF-8 text without its byte order mark.
std::wstring readTextFile(const std::filesystem::path& file);
