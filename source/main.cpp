// Interactive command line of the Adaptive Cache Engine.
//   make run        -> type commands (CREATE 3, PUT A 1, GET A, ...), EXIT to quit
//   ./cache_engine < file  -> also works with piped input
#include <cctype>
#include <iostream>
#include <string>

#include "../header/cache.hpp"
#include "../header/commandParser.hpp"
#include "../header/controller.hpp"

namespace
{
    // First word of the line, lower-case ("  Exit now" -> "exit").
    std::string firstWord(const std::string& line)
    {
        std::size_t i = 0;
        while (i < line.size() && std::isspace(static_cast<unsigned char>(line[i]))) ++i;
        std::string word;
        for (; i < line.size() && !std::isspace(static_cast<unsigned char>(line[i])); ++i)
            word += static_cast<char>(std::tolower(static_cast<unsigned char>(line[i])));
        return word;
    }

    // Parser messages end with '\n'; print exactly one.
    std::string withoutTrailingNewlines(std::string text)
    {
        while (!text.empty() && (text.back() == '\n' || text.back() == '\r'))
            text.pop_back();
        return text;
    }
}

int main()
{
    Controller controller;
    Cache cache;

    std::string line;
    while (true)
    {
        std::cout << "cache> " << std::flush;
        if (!std::getline(std::cin, line))
            break;                                   // end of input (Ctrl+D / end of file)

        const std::string command = firstWord(line);
        if (command.empty())
            continue;                                // blank line

        try
        {
            commandparser(line, controller, cache);
            if (command == "exit")
                break;
        }
        catch (const std::exception& e)
        {
            std::cout << "ERROR: " << withoutTrailingNewlines(e.what()) << "\n";
        }
    }
    return 0;
}
