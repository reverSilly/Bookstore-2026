#include "executor/Executor.hpp"
#include "schema/records.hpp"
#include "utility/FixedString.hpp"
#include "utility/error.hpp"
#include "utility/keyword.hpp"
#include <algorithm>
#include <atomic>
#include <cctype>
#include <charconv>
#include <cli/parser.hpp>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <format>
#include <limits>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <tuple>

namespace reverSilly::Bookstore::cli
{
std::vector<std::string_view> tokenize(std::string_view line)
{
	if(line.ends_with('\r'))
		line.remove_suffix(1);
	for(std::uint8_t ch : line)
		if(!std::isprint(ch))
			throw BusinessError{
				std::format("input should not contain not printable char {}", (int)ch)};
	std::vector<std::string_view> res;
	for(auto s : line | std::views::split(' '))
		if(!s.empty())
			res.push_back({s.begin(), s.end()});
	return res;
}
namespace
{
template <class F> void check_len(std::string_view sv)
{
	if(sv.length() > F::capacity)
		throw BusinessError{
			std::format("string length exceeded required(which is {})", F::capacity)};
	if(sv.empty())
		throw BusinessError{"empty string"};
}
template <class F> F parse_Idn(std::string_view sv)
{
	check_len<F>(sv);
	for(std::uint8_t ch : sv)
		if(!std::isalnum(ch) && ch != '_')
			throw BusinessError(std::format("illegal char in identifier: {}", (int)ch));
	return sv;
}
std::string_view unquote(std::string_view quoted)
{
	if(quoted.length() < 3)
		throw BusinessError{"quoted length too short"};
	if(!quoted.starts_with('"') || !quoted.ends_with('"'))
		throw BusinessError{"string not started/ended with quote"};
	quoted.remove_prefix(1);
	quoted.remove_suffix(1);
	if(std::ranges::any_of(quoted, [](char ch) { return ch == '"'; }))
		throw BusinessError{"excessive quote"};
	return quoted;
}
} // namespace
UserId parse_userid(std::string_view sv)
{
	return parse_Idn<UserId>(sv);
}
Password parse_password(std::string_view sv)
{
	return parse_Idn<Password>(sv);
}
ISBN parse_isbn(std::string_view sv)
{
	check_len<ISBN>(sv);
	return sv;
}
Privilege parse_privilege(std::string_view sv)
{
	if(sv == "1")
		return Privilege::Customer;
	if(sv == "3")
		return Privilege::Staff;
	if(sv == "7")
		return Privilege::Owner;
	throw BusinessError{std::format("privilege level not supported: {}", sv)};
}
std::int64_t parse_int(std::string_view sv)
{
	if(sv.empty() || sv.length() > 10)
		throw BusinessError{"integer too long"};
	if(std::ranges::any_of(sv, [](std::uint8_t ch) { return !std::isdigit(ch); }))
		throw BusinessError{"integer contain non-digit char"};
	std::int64_t res;
	std::from_chars(sv.begin(), sv.end(), res);
	if(res > std::numeric_limits<std::int32_t>::max())
		throw BusinessError{"integer too big"};
	return res;
}
Money parse_money(std::string_view sv)
{
	if(sv.empty() || sv.length() > 13)
		throw BusinessError{"money too long"};
	if(std::ranges::any_of(sv, [](std::uint8_t ch) { return !std::isdigit(ch) && ch != '.'; }))
		throw BusinessError{"non-digit char in money"};
	if(auto dots = std::ranges::count(sv, '.'); dots > 1)
		throw BusinessError{std::format("too many . in money: {}", sv)};
	else if(dots == 0)
		return Money{std::stoll(std::string{sv}) * 100};
	else if(dots == 1)
	{
		Money res{};
		for(auto s : sv | std::views::split('.'))
		{
			if(s.empty())
				throw BusinessError{"empty part in money"};
			if(s.end() == sv.end() && s.size() > 2)
				throw BusinessError{"too much cents"};
			res.cents *= 100;
			res.cents += std::stoll(std::string{s.begin(), s.end()});
		}
		return res;
	}
	ensure(false);
}

Executor::BookFilter parse_book_filter(std::string_view sv)
{
	using namespace std::string_view_literals;
	using Type = Executor::BookFilter::Field;
	if(sv.starts_with("-ISBN="sv))
		return {.type = Type::Isbn, .value = sv.substr(6)};
	if(sv.starts_with("-name="sv))
		return {.type = Type::Name, .value = unquote(sv.substr(6))};
	if(sv.starts_with("-author="sv))
		return {.type = Type::Author, .value = unquote(sv.substr(8))};
	if(sv.starts_with("-keyword="sv))
	{
		sv.remove_prefix(9);
		sv = unquote(sv);
		if(std::ranges::any_of(sv, [](char ch) { return ch == '|'; }))
			throw BusinessError{std::format("multiple keyword in book filter: {}", sv)};
		return {.type = Type::Keyword, .value = sv};
	}
	throw BusinessError{std::format("book filter not supported: {}", sv)};
}
namespace
{
template <class T> void check_empty(std::optional<T> const &t)
{
	if(t)
		throw BusinessError{"redefinition of book field"};
}
} // namespace
Executor::BookPatch parse_book_patch(std::span<std::string_view> sv)
{
	Executor::BookPatch res;
	for(auto i : sv)
	{
		if(i.starts_with("-ISBN="))
		{
			check_empty(res.isbn);
			res.isbn = i.substr(6);
		}
		if(i.starts_with("-name="))
		{
			check_empty(res.name);
			res.name = unquote(i.substr(6));
		}
		if(i.starts_with("-author="))
		{
			check_empty(res.author);
			res.author = unquote(i.substr(8));
		}
		if(i.starts_with("-keyword="))
		{
			check_empty(res.keyword);
			i = unquote(i.substr(9));
			auto parts = split_keywords(i);
			for(auto j : parts)
				if(j.empty())
					throw BusinessError{"empty keywords"};
			std::ranges::sort(parts);
			if(std::ranges::unique(parts).end() != parts.end())
				throw BusinessError{"duplicated keywords"};
			res.keyword = i;
		}
	}
	return res;
}
} // namespace reverSilly::Bookstore::cli