#pragma once
#include <cstdint>
#include <schema/records.hpp>
#include <variant>

namespace reverSilly::Bookstore
{
struct Event
{
	struct AccountCreate
	{
		Account account;
	};
	struct AccountModify
	{
		Account before;
		Account after;
	};
	struct AccountDelete
	{
		UserId userid;
	};
	struct BookCreate
	{
		ObjectID book_id;
		Book book;
	};
	struct BookModify
	{
		ObjectID book_id;
		Book before;
		Book after;
	};
	struct BookStock
	{
		ObjectID book_id;
		std::int64_t delta_stock;
		Money total_cost;
	};
	std::uint64_t id;
	UserId operator_id;
	std::variant<AccountCreate, AccountModify, AccountDelete, BookCreate, BookModify, BookStock>
		payload;
	static constexpr std::uint64_t version = 0;
};
} // namespace reverSilly::Bookstore