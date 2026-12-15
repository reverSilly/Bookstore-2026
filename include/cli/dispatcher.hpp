#pragma once
#include <executor/Executor.hpp>
#include <ostream>
#include <string_view>

namespace reverSilly::Bookstore::cli
{
bool dispatch(std::string_view line, Executor &e, std::ostream &os);
} // namespace reverSilly::Bookstore::cli