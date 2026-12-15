#include <algorithm>
#include <executor/Executor.hpp>
#include <format>
#include <projection/AccountProjection.hpp>
#include <projection/BookBodyProjection.hpp>
#include <projection/BookFieldIndexProjection.hpp>
#include <projection/FinanceProjection.hpp>
#include <projection/IsbnIndexProjection.hpp>
#include <schema/events.hpp>
#include <schema/records.hpp>
#include <storage/MemoryRiver.hpp>
#include <string_view>
#include <utility/error.hpp>
#include <utility/money.hpp>
#include <vector>

namespace reverSilly::Bookstore
{
void Executor::require_privilege(Privilege p)
{
	if(!session.privilege().has(p))
		throw BusinessError{"have no priviledge"};
}
AccountProjection &Executor::exist(UserId const &id)
{
	auto &p = pm.get<AccountProjection>();
	if(p.data.find(id) == p.data.end())
		throw BusinessError{std::format("user id {} not exist", id.str())};
	return p;
}
void Executor::legal_privilege(Privilege p)
{
	if(p != Privilege::Customer && p != Privilege::Owner && p != Privilege::Staff)
		throw BusinessError{std::format("privilege not legal: {}", (int)p.bits)};
}

void Executor::su(UserId const &user, std::optional<Password> const &pw)
{
	auto &p = exist(user);
	auto acc = p.data.at(user);
	if(pw)
	{
		if(acc.password != *pw)
			throw BusinessError{"password incorrect"};
	}
	else
	{
		require_privilege(acc.privilege);
		if(session.privilege() == acc.privilege)
			throw BusinessError{"no password provided, while privilege incorrect"};
	}
	session.push(user, acc.privilege);
}
void Executor::logout()
{
	session.pop();
}
void Executor::register_user(UserId const &id, Password const &pw, Username const &name)
{
	auto &p = pm.get<AccountProjection>();
	if(p.data.find(id) != p.data.end())
		throw BusinessError{"register user already exist"};
	push_event(Event::AccountCreate{.account = {
										.userid = id,
										.password = pw,
										.username = name,
										.privilege = Privilege::Customer,
									}});
}
void Executor::passwd(UserId const &uid, std::optional<Password> const &cur, Password const &new_pw)
{
	require_privilege({1});
	auto &p = exist(uid);
	auto user = p.data.at(uid);
	if(cur && *cur != user.password)
		throw BusinessError{"password incorrect"};
	if(!cur)
		require_privilege({4});
	auto aft = user;
	aft.password = new_pw;
	push_event(Event::AccountModify{.before = user, .after = aft});
}
void Executor::useradd(UserId const &uid, Password const &pw, Privilege pv, Username const &name)
{
	require_privilege({2});
	require_privilege(pv);
	legal_privilege(pv);
	if(session.privilege() == pv)
		throw BusinessError{"useradd privilege not enough"};
	push_event(Event::AccountCreate{.account = {
										.userid = uid,
										.password = pw,
										.username = name,
										.privilege = pv,
									}});
}
void Executor::delete_user(UserId const &uid)
{
	require_privilege({4});
	if(session.is_logged_in(uid))
		throw BusinessError{"delete user logged in"};
	push_event(Event::AccountDelete{.userid = uid});
}

namespace
{
std::vector<Book> collect(auto &index, BookBodyProjection &data, std::string_view value)
{
	std::vector<Book> res;
	for(auto it = index.find(index.template get<false>(value)); it.k.k == value; ++it)
		res.push_back(data.at(*it));
	std::ranges::sort(res, [](Book const &a, Book const &b) { return a.isbn < b.isbn; });
	return res;
}
} // namespace

std::vector<Book> Executor::show_books(BookFilter const &fil)
{
	require_privilege({1});
	auto &p = pm.get<BookBodyProjection>();
	switch(fil.type)
	{
	case BookFilter::Field::All:
	{
		std::vector<Book> res;
		for(std::size_t i = 0; i < p.data.size; ++i)
			res.push_back(p.data[i]);
		std::ranges::sort(res, [](Book const &a, Book const &b) { return a.isbn < b.isbn; });
		return res;
	}
	break;
	case BookFilter::Field::Author:
		return collect(pm.get<AuthorIndexProjection>().index, p, fil.value);
	case BookFilter::Field::Isbn:
	{
		auto &pi = pm.get<IsbnIndexProjection>();
		if(auto it = pi.index.find(fil.value); it != pi.index.end())
			return {p.at((*it).v)};
		return {};
	}
	break;
	case BookFilter::Field::Keyword:
		return collect(pm.get<KeywordIndexProjection>().index, p, fil.value);
	case BookFilter::Field::Name:
		return collect(pm.get<NameIndexProjection>().index, p, fil.value);
	}
}
Money Executor::buy(ISBN const &isbn, std::int64_t quantity)
{
	require_privilege({1});
	if(quantity <= 0)
		throw BusinessError{std::format("buy quantity {}<=0", quantity)};
	auto id = exist<true>(isbn).index.at(isbn);
	auto &pb = pm.get<BookBodyProjection>();
	auto book = pb.at(id);
	if(book.stock < quantity)
		throw BusinessError{std::format("buy quantity({})>stock({})", quantity, book.stock)};
	push_event(
		Event::BookStock{.book_id = id, .delta_stock = -quantity, .amount = book.price * quantity});
	return book.price * quantity;
}
void Executor::select(ISBN const &isbn)
{
	require_privilege({2});
	auto &pi = pm.get<IsbnIndexProjection>();
	ObjectID id;
	if(auto it = pi.index.find(isbn); it != pi.index.end())
		id = (*it).v;
	else
	{
		id = log.size();
		push_event(Event::BookCreate{.book_id = id, .book = {.isbn = isbn}});
	}
	session.select(id);
}
void Executor::modify(BookPatch const &bp)
{
	require_privilege({2});
	if(bp.empty())
		throw BusinessError{"no field modified"};
	if(!session.selected())
		throw BusinessError{"no book selected"};
	auto bid = *session.selected();
	auto &p = pm.get<BookBodyProjection>();
	auto book = p.at(bid), bef = book;
	if(bp.author)
		book.author = *bp.author;
	if(bp.isbn)
	{
		exist<false>(*bp.isbn);
		if(*bp.isbn == book.isbn)
			throw BusinessError{"modify book isbn same"};
	}
	if(bp.keyword)
		book.keyword = *bp.keyword;
	if(bp.name)
		book.name = *bp.name;
	if(bp.price)
	{
		if(bp.price < Money{0})
			throw BusinessError{"book price<0"};
		book.price = *bp.price;
	}
	push_event(Event::BookModify{.book_id = bid, .before = bef, .after = book});
}
void Executor::import_book(std::int64_t quantity, Money total_cost)
{
	require_privilege({2});
	if(!session.selected())
		throw BusinessError{"import book with no book selected"};
	if(quantity <= 0)
		throw BusinessError{"import book quantity<0"};
	if(total_cost <= Money{0})
		throw BusinessError{"import book cost<=0"};
	push_event(Event::BookStock{
		.book_id = *session.selected(), .delta_stock = quantity, .amount = total_cost});
}

std::optional<FinancialPrefix> Executor::show_finance(std::optional<std::size_t> n)
{
	require_privilege({4});
	auto &p = pm.get<FinanceProjection>();
	if(!n)
		return p.sum(0, p.count());
	if(*n == 0)
		return std::nullopt;
	if(*n > p.count())
		throw BusinessError{std::format("show finance n({})>total finance({})", *n, p.count())};
	return p.sum(p.count() - *n, p.count());
}
std::vector<Event> Executor::get_log()
{
	require_privilege({4});
	std::vector<Event> res;
	for(std::size_t i = 0; i < log.size(); ++i)
		res.push_back(log.data[i]);
	return res;
}
} // namespace reverSilly::Bookstore