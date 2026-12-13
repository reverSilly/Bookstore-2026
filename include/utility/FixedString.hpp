#pragma once
#include <algorithm>
#include <array>
#include <compare>
#include <cstdint>
#include <format>
#include <stdexcept>
#include <string_view>
namespace reverSilly
{
template <std::size_t N> struct FixedString
{
	std::array<char, N + 1> data{};
	FixedString() = default;
	FixedString(std::string_view sv) : data{}
	{
		if(sv.length() > N)
			throw std::out_of_range{
				std::format("string length {} > FixedString capacity {}", sv.length(), N)};
		std::copy(sv.begin(), sv.end(), data.begin());
	}
	std::string_view str() const
	{
		return {data.begin()};
	}
	friend bool operator==(FixedString const &, FixedString const &) = default;
	friend std::strong_ordering operator<=>(FixedString const &, FixedString const &) = default;
};
} // namespace reverSilly