#include "../header/commandParser.hpp"

#include <cctype>
#include <string>
#include <stdexcept>
using namespace std;

void skipWhiteSpace(const string& cmd, size_t& i);
void validateEnd(const string& cmd, size_t i);
void commandparser(const string& cmd, Controller& ctl, Cache& cache)
{
    string command = "";
    size_t i = 0;
    skipWhiteSpace(cmd, i);   // leading blanks before the command word
    for (; i < cmd.size() && !isspace(static_cast<unsigned char>(cmd[i])); i++)
    {
        command += tolower(static_cast<unsigned char>(cmd[i]));
    }

    skipWhiteSpace(cmd, i);
    
    if(command == "create")
    {
        ctl.handleCreateCommand(cmd, cache);
    }
        
    else if(command == "put")
    {
        ctl.handlePutCommand(cmd, cache);
    }
    else if(command == "get")
    {
        ctl.handleGetCommand(cmd, cache);
    }
    else if(command == "remove")
    {
        ctl.handleRemoveCommand(cmd, cache);
    }
    else if(command == "display")
    {
        validateEnd(cmd, i);
        ctl.handleDisplayCommand(cmd, cache);
    }
    else if(command == "stats")
    {
        validateEnd(cmd, i);
        ctl.handleStatsCommand(cmd, cache);
    }
    else if(command == "mode")
    {
        command = "";
        for (; i < cmd.size() && !isspace(static_cast<unsigned char>(cmd[i])); i++)
        {
            command += tolower(static_cast<unsigned char>(cmd[i]));
        }
        validateEnd(cmd, i);
        if(command == "fifo")
        {
            ctl.handleModeCommand(cmd, cache, policy::FIFO);
        }
        else if (command == "lru")
        {
            ctl.handleModeCommand(cmd, cache, policy::LRU);
        }
        else if(command == "adaptive")
        {
            ctl.handleModeCommand(cmd, cache, policy::ADAPTIVE);
        }
        else
        {
            throw runtime_error("invalid command!\n");
        }
    }
    else if(command == "replay")
    {
        ctl.handleReplayCommand(cmd, cache);
    }
    else if(command == "compare")
    {
        ctl.handleCompareCommand(cmd, cache);
    }
    else if(command == "seed")
    {
        ctl.handleSeedCommand(cmd, cache);
    }
    else if(command == "clear")
    {
        validateEnd(cmd, i);
        ctl.handleClearCommand(cmd, cache);
    }
    else if(command == "exit")
    {
        validateEnd(cmd, i);   // main() stops the loop after this returns
    }
    else
        throw runtime_error("invalid command!\n");
}


void skipWhiteSpace(const string& cmd, size_t& i)
{
    while(i < cmd.size() && isspace(static_cast<unsigned char>(cmd[i])))
        i++;
}

void validateEnd(const string& cmd, size_t i)
{
    skipWhiteSpace(cmd, i);
    if (i != cmd.size())
    {
        throw runtime_error("invalid command!\n");
    }
}
