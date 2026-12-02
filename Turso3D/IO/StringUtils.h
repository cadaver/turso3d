// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include <cstdint>
#include <string>
#include <vector>

/// Return number of non-empty elements separated by the separator character.
size_t CountElements(const std::string& string, char separator = ' ');
/// Return number of non-empty elements separated by the separator character.
size_t CountElements(const char* string, char separator = ' ');
/// Return string with leading and trailing spaces and tabs removed.
std::string Trim(const std::string& string);
std::string Replace(const std::string& string, const std::string& replaceThis, const std::string& replaceWith);
std::string Replace(const std::string& string, char replaceThis, char replaceWith);
void ReplaceInPlace(std::string& string, const std::string& replaceThis, const std::string& replaceWith);
void ReplaceInPlace(std::string& string, char replaceThis, char replaceWith);
std::string ToUpper(const std::string& string);
std::string ToLower(const std::string& string);
bool StartsWith(const std::string& string, const std::string& substring);
bool EndsWith(const std::string& string, const std::string& substring);
/// Split string by the separator character. Empty elements are skipped.
std::vector<std::string> Split(const std::string& string, char separator = ' ');
/// Split string by the separator character. Empty elements are skipped.
std::vector<std::string> Split(const char* string, char separator = ' ');
/// Return index of string in a list terminated by an empty string, or defaultIndex if not found. Used for parsing enum values from text.
size_t ListIndex(const std::string& string, const std::string* strings, size_t defaultIndex);
/// Return index of string in a list terminated by an empty string, or defaultIndex if not found. Used for parsing enum values from text.
size_t ListIndex(const char* string, const std::string* strings, size_t defaultIndex);
/// Return index of string in a list terminated by a null pointer, or defaultIndex if not found. Used for parsing enum values from text.
size_t ListIndex(const std::string& string, const char** strings, size_t defaultIndex);
/// Return index of string in a list terminated by a null pointer, or defaultIndex if not found. Used for parsing enum values from text.
size_t ListIndex(const char* string, const char** strings, size_t defaultIndex);
/// Return a printf-style formatted string.
std::string FormatString(const char* formatString, ...);
std::string ToString(bool value);
std::string ToString(int value);
std::string ToString(int64_t value);
std::string ToString(uint32_t value);
std::string ToString(uint64_t value);
std::string ToString(float value);
std::string ToString(double value);
int ParseInt(const std::string& string);
int ParseInt(const char* string);
float ParseFloat(const std::string& string);
float ParseFloat(const char* string);
