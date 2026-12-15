#include "cli/dispatcher.hpp"
#include "cli/renderer.hpp"
#include "doctest.h"
#include "executor/Executor.hpp"
#include "schema/records.hpp"
#include "utility/money.hpp"

#include <cstdint>
#include <filesystem>
#include <format>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace
{
namespace fs = std::filesystem;
using namespace reverSilly::Bookstore;
using namespace reverSilly::Bookstore::cli;

struct TempDir
{
	fs::path dir;

	explicit TempDir(std::string const &tag)
	{
		static std::uint64_t counter = 0;
		dir = fs::temp_directory_path() /
			  ("bookstore_cli_test_" + tag + "_" + std::to_string(++counter));
		fs::remove_all(dir);
		fs::create_directories(dir);
	}

	~TempDir()
	{
		std::error_code ec;
		fs::remove_all(dir, ec);
	}

	std::string prefix(std::string const &name) const
	{
		return (dir / name).string();
	}
};

std::string run_script(Executor &exec, std::vector<std::string_view> const &lines,
					   bool *exited_cleanly = nullptr)
{
	std::ostringstream oss;
	bool exited = false;
	for(auto line : lines)
	{
		if(!dispatch(line, exec, oss))
		{
			exited = true;
			break;
		}
	}
	if(exited_cleanly)
		*exited_cleanly = exited;
	return oss.str();
}
} // namespace

TEST_CASE("Money: std::formatter and operator<< formatting")
{
	CHECK(std::format("{}", Money{0}) == "0.00");
	CHECK(std::format("{}", Money{1}) == "0.01");
	CHECK(std::format("{}", Money{5}) == "0.05");
	CHECK(std::format("{}", Money{10}) == "0.10");
	CHECK(std::format("{}", Money{1050}) == "10.50");
	CHECK(std::format("{}", Money{123456789}) == "1234567.89");

	// Negative amounts including sub-dollar (-0.01, -0.05)
	CHECK(std::format("{}", Money{-1}) == "-0.01");
	CHECK(std::format("{}", Money{-5}) == "-0.05");
	CHECK(std::format("{}", Money{-123}) == "-1.23");

	// Width/alignment inherited from std::formatter<std::string_view>
	CHECK(std::format("{:>8}", Money{1250}) == "   12.50");

	std::ostringstream oss;
	oss << Money{4567890} << ' ' << Money{-5};
	CHECK(oss.str() == "45678.90 -0.05");
}

TEST_CASE("Renderer: render_books and render_finance exact format")
{
	std::ostringstream oss;

	// Empty book list -> single newline
	render_books(oss, {});
	CHECK(oss.str() == "\n");

	// Populated and default-initialized books
	oss.str("");
	oss.clear();
	std::vector<Book> books{
		Book{.stock = 0, .price = Money{0}, .isbn = ISBN("A-1")},
		Book{.stock = 42,
			 .price = Money{1999},
			 .isbn = ISBN("B-2"),
			 .name = BookName("TAOCP"),
			 .author = Author("Knuth"),
			 .keyword = Keyword("zeta|alpha|beta")},
	};
	render_books(oss, books);
	CHECK(oss.str() == "A-1\t\t\t\t0.00\t0\n"
					   "B-2\tTAOCP\tKnuth\tzeta|alpha|beta\t19.99\t42\n");

	// Finance rendering: nullopt (Count == 0) vs zero vs values
	oss.str("");
	oss.clear();
	render_finance(oss, std::nullopt);
	CHECK(oss.str() == "\n");

	oss.str("");
	oss.clear();
	render_finance(oss, FinancialPrefix{Money{0}, Money{0}});
	CHECK(oss.str() == "+ 0.00 - 0.00\n");

	oss.str("");
	oss.clear();
	render_finance(oss, FinancialPrefix{Money{123}, Money{4567890}});
	CHECK(oss.str() == "+ 1.23 - 45678.90\n");
}

TEST_CASE("Dispatcher: blank lines, invalid syntax, and quit/exit handling")
{
	TempDir tmp("quit_blank");
	Executor exec{tmp.prefix("db")};
	std::ostringstream oss;

	// Blank / space-only / CRLF lines produce no output and keep running
	CHECK(dispatch("", exec, oss));
	CHECK(dispatch("     ", exec, oss));
	CHECK(dispatch("\r", exec, oss));
	CHECK(dispatch("   \r", exec, oss));
	CHECK(oss.str().empty());

	// Illegal characters, unknown commands, and quit/exit with extra args -> Invalid, no exit
	CHECK(dispatch("su\troot sjtu", exec, oss));
	CHECK(dispatch("unknown_cmd", exec, oss));
	CHECK(dispatch("quit extra", exec, oss));
	CHECK(dispatch("exit 123", exec, oss));
	CHECK(oss.str() == "Invalid\nInvalid\nInvalid\nInvalid\n");

	// Exact quit / exit (with optional spaces and CRLF) return false and print nothing
	oss.str("");
	oss.clear();
	CHECK_FALSE(dispatch("quit", exec, oss));
	CHECK_FALSE(dispatch("   exit   \r", exec, oss));
	CHECK(oss.str().empty());
}

TEST_CASE("Dispatcher: account commands, passwd optional middle arg, and logout arg check")
{
	TempDir tmp("accounts");
	Executor exec{tmp.prefix("db")};

	std::string out =
		run_script(exec, {
							 "su root sjtu",
							 "useradd staff1 pw1 3 StaffOne",
							 "register cust1 cpw1 CustOne",
							 // Owner omits CurrentPassword (3 tokens)
							 "passwd cust1 newcpw1",
							 // Staff logs in without password because root > staff1
							 "su staff1",
							 // logout with extra arg must fail and NOT log out
							 "logout extra",
							 // Still logged in as staff1, so passwd without cur fails
							 "passwd cust1 cpw2",
							 // Normal 4-token passwd succeeds
							 "passwd cust1 newcpw1 newcpw2",
							 "logout",
							 // Back to root; delete logged-in root fails, delete cust1 succeeds
							 "delete root",
							 "delete cust1",
							 // Wrong arg counts
							 "su",
							 "su root sjtu extra",
							 "register a b",
							 "useradd a b 1 c d",
							 "delete",
							 "passwd a",
							 "passwd a b c d",
						 });

	CHECK(out == "Invalid\n" // logout extra
				 "Invalid\n" // staff1 passwd without cur
				 "Invalid\n" // delete logged-in root
				 "Invalid\n" // su (1 tok)
				 "Invalid\n" // su (4 tok)
				 "Invalid\n" // register (3 tok)
				 "Invalid\n" // useradd (6 tok)
				 "Invalid\n" // delete (1 tok)
				 "Invalid\n" // passwd (2 tok)
				 "Invalid\n" // passwd (5 tok)
	);
}

TEST_CASE("Dispatcher: books, show/show finance routing, and report/log privilege")
{
	TempDir tmp("books_finance");
	Executor exec{tmp.prefix("db")};

	bool exited = false;
	std::string out = run_script(
		exec,
		{
			"su root sjtu",
			// No books yet -> blank line
			"show",
			// No trades yet -> + 0.00 - 0.00; Count == 0 -> blank line; Count == 1 -> Invalid
			"show finance",
			"show finance 0",
			"show finance 1",
			"show finance 1 2",
			// Create two books out of ISBN order to verify ascending sort
			"select B-200",
			"modify -name=\"Beta\" -author=\"Bob\" -keyword=\"z|a\" -price=25.5",
			"import 10 100.00",
			"select A-100",
			"modify -name=\"Alpha\" -author=\"Alice\" -keyword=\"a|b\" -price=12.50",
			"import 4 20.00",
			// Invalid modify cases
			"modify",
			"modify -ISBN=A-100",
			"modify -price=1 -price=2",
			// Show all (sorted by ISBN: A-100 then B-200)
			"show",
			// Filtered show + empty match + multi-keyword rejection
			"show -ISBN=B-200",
			"show -name=\"Alpha\"",
			"show -author=\"Bob\"",
			"show -keyword=\"a\"",
			"show -keyword=\"nonexistent\"",
			"show -keyword=\"a|b\"",
			"show -ISBN=A-100 extra",
			// Buy: prints total cost
			"buy A-100 3",
			"buy A-100 2", // insufficient stock (only 1 left)
			// Finance now has 3 trades: import 100.00, import 20.00, buy 37.50
			"show finance",
			"show finance 1",
			"show finance 2",
			"show finance 3",
			"show finance 4",
			"show finance 0",
			// report unknown subcommand -> Invalid
			"report unknown",
			"report finance extra",
			"log extra",
			// Non-owner cannot run report/log
			"register c1 p1 Customer",
			"su c1 p1",
			"show finance",
			"report finance",
			"report employee",
			"log",
			"quit",
			// Line after quit must never execute
			"invalid_after_quit",
		},
		&exited);

	CHECK(exited);
	CHECK(out == "\n"									// show (empty)
				 "+ 0.00 - 0.00\n"						// show finance (0 trades)
				 "\n"									// show finance 0
				 "Invalid\n"							// show finance 1
				 "Invalid\n"							// show finance 1 2
				 "Invalid\n"							// modify (no args)
				 "Invalid\n"							// modify same ISBN
				 "Invalid\n"							// modify duplicate -price
				 "A-100\tAlpha\tAlice\ta|b\t12.50\t4\n" // show all #1
				 "B-200\tBeta\tBob\tz|a\t25.50\t10\n"	// show all #2
				 "B-200\tBeta\tBob\tz|a\t25.50\t10\n"	// show -ISBN=B-200
				 "A-100\tAlpha\tAlice\ta|b\t12.50\t4\n" // show -name="Alpha"
				 "B-200\tBeta\tBob\tz|a\t25.50\t10\n"	// show -author="Bob"
				 "A-100\tAlpha\tAlice\ta|b\t12.50\t4\n" // show -keyword="a" #1
				 "B-200\tBeta\tBob\tz|a\t25.50\t10\n"	// show -keyword="a" #2
				 "\n"									// show -keyword="nonexistent"
				 "Invalid\n"							// show -keyword="a|b"
				 "Invalid\n"							// show extra arg
				 "37.50\n"								// buy A-100 3
				 "Invalid\n"							// buy A-100 2 (stock=1)
				 "+ 37.50 - 120.00\n"					// show finance (all 3)
				 "+ 37.50 - 0.00\n"						// show finance 1
				 "+ 37.50 - 20.00\n"					// show finance 2
				 "+ 37.50 - 120.00\n"					// show finance 3
				 "Invalid\n"							// show finance 4
				 "\n"									// show finance 0
				 "Invalid\n"							// report unknown
				 "Invalid\n"							// report finance extra
				 "Invalid\n"							// log extra
				 "Invalid\n"							// c1 show finance
				 "Invalid\n"							// c1 report finance
				 "Invalid\n"							// c1 report employee
				 "Invalid\n"							// c1 log
	);
}

TEST_CASE("Dispatcher: owner report/log succeed and state persists across restart")
{
	TempDir tmp("persist");
	std::string const db = tmp.prefix("store");

	{
		Executor exec{db};
		std::string out = run_script(exec, {
											   "su root sjtu",
											   "select 978-1",
											   "modify -name=\"Persist\" -price=9.99",
											   "import 5 30.00",
											   "buy 978-1 2",
											   "quit",
										   });
		CHECK(out == "19.98\n");
	}

	// Reopen on same prefix: session stack must be empty, data must survive
	{
		Executor exec{db};
		std::ostringstream oss;
		// Guest before login -> Invalid
		CHECK(dispatch("show", exec, oss));
		CHECK(oss.str() == "Invalid\n");

		oss.str("");
		oss.clear();
		CHECK(dispatch("su root sjtu", exec, oss));
		CHECK(dispatch("show", exec, oss));
		CHECK(dispatch("show finance", exec, oss));
		CHECK(oss.str() == "978-1\tPersist\t\t\t9.99\t3\n"
						   "+ 19.98 - 30.00\n");

		// Owner report / log commands succeed without printing Invalid
		for(std::string_view cmd :
			std::vector<std::string_view>{"report finance", "report employee", "log"})
		{
			std::ostringstream rep;
			CHECK(dispatch(cmd, exec, rep));
			CHECK(rep.str().find("Invalid") == std::string::npos);
		}
	}
}