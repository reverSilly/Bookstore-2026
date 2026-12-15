#include <cli/dispatcher.hpp>
#include <cli/parser.hpp>
#include <cli/renderer.hpp>
#include <cstddef>
#include <executor/Executor.hpp>
#include <format>
#include <iostream>
#include <schema/records.hpp>
#include <string_view>
#include <utility/error.hpp>
#include <vector>

namespace reverSilly::Bookstore::cli
{
namespace
{
template <std::size_t N> void ensure_size(std::span<std::string_view> toks)
{
	if(toks.size() != N)
		throw BusinessError{"invalid argument number"};
}
} // namespace
bool dispatch(std::string_view line, Executor &e, std::ostream &os)
{
	try
	{
		auto toks = tokenize(line);
		if(toks.empty())
			return true;
		auto op = toks.front();
		if(op == "quit" || op == "exit")
		{
			ensure_size<1>(toks);
			return false;
		}
		if(op == "su")
		{
			if(toks.size() == 2)
				e.su(parse_userid(toks[1]), std::nullopt);
			else if(toks.size() == 3)
				e.su(parse_userid(toks[1]), parse_password(toks[2]));
			else
				throw BusinessError{"invalid argument number for su"};
		}
		else if(op == "logout")
		{
			ensure_size<1>(toks);
			e.logout();
		}
		else if(op == "register")
		{
			ensure_size<4>(toks);
			e.register_user(parse_userid(toks[1]), parse_password(toks[2]),
							parse_username(toks[3]));
		}
		else if(op == "passwd")
		{
			if(toks.size() == 3)
				e.passwd(parse_userid(toks[1]), std::nullopt, parse_password(toks[2]));
			else if(toks.size() == 4)
				e.passwd(parse_userid(toks[1]), parse_password(toks[2]), parse_password(toks[3]));
			else
				throw BusinessError{"invalid argument number for passwd"};
		}
		else if(op == "useradd")
		{
			ensure_size<5>(toks);
			e.useradd(parse_userid(toks[1]), parse_password(toks[2]), parse_privilege(toks[3]),
					  parse_username(toks[4]));
		}
		else if(op == "delete")
		{
			ensure_size<2>(toks);
			e.delete_user(parse_userid(toks[1]));
		}
		else if(op == "show" && toks.size() >= 2 && toks[1] == "finance")
		{
			std::optional<FinancialPrefix> res;
			if(toks.size() == 2)
				res = e.show_finance(std::nullopt);
			else if(toks.size() == 3)
				res = e.show_finance(parse_int(toks[2]));
			else
				throw BusinessError{"wrong number of argument for show finance"};
			render_finance(os, res);
		}
		else if(op == "show")
		{
			std::vector<Book> res;
			if(toks.size() == 1)
				res = e.show_books({.type = Executor::BookFilter::Field::All});
			else if(toks.size() == 2)
				res = e.show_books(parse_book_filter(toks[1]));
			else
				throw BusinessError{"wrong number of argument for show"};
			render_books(os, res);
		}
		else if(op == "buy")
		{
			ensure_size<3>(toks);
			os << e.buy(parse_isbn(toks[1]), parse_int(toks[2])) << '\n';
		}
		else if(op == "select")
		{
			ensure_size<2>(toks);
			e.select(parse_isbn(toks[1]));
		}
		else if(op == "modify")
		{
			if(toks.size() >= 2)
				e.modify(parse_book_patch({toks.begin() + 1, toks.end()}));
			else
				throw BusinessError{"no enough argument for modify"};
		}
		else if(op == "import")
		{
			ensure_size<3>(toks);
			e.import_book(parse_int(toks[1]), parse_money(toks[2]));
		}
		else if(op == "log")
		{
			ensure_size<1>(toks);
			render_log(os, e.get_log());
		}
		else if(op == "report")
		{
			ensure_size<2>(toks);
			auto log = e.get_log();
			if(toks[1] == "finance")
				render_report_finance(os, log);
			else if(toks[1] == "employee")
				render_report_employee(os, log);
			else
				throw BusinessError{std::format("report {} command not supported", toks[1])};
		}
		else
			throw BusinessError{std::format("command {} not supported", op)};
		return true;
	}
	catch(BusinessError &e)
	{
#ifndef NDEBUG
		std::cerr << e.what() << '\n';
#endif
		os << "Invalid\n";
		return true;
	}
}
} // namespace reverSilly::Bookstore::cli