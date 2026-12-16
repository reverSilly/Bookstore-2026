#pragma once

#include <executor/Executor.hpp>
#include <format>
#include <nlohmann/json.hpp>
#include <projection/BookBodyProjection.hpp>
#include <schema/events.hpp>
#include <schema/records.hpp>
#include <string>
#include <type_traits>
#include <variant>

namespace reverSilly::Bookstore::web
{
using json = nlohmann::json;

inline json money_to_json(Money m)
{
	return {
		{"cents", m.cents},
		{"formatted", std::format("{}", m)},
	};
}

inline json book_to_json(Book const &b)
{
	return {
		{"isbn", std::string(b.isbn.str())},
		{"name", std::string(b.name.str())},
		{"author", std::string(b.author.str())},
		{"keyword", std::string(b.keyword.str())},
		{"price", money_to_json(b.price)},
		{"stock", b.stock},
	};
}

inline json account_to_json(Account const &a)
{
	return {
		{"userid", std::string(a.userid.str())},
		{"username", std::string(a.username.str())},
		{"privilege", static_cast<int>(a.privilege.bits)},
	};
}

inline json finance_to_json(FinancialPrefix const &f)
{
	return {
		{"income", money_to_json(f.income)},
		{"expense", money_to_json(f.expense)},
	};
}

inline json session_to_json(Executor &exec)
{
	auto &books = exec.pm.get<BookBodyProjection>();
	json stack = json::array();
	for(auto const &frame : exec.session.stack)
	{
		json item = {
			{"user", std::string(frame.user.str())},
			{"privilege", static_cast<int>(frame.privilege.bits)},
			{"selected_id", nullptr},
			{"selected_book", nullptr},
		};
		if(frame.selected)
		{
			item["selected_id"] = *frame.selected;
			item["selected_book"] = book_to_json(books.at(*frame.selected));
		}
		stack.push_back(std::move(item));
	}

	json selected_id = nullptr;
	json selected_book = nullptr;
	if(auto sel = exec.session.selected())
	{
		selected_id = *sel;
		selected_book = book_to_json(books.at(*sel));
	}

	return {
		{"current_user", std::string(exec.session.user().str())},
		{"current_privilege", static_cast<int>(exec.session.privilege().bits)},
		{"selected_id", selected_id},
		{"selected_book", selected_book},
		{"stack", std::move(stack)},
	};
}

inline json event_to_json(Event const &ev, Executor &exec)
{
	auto &books = exec.pm.get<BookBodyProjection>();
	json out = {
		{"id", ev.id},
		{"operator_id", std::string(ev.operator_id.str())},
	};

	std::visit(
		[&](auto const &p)
		{
			using T = std::decay_t<decltype(p)>;
			if constexpr(std::is_same_v<T, Event::AccountCreate>)
			{
				out["type"] = "AccountCreate";
				out["payload"] = {
					{"account", account_to_json(p.account)},
				};
			}
			else if constexpr(std::is_same_v<T, Event::AccountModify>)
			{
				out["type"] = "AccountModify";
				out["payload"] = {
					{"before", account_to_json(p.before)},
					{"after", account_to_json(p.after)},
					{"password_changed", p.before.password != p.after.password},
				};
			}
			else if constexpr(std::is_same_v<T, Event::AccountDelete>)
			{
				out["type"] = "AccountDelete";
				out["payload"] = {
					{"userid", std::string(p.userid.str())},
				};
			}
			else if constexpr(std::is_same_v<T, Event::BookCreate>)
			{
				out["type"] = "BookCreate";
				out["payload"] = {
					{"book_id", p.book_id},
					{"book", book_to_json(p.book)},
				};
			}
			else if constexpr(std::is_same_v<T, Event::BookModify>)
			{
				out["type"] = "BookModify";
				out["payload"] = {
					{"book_id", p.book_id},
					{"before", book_to_json(p.before)},
					{"after", book_to_json(p.after)},
				};
			}
			else if constexpr(std::is_same_v<T, Event::BookStock>)
			{
				out["type"] = "BookStock";
				std::string current_isbn;
				try
				{
					current_isbn = std::string(books.at(p.book_id).isbn.str());
				}
				catch(...)
				{
				}
				out["payload"] = {
					{"book_id", p.book_id},
					{"current_isbn", current_isbn},
					{"delta_stock", p.delta_stock},
					{"amount", money_to_json(p.amount)},
				};
			}
		},
		ev.payload);

	return out;
}
} // namespace reverSilly::Bookstore::web
