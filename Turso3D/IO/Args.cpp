// For conditions of distribution and use, see copyright notice in License.txt

#include "Args.h"
#include "StringUtils.h"

#include <algorithm>

static std::vector<std::string> args;

namespace Args
{

const std::vector<std::string>& Parse(const std::string& cmdLine)
{
    args.clear();

    size_t cmdStart = 0, cmdEnd = 0;
    bool inCmd = false;
    bool inQuote = false;

    for (size_t i = 0; i < cmdLine.length(); ++i)
    {
        if (cmdLine[i] == '\"')
            inQuote = !inQuote;
        if (cmdLine[i] == ' ' && !inQuote)
        {
            if (inCmd)
            {
                inCmd = false;
                cmdEnd = i;
                args.push_back(cmdLine.substr(cmdStart, cmdEnd - cmdStart));
            }
        }
        else
        {
            if (!inCmd)
            {
                inCmd = true;
                cmdStart = i;
            }
        }
    }
    if (inCmd)
    {
        cmdEnd = cmdLine.length();
        args.push_back(cmdLine.substr(cmdStart, cmdEnd - cmdStart));
    }

    // Strip double quotes from the args
    for (size_t i = 0; i < args.size(); ++i)
    {
        if (args[i].length() >= 2 && StartsWith(args[i], "\"") && EndsWith(args[i], "\""))
            args[i] = args[i].substr(1, args[i].length() - 2);
    }

    return args;
}

const std::vector<std::string>& Parse(const char* cmdLine)
{
    return Parse(std::string(cmdLine));
}

const std::vector<std::string>& Parse(int argc, char** argv)
{
    std::string cmdLine;

    for (int i = 0; i < argc; ++i)
        cmdLine += FormatString("\"%s\" ", argv[i]);

    return Parse(cmdLine);
}

const std::vector<std::string>& LastParsed()
{
    return args;
}

bool Contains(const std::vector<std::string>& args_, const std::string& arg)
{
    return std::find(args_.begin(), args_.end(), arg) != args_.end();
}

}
 