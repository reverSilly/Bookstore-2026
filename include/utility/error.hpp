#pragma once

#include <stdexcept>
namespace reverSilly::Bookstore
{
struct BusinessError : std::runtime_error
{
	using std::runtime_error::runtime_error;
};
} // namespace reverSilly::Bookstore