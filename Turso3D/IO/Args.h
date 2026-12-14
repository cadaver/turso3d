// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include <string>
#include <vector>

/// Command line argument utilities.
namespace Args
{

/// Split a command line into arguments by spaces, respecting and removing double quotes. Stores the result for LastParsed().
const std::vector<std::string>& Parse(const std::string& cmdLine);
/// Split a command line into arguments by spaces, respecting and removing double quotes. Stores the result for LastParsed().
const std::vector<std::string>& Parse(const char* cmdLine);
/// Parse arguments from main(). The executable name in argv[0] is included in the result.
const std::vector<std::string>& Parse(int argc, char** argv);
/// Return the arguments from the most recent Parse() call.
const std::vector<std::string>& LastParsed();
/// Check for specific argument.
bool Contains(const std::vector<std::string>& args, const std::string& arg);

}