#pragma once
#include "projection/AccountProjection.hpp"
#include "projection/IsbnIndexProjection.hpp"
#include "schema/events.hpp"
#include "utility/money.hpp"
#include <cstdint>
#include <log/EventLog.hpp>
#include <optional>
#include <projection/ProjectionManager.hpp>
#include <schema/records.hpp>
#include <state/Session.hpp>
#include <string_view>
#include <vector>

namespace reverSilly::Bookstore
{
struct Executor
{
	struct BookPatch
	{
		std::optional<Money> price;
		std::optional<ISBN> isbn;
		std::optional<BookName> name;
		std::optional<Author> author;
		std::optional<Keyword> keyword;
		bool empty() const
		{
			return !price && !isbn && !name && !author && !keyword;
		}
	};
	struct BookFilter
	{
		enum class Field
		{
			All,
			Isbn,
			Name,
			Author,
			Keyword
		} type;
		std::string_view value;
	};
	struct FinanceReport
	{
		FinancialPrefix total;
		std::vector<Event> events;
	};

	EventLog log;
	ProjectionManager pm;
	Session session;
	Executor(std::string const &prefix) : log({prefix + "-log"}), pm{log, prefix + "-projections"}
	{
		using namespace std::string_view_literals;
		if(log.size() == 0)
			push_event(Event::AccountCreate{.account = {.userid = "root"sv,
														.password = "sjtu"sv,
														.username = "root"sv,
														.privilege = Privilege::Owner}});
	}
	void su(UserId const &, std::optional<Password> const &);
	void logout();
	void register_user(UserId const &, Password const &, Username const &);
	void passwd(UserId const &, std::optional<Password> const &cur, Password const &new_pw);
	void useradd(UserId const &, Password const &, Privilege, Username const &);
	void delete_user(UserId const &);

	std::vector<Book> show_books(BookFilter const &);
	Money buy(ISBN const &, std::int64_t quantity);
	void select(ISBN const &);
	void modify(BookPatch const &);
	void import_book(std::int64_t quantity, Money total_cost);

	std::optional<FinancialPrefix> show_finance(std::optional<std::size_t> count);
	std::vector<Event> get_log();

private:
	void push_event(auto const &payload)
	{
		log.push_back(Event{.operator_id = session.user(), .payload = payload});
	}
	void legal_privilege(Privilege);
	template <bool op> AccountProjection &exist(UserId const &id)
	{
		auto &p = pm.get<AccountProjection>();
		if((p.data.find(id) == p.data.end()) == op)
			throw BusinessError{std::format("user id {} not exist", id.str())};
		return p;
	}
	template <bool op> IsbnIndexProjection &exist(ISBN const &isbn)
	{
		auto &pi = pm.get<IsbnIndexProjection>();
		if((pi.index.find(isbn) == pi.index.end()) == op)
			throw BusinessError{std::format("buy isbn {} not exist", isbn.str())};
		return pi;
	}
};
} // namespace reverSilly::Bookstore