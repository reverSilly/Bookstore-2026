#pragma once
#include <projection/projection.hpp>
#include <schema/records.hpp>
#include <storage/FileHashMap.hpp>
#include <utility/error.hpp>
#include <utility/overloaded.hpp>
#include <variant>

namespace reverSilly::Bookstore
{
struct AccountProjection
{
	FileHashMap<UserId, Account> data;
	AccountProjection(std::string const &prefix) : data(prefix + "account") {}
	void apply(Event const &e);
	void clear();
	void flush();
	constexpr static ProjectionId id{ProjectionId::Account};
};
static_assert(IsProjection<AccountProjection>);
} // namespace reverSilly::Bookstore