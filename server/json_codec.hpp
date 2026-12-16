#pragma once

#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <variant>

#include <nlohmann/json.hpp>

#include <executor/Executor.hpp>
#include <projection/BookBodyProjection.hpp>
#include <schema/events.hpp>
#include <schema/records.hpp>
#include <state/Session.hpp>
#include <utility/money.hpp>

namespace reverSilly::Bookstore::web
{

using json = nlohmann::json;

inline std::string format_money(Money m)
{
	return std::format("{}", m);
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
