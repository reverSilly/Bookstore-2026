#pragma once

#include <format>
#include <source_location>
#include <stdexcept>
#include <string_view>
namespace reverSilly::Bookstore
{
struct BusinessError : std::runtime_error
{
	using std::runtime_error::runtime_error;
};
inline void ensure(bool cond, std::string_view msg = "",
				   std::source_location loc = std::source_location::current())
{
	if(!cond)
		throw std::logic_error(
			std::format("{}:{}: {} ({})", loc.file_name(), loc.line(), msg, loc.function_name()));
}
} // namespace reverSilly::Bookstore