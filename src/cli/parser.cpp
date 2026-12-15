#include <algorithm>
#include <cctype>
#include <charconv>
#include <cli/parser.hpp>
#include <cstdint>
#include <executor/Executor.hpp>
#include <format>
#include <limits>
#include <optional>
#include <ranges>
#include <schema/records.hpp>
#include <span>
#include <string>
#include <string_view>
#include <utility/FixedString.hpp>
#include <utility/error.hpp>
#include <utility/keyword.hpp>

namespace reverSilly::Bookstore::cli
{
namespace
{
template <bool space> void check_printable(std::string_view sv)
{
	if constexpr(space)
	{
		if(!std::ranges::all_of(sv, [](std::uint8_t x) { return std::isprint(x); }))
			throw BusinessError{std::format("input should not contain not printable char")};
	}
	else if(!std::ranges::all_of(sv, [](std::uint8_t x) { return std::isgraph(x); }))
		throw BusinessError{std::format("input should not contain not printable char or space")};
}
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
template <class F> std::string_view unquote(std::string_view quoted)
{
	check_printable<false>(quoted);
	if(quoted.length() < 3)
		throw BusinessError{"quoted length too short"};
	if(!quoted.starts_with('"') || !quoted.ends_with('"'))
		throw BusinessError{"string not started/ended with quote"};
	quoted.remove_prefix(1);
	quoted.remove_suffix(1);
	if(std::ranges::any_of(quoted, [](char ch) { return ch == '"'; }))
		throw BusinessError{"excessive quote"};
	check_len<F>(quoted);
	return quoted;
}
} // namespace
std::vector<std::string_view> tokenize(std::string_view line)
{
	if(line.ends_with('\r'))
		line.remove_suffix(1);
	check_printable<true>(line);
	std::vector<std::string_view> res;
	for(auto s : line | std::views::split(' '))
		if(!s.empty())
			res.push_back({s.begin(), s.end()});
	return res;
}
UserId parse_userid(std::string_view sv)
{
	return parse_Idn<UserId>(sv);
}
Password parse_password(std::string_view sv)
{
	return parse_Idn<Password>(sv);
}
Username parse_username(std::string_view sv)
{
	check_printable<false>(sv);
	check_len<Username>(sv);
	return sv;
}
ISBN parse_isbn(std::string_view sv)
{
	check_printable<false>(sv);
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
	else
	{
		Money res{};
		for(auto s : sv | std::views::split('.'))
		{
			if(s.empty())
				throw BusinessError{"empty part in money"};
			res.cents *= 100;
			res.cents += std::stoll(std::string{s.begin(), s.end()});
			if(s.end() == sv.end())
			{
				if(s.size() > 2)
					throw BusinessError{"too much cents"};
				if(s.size() == 1)
					res.cents += (res.cents % 100) * 9;
			}
		}
		return res;
	}
}

Executor::BookFilter parse_book_filter(std::string_view sv)
{
	using namespace std::string_view_literals;
	using Type = Executor::BookFilter::Field;
	if(sv.starts_with("-ISBN="sv))
	{
		check_len<ISBN>(sv.substr(6));
		check_printable<false>(sv);
		return {.type = Type::Isbn, .value = sv.substr(6)};
	}
	if(sv.starts_with("-name="sv))
		return {.type = Type::Name, .value = unquote<BookName>(sv.substr(6))};
	if(sv.starts_with("-author="sv))
		return {.type = Type::Author, .value = unquote<Author>(sv.substr(8))};
	if(sv.starts_with("-keyword="sv))
	{
		sv.remove_prefix(9);
		sv = unquote<Keyword>(sv);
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
Executor::BookPatch parse_book_patch(std::span<std::string_view const> sv)
{
	Executor::BookPatch res;
	for(auto i : sv)
	{
		if(i.starts_with("-ISBN="))
		{
			check_empty(res.isbn);
			res.isbn = parse_isbn(i.substr(6));
		}
		else if(i.starts_with("-name="))
		{
			check_empty(res.name);
			res.name = unquote<BookName>(i.substr(6));
		}
		else if(i.starts_with("-author="))
		{
			check_empty(res.author);
			res.author = unquote<Author>(i.substr(8));
		}
		else if(i.starts_with("-keyword="))
		{
			check_empty(res.keyword);
			i = unquote<Keyword>(i.substr(9));
			auto parts = split_keywords(i);
			for(auto j : parts)
				if(j.empty())
					throw BusinessError{"empty keywords"};
			std::ranges::sort(parts);
			if(!std::ranges::unique(parts).empty())
				throw BusinessError{"duplicated keywords"};
			res.keyword = i;
		}
		else if(i.starts_with("-price="))
		{
			check_empty(res.price);
			res.price = parse_money(i.substr(7));
		}
		else
			throw BusinessError{std::format("unknown book field specified: {}", i)};
	}
	if(res.empty())
		throw BusinessError{"no book field modified"};
	return res;
}
} // namespace reverSilly::Bookstore::cli