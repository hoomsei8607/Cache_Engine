#include <cctype>
#include <string>
#include <stdexcept>
using namespace std;

void skipWhiteSpace(const string& cmd, int& i);
void validateEnd(const string& cmd, int i);
void commandparser(const string& cmd)
{
    string command = "";
    int i = 0;
    for (; i < cmd.size() && !isspace(cmd[i]); i++)
    {
        command += tolower(static_cast<unsigned char>(cmd[i]));
    }

    skipWhiteSpace(cmd, i);
    
    if(command == "create")
    {

    }
        
    else if(command == "put")
    {

    }
    else if(command == "get")
    {

    }
    else if(command == "remove")
    {

    }
    else if(command == "display")
    {

    }
    else if(command == "stats")
    {

    }
    else if(command == "mode")
    {
        command = "";
        for (; i < cmd.size() && !isspace(cmd[i]); i++)
        {
            command += tolower(static_cast<unsigned char>(cmd[i]));
        }
        validateEnd(cmd, i);
        if(command == "fifo")
        {

        }
        else if (command == "lru")
        {

        }
        else if(command == "adaptive")
        {

        }
        else
        {
            throw runtime_error("invalid command!\n");
        }
    }
    else if(command == "replay")
    {

    }
    else if(command == "compare")
    {

    }
    else if(command == "seed")
    {

    }
    else if(command == "clear")
    {

    }
    else if(command == "exit")
    {

    }
    else
        throw runtime_error("invalid command!\n");
}


void skipWhiteSpace(const string& cmd, int& i)
{
    while(i < cmd.size() && isspace(cmd[i]))
        i++;
}

void validateEnd(const string& cmd, int i)
{
    skipWhiteSpace(cmd, i);
    if (i != cmd.size())
    {
        throw runtime_error("invalid command!\n");
    }
}