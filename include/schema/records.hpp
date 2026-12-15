#pragma once

#include <array>
#include <cstdint>
#include <format>
#include <ostream>
#include <string>
#include <type_traits>
#include <utility/FixedString.hpp>
#include <utility/money.hpp>

namespace reverSilly::Bookstore
{
using UserId = FixedString<30>;
using Password = FixedString<30>;
using Username = FixedString<30>;

using ISBN = FixedString<20>;
using BookName = FixedString<60>;
using Author = FixedString<60>;
using Keyword = FixedString<60>;

using ObjectID = std::uint64_t;

struct Privilege
{
	std::uint8_t bits = 0;
	constexpr static std::uint8_t kCustomerBit{1}, kStaffBit{2}, kOwnerBit{4};
	const static Privilege Guest, Customer, Staff, Owner;

	bool has(Privilege b) const
	{
		return (bits & b.bits) == b.bits;
	}

	friend bool operator==(Privilege, Privilege) = default;
};
inline constexpr Privilege Privilege::Guest{0}, Privilege::Customer{1}, Privilege::Staff{3},
	Privilege::Owner{7};

struct Meta
{
	constexpr static std::uint64_t kMagic{0x8be9'b833'2578'dec2}, kVersion{0};
	std::uint64_t magic;
	std::uint64_t version;
	std::array<std::uint64_t, 16> offset{};
	friend bool operator==(Meta const &, Meta const &) = default;
};
struct Account
{
	UserId userid;
	Password password;
	Username username;
	Privilege privilege;
	friend bool operator==(Account const &, Account const &) = default;
};
struct Book
{
	std::int64_t stock{};
	Money price;
	ISBN isbn;
	BookName name;
	Author author;
	Keyword keyword;
	friend bool operator==(Book const &, Book const &) = default;
};
struct FinancialPrefix
{
	Money income, expense;
	friend bool operator==(FinancialPrefix, FinancialPrefix) = default;
};
static_assert(std::is_trivially_copyable_v<Meta>);
static_assert(std::is_trivially_copyable_v<Account>);
static_assert(std::is_trivially_copyable_v<Book>);
static_assert(std::is_trivially_copyable_v<FinancialPrefix>);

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