// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include <cstdint>
#include <string>
#include <vector>

static const uint32_t SCAN_FILES = 0x1;
static const uint32_t SCAN_DIRS = 0x2;
static const uint32_t SCAN_HIDDEN = 0x4;

/// %File system utilities. No initialization necessary.
namespace FS
{

bool SetCurrentDir(const std::string& pathName);
bool CreateDir(const std::string& pathName);
bool RenameFile(const std::string& srcFileName, const std::string& destFileName);
bool DeleteFile(const std::string& fileName);
std::string CurrentDir();
/// Return file's last modified time as seconds since the Unix epoch, or 0 if not found.
uint32_t LastModifiedTime(const std::string& fileName);
/// Set file's last modified time as seconds since the Unix epoch.
bool SetLastModifiedTime(const std::string& fileName, uint32_t newTime);
bool FileExists(const std::string& fileName);
bool DirExists(const std::string& pathName);
/// Append matching files and/or directories to the result, as paths relative to the scanned directory. Only the extension part of the filter (e.g. "*.png") is used for matching. Flags are a combination of SCAN_FILES, SCAN_DIRS and SCAN_HIDDEN.
void ScanDir(std::vector<std::string>& result, const std::string& pathName, const std::string& filter, uint32_t flags = SCAN_FILES, bool recursive = false);
/// Return the directory of the executable, with trailing slash.
const std::string& ExecutableDir();
/// Split a path into directory with trailing slash, file name without extension, and extension including the dot. Backslashes are converted to slashes.
void SplitPath(const std::string& fullPath, std::string& pathName, std::string& fileName, std::string& extension, bool lowercaseExtension = false);
/// Return the directory part of a path, with trailing slash.
std::string Path(const std::string& fullPath);
/// Return the file name part of a path, without extension.
std::string FileName(const std::string& fullPath);
/// Return the path without extension.
std::string PathAndFileName(const std::string& fullPath);
/// Return the extension of a path, including the dot.
std::string Extension(const std::string& fullPath, bool lowercaseExtension = false);
/// Return the file name part of a path, including extension.
std::string FileNameAndExtension(const std::string& fullPath, bool lowercaseExtension = false);
/// Return the path with the extension replaced. The new extension should include the dot.
std::string ReplaceExtension(const std::string& fullPath, const std::string& newExtension);
std::string AddTrailingSlash(const std::string& pathName);
std::string RemoveTrailingSlash(const std::string& pathName);
/// Return the parent directory with trailing slash, or empty if none.
std::string ParentPath(const std::string& pathName);
/// Convert backslashes to slashes.
std::string NormalizePath(const std::string& pathName);
/// Convert slashes to the operating system's native separator.
std::string NativePath(const std::string& pathName);
bool IsAbsolutePath(const std::string& pathName);

}
