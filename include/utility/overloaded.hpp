#pragma once

namespace reverSilly
{
template <class... T> struct overloaded : T...
{
	using T::operator()...;
};
} // namespace reverSilly