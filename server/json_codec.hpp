#pragma once

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <variant>

#include <nlohmann/json.hpp>

#include <cli/parser.hpp>
#include <executor/Executor.hpp>
#include <projection/BookBodyProjection.hpp>
#include <schema/events.hpp>
#include <schema/records.hpp>
#include <state/Session.hpp>
#include <utility/error.hpp>
#include <utility/keyword.hpp>
#include <utility/money.hpp>

namespace reverSilly::Bookstore::web
{

using json = nlohmann::json;

inline std::string format_money(Money m)
{
	return std::format("{}", m);
}

inline void validate_ascii_text(std::string_view sv, std::size_t max_len, bool forbid_quote,
								char const *field_name)
{
	if(sv.empty())
		throw BusinessError{std::format("{} cannot be empty", field_name)};
	if(sv.size() > max_len)
		throw BusinessError{std::format("{} exceeds max length {}", field_name, max_len)};
	for(std::uint8_t ch : sv)
	{
		if(!std::isprint(ch))
			throw BusinessError{std::format("{} contains non-printable character", field_name)};
		if(forbid_quote && ch == '"')
			throw BusinessError{std::format("{} cannot contain '\"'", field_name)};
	}
}

inline BookName parse_book_name_raw(std::string_view sv)
{
	validate_ascii_text(sv, BookName::capacity, true, "name");
	return BookName{sv};
}

inline Author parse_author_raw(std::string_view sv)
{
	validate_ascii_text(sv, Author::capacity, true, "author");
	return Author{sv};
}

inline Keyword parse_keyword_raw(std::string_view sv)
{
	validate_ascii_text(sv, Keyword::capacity, true, "keyword");
	auto parts = split_keywords(sv);
	for(auto part : parts)
	{
		if(part.empty())
			throw BusinessError{"keyword contains empty segment"};
	}
	std::ranges::sort(parts);
	if(std::ranges::unique(parts).end() != parts.end())
		throw BusinessError{"keyword contains duplicate segments"};
	return Keyword{sv};
}

inline json book_to_json(Book const &b)
{
	return json{
		{"isbn", std::string(b.isbn.str())},
		{"name", std::string(b.name.str())},
		{"author", std::string(b.author.str())},
		{"keyword", std::string(b.keyword.str())},
		{"price", format_money(b.price)},
		{"price_cents", b.price.cents},
		{"stock", b.stock},
	};
}

inline json account_to_json(Account const &a)
{
	return json{
		{"userid", std::string(a.userid.str())},
		{"username", std::string(a.username.str())},
		{"privilege", static_cast<int>(a.privilege.bits)},
	};
}

inline json event_to_json(Event const &ev)
{
	json out{
		{"id", ev.id},
		{"operator_id", std::string(ev.operator_id.str())},
	};

	std::visit(
		[&out](auto const &payload)
		{
			using T = std::decay_t<decltype(payload)>;
			if constexpr(std::is_same_v<T, Event::AccountCreate>)
			{
				out["type"] = "AccountCreate";
				out["payload"] = json{{"account", account_to_json(payload.account)}};
			}
			else if constexpr(std::is_same_v<T, Event::AccountModify>)
			{
				out["type"] = "AccountModify";
				out["payload"] = json{
					{"before", account_to_json(payload.before)},
					{"after", account_to_json(payload.after)},
					{"password_changed", payload.before.password != payload.after.password},
				};
			}
			else if constexpr(std::is_same_v<T, Event::AccountDelete>)
			{
				out["type"] = "AccountDelete";
				out["payload"] = json{{"userid", std::string(payload.userid.str())}};
			}
			else if constexpr(std::is_same_v<T, Event::BookCreate>)
			{
				out["type"] = "BookCreate";
				out["payload"] = json{
					{"book_id", payload.book_id},
					{"book", book_to_json(payload.book)},
				};
			}
			else if constexpr(std::is_same_v<T, Event::BookModify>)
			{
				out["type"] = "BookModify";
				out["payload"] = json{
					{"book_id", payload.book_id},
					{"before", book_to_json(payload.before)},
					{"after", book_to_json(payload.after)},
				};
			}
			else if constexpr(std::is_same_v<T, Event::BookStock>)
			{
				out["type"] = "BookStock";
				out["payload"] = json{
					{"book_id", payload.book_id},
					{"delta_stock", payload.delta_stock},
					{"amount", format_money(payload.amount)},
					{"amount_cents", payload.amount.cents},
				};
			}
		},
		ev.payload);

	return out;
}

inline json session_to_json(Executor &exec)
{
	auto &books = exec.pm.get<BookBodyProjection>();
	json stack = json::array();

	for(auto const &frame : exec.session.stack)
	{
		json item{
			{"user", std::string(frame.user.str())},
			{"privilege", static_cast<int>(frame.privilege.bits)},
			{"selected_book_id", nullptr},
			{"selected_book", nullptr},
		};
		if(frame.selected.has_value())
		{
			item["selected_book_id"] = *frame.selected;
			try
			{
				item["selected_book"] = book_to_json(books.at(*frame.selected));
			}
			catch(...)
			{
				item["selected_book"] = nullptr;
			}
		}
		stack.push_back(std::move(item));
	}

	json current{
		{"user", std::string(exec.session.user().str())},
		{"privilege", static_cast<int>(exec.session.privilege().bits)},
		{"selected_book_id", nullptr},
		{"selected_book", nullptr},
	};
	if(!stack.empty())
	{
		current = stack.back();
	}

	return json{
		{"ok", true},
		{"stack", std::move(stack)},
		{"current", std::move(current)},
	};
}

} // namespace reverSilly::Bookstore::web
