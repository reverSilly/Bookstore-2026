#pragma once
#include <cstdint>
#include <schema/records.hpp>
#include <type_traits>
#include <variant>

namespace reverSilly::Bookstore
{
struct Event
{
	struct AccountCreate
	{
		Account account;
		friend bool operator==(AccountCreate const &, AccountCreate const &) = default;
	};
	struct AccountModify
	{
		Account before;
		Account after;
		friend bool operator==(AccountModify const &, AccountModify const &) = default;
	};
	struct AccountDelete
	{
		UserId userid;
		friend bool operator==(AccountDelete const &, AccountDelete const &) = default;
	};
	struct BookCreate
	{
		ObjectID book_id;
		Book book;
		friend bool operator==(BookCreate const &, BookCreate const &) = default;
	};
	struct BookModify
	{
		ObjectID book_id;
		Book before;
		Book after;
		friend bool operator==(BookModify const &, BookModify const &) = default;
	};
	struct BookStock
	{
		ObjectID book_id;
		std::int64_t delta_stock;
		Money amount;
		friend bool operator==(BookStock const &, BookStock const &) = default;
	};
	std::uint64_t id{};
	UserId operator_id;
	std::variant<AccountCreate, AccountModify, AccountDelete, BookCreate, BookModify, BookStock>
		payload;
	static constexpr std::uint64_t version = 0;

	friend bool operator==(Event const &, Event const &) = default;
};
static_assert(std::is_trivially_copyable_v<Event>);
} // namespace reverSilly::Bookstore