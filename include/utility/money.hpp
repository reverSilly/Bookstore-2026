#pragma once
#include <compare>
#include <cstdint>
#include <format>
#include <ostream>
#include <string>

namespace reverSilly::Bookstore
{
struct Money
{
	std::int64_t cents{};
	friend std::strong_ordering operator<=>(Money, Money) = default;
	friend bool operator==(Money, Money) = default;
	friend Money operator+(Money a, Money b)
	{
		return {a.cents + b.cents};
	}
	friend Money operator-(Money a, Money b)
	{
		return {a.cents - b.cents};
	}
	friend Money operator*(Money a, std::int64_t b)
	{
		return {a.cents * b};
	}
};
} // namespace reverSilly::Bookstore

template <> struct std::formatter<reverSilly::Bookstore::Money> : std::formatter<std::string_view>
{
	auto format(reverSilly::Bookstore::Money money, std::format_context &ctx) const
	{
		std::string s;
		if(money.cents < 0)
		{
			money.cents = -money.cents;
			s = "-";
		}
		s += std::format("{}.{:02}", money.cents / 100, money.cents % 100);
		return std::formatter<std::string_view>::format(s, ctx);
	}
};
namespace reverSilly::Bookstore
{
inline std::ostream &operator<<(std::ostream &os, reverSilly::Bookstore::Money money)
{
	return os << std::format("{}", money);
}
} // namespace reverSilly::Bookstore