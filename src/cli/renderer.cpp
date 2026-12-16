#include "schema/events.hpp"
#include "schema/records.hpp"
#include "utility/hash.hpp"
#include <cli/renderer.hpp>
#include <format>
#include <ostream>
#include <span>
#include <unordered_map>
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
struct ReplayState
{
	std::unordered_map<UserId, Account, Fnv1aHash> users;
	std::unordered_map<ObjectID, Book> books;
	void apply(Event const &e)
	{
		std::visit(
			overloaded{
				[&](Event::AccountCreate const &e) { users.insert({e.account.userid, e.account}); },
				[&](Event::AccountModify const &e)
				{ users.insert_or_assign(e.before.userid, e.after); },
				[&](Event::AccountDelete const &e) { users.erase(e.userid); },
				[&](Event::BookCreate const &e) { books.insert({e.book_id, e.book}); },
				[&](Event::BookModify const &e) { books.insert_or_assign(e.book_id, e.after); },
				[&](Event::BookStock const &e) { books.at(e.book_id).stock += e.delta_stock; }},
			e.payload);
	}
	void render_event(std::ostream &os, Event const &e)
	{
		os << e.id << '\t' << e.operator_id.str() << '|';
		std::visit(
			overloaded{[&](Event::AccountCreate const &e)
					   {
						   os << std::format(
							   "CreateAccount: { Userid: {}, Name: {}, Pwd: {}, privilege: {} }",
							   e.account.username.str(), e.account.username.str(),
							   e.account.password.str(), (int)e.account.privilege.bits);
					   },
					   [&](Event::AccountModify const &e)
					   {
						   os << "Modify account: { ";
						   if(e.before.password != e.after.password)
							   os << "password: " << e.before.password.str() << "->"
								  << e.after.password.str() << ", ";
						   if(e.before.userid != e.after.userid)
							   os << "userid: " << e.before.userid.str() << "->"
								  << e.after.userid.str() << ", ";
						   if(e.before.username != e.after.username)
							   os << "username: " << e.before.username.str() << "->"
								  << e.after.username.str() << ", ";
						   if(e.before.privilege != e.after.privilege)
							   os << "privilege: " << (int)e.before.privilege.bits << "->"
								  << (int)e.after.privilege.bits << ", ";
						   os << '}';
					   },
					   [&](Event::AccountDelete const &e)
					   { os << std::format("Account delete: {}", e.userid.str()); },
					   [&](Event::BookCreate const &e)
					   {
						   os << std::format("CreateBook: { id: {}, ISBN: {}, Author: {}, Keyword: "
											 "{}, Name: {}, stock: {}, price: {} }",
											 e.book_id, e.book.isbn.str(), e.book.author.str(),
											 e.book.keyword.str(), e.book.name.str(), e.book.stock,
											 e.book.price);
					   },
					   [&](Event::BookModify const &e)
					   {
						   os << "Modify account: { id:" << e.book_id << ", ";
						   if(e.before.isbn != e.after.isbn)
							   os << "isbn: " << e.before.isbn.str() << "->" << e.after.isbn.str()
								  << ", ";
						   if(e.before.author != e.after.author)
							   os << "author: " << e.before.author.str() << "->"
								  << e.after.author.str() << ", ";
						   if(e.before.keyword != e.after.keyword)
							   os << "keyword: " << e.before.keyword.str() << "->"
								  << e.after.keyword.str() << ", ";
						   if(e.before.name != e.after.name)
							   os << "name: " << e.before.name.str() << "->" << e.after.name.str()
								  << ", ";
						   if(e.before.stock != e.after.stock)
							   os << "stock: " << e.before.stock << "->" << e.after.stock << ", ";
						   if(e.before.price != e.after.price)
							   os << "price: " << e.before.price << "->" << e.after.price << ", ";
						   os << '}';
					   },
					   [&](Event::BookStock const &e)
					   {
						   if(e.delta_stock <= 0)
							   os << std::format("Buy: id: {}, number: {}, total price: {}",
												 e.book_id, -e.delta_stock, e.amount);
						   else
							   os << std::format("import: id: {}, number: {}, total cost: {}",
												 e.book_id, e.delta_stock, e.amount);
					   }},
			e.payload);
		os << '\n';
	}
};
} // namespace
void render_report_finance(std::ostream &os, std::span<const Event> ev)
{
	ReplayState r;
	for(auto &e : ev)
	{
		r.apply(e);
		if(std::holds_alternative<Event::BookStock>(e.payload))
			r.render_event(os, e);
	}
}
void render_report_employee(std::ostream &os, std::span<const Event> ev)
{
	ReplayState r;
	for(auto &e : ev)
	{
		r.apply(e);
		if(r.users[e.operator_id].privilege == Privilege::Staff)
			r.render_event(os, e);
	}
}
void render_log(std::ostream &os, std::span<const Event> ev)
{
	ReplayState r;
	for(auto &e : ev)
	{
		r.apply(e);
		r.render_event(os, e);
	}
}
} // namespace reverSilly::Bookstore::cli