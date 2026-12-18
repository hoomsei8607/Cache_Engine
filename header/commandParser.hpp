#ifndef CACHE_ENGINE_COMMAND_PARSER_HPP
#define CACHE_ENGINE_COMMAND_PARSER_HPP

#include <string>
#include "cache.hpp"
#include "controller.hpp"


void commandparser(const std::string& cmd, Controller& ctl, Cache& cache);

#endif
