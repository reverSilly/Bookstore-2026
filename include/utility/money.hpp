#pragma once

#include <compare>
#include <cstdint>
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