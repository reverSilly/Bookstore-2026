#include "schema/events.hpp"
#include <cli/renderer.hpp>
#include <format>
#include <ostream>
#include <span>
#include <utility/overloaded.hpp>
#include <variant>

namespace reverSilly::Bookstore::cli
{
void render_books(std::ostream &os, std::span<Book const> books)
{
	if(books.empty())
		os << '\n';
	else
		for(auto &b : books)
		{
			os << b.isbn.str() << '\t' << b.name.str() << '\t' << b.author.str() << '\t'
			   << b.keyword.str() << '\t' << b.price << '\t' << b.stock << '\n';
		}
}
void render_finance(std::ostream &os, std::optional<FinancialPrefix> summary)
{
	if(!summary)
		os << '\n';
	else
		os << "+ " << summary->income << " - " << summary->expense << '\n';
}

namespace
{
void render_events(std::ostream &os, std::span<Event const> ev, auto pred)
{
	for(auto &e : ev)
	{
		if(pred(e))
		{
			os << e.id << ' ' << e.operator_id.str() << '|';
			std::visit(
				overloaded{
					[&](Event::AccountCreate const &e) {}, [&](Event::AccountModify const &e) {},
					[&](Event::AccountDelete const &e) {}, [&](Event::BookCreate const &e) {},
					[&](Event::BookModify const &e) {}, [&](Event::BookStock const &e) {}},
				e.payload);
			os << '\n';
		}
	}
}
} // namespace
void render_report_finance(std::ostream &os, std::span<const Event> ev)
{
	render_events(os, ev, [](Event const &e)
				  { return std::holds_alternative<Event::BookStock>(e.payload); });
}
void render_report_employee(std::ostream &os, std::span<const Event> &ev)
{
	render_events(os, ev, [](Event const &) { return true; });
}
void render_log(std::ostream &os, std::span<const Event> ev)
{
	render_events(os, ev, [](Event const &) { return true; });
}
} // namespace reverSilly::Bookstore::cli