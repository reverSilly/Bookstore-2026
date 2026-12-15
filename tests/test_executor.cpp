#include "doctest.h"
#include "executor/Executor.hpp"
#include "schema/events.hpp"
#include "schema/records.hpp"
#include "state/Session.hpp"
#include "utility/error.hpp"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace
{
namespace fs = std::filesystem;
using namespace reverSilly::Bookstore;

struct TempDir
{
	fs::path dir;

	explicit TempDir(const std::string &tag)
	{
		static std::uint64_t counter = 0;
		dir = fs::temp_directory_path() /
			  ("bookstore_exec_test_" + tag + "_" + std::to_string(++counter));
		fs::remove_all(dir);
		fs::create_directories(dir);
	}

	~TempDir()
	{
		std::error_code ec;
		fs::remove_all(dir, ec);
	}

	std::string prefix(const std::string &name) const
	{
		return (dir / name).string();
	}
};
} // namespace

TEST_CASE("Session: nested login stack, duplicate logins, and per-frame selection")
{
	Session s;
	CHECK(s.user() == UserId(""));
	CHECK(s.privilege() == Privilege::Guest);
	CHECK_FALSE(s.selected().has_value());
	CHECK_FALSE(s.is_logged_in(UserId("root")));
	CHECK_THROWS_AS(s.pop(), BusinessError);
	CHECK_THROWS_AS(s.require(Privilege::Customer), BusinessError);

	// Push root #1 and select book 10
	s.push(UserId("root"), Privilege::Owner);
	s.select(10);
	CHECK(s.user() == UserId("root"));
	CHECK(s.privilege() == Privilege::Owner);
	CHECK(s.selected() == std::optional<ObjectID>{10});
	CHECK(s.is_logged_in(UserId("root")));

	// Nested push same user root #2: selection starts empty
	s.push(UserId("root"), Privilege::Owner);
	CHECK_FALSE(s.selected().has_value());
	s.select(20);

	// Nested push staff alice: selection starts empty, privilege drops to Staff
	s.push(UserId("alice"), Privilege::Staff);
	CHECK(s.user() == UserId("alice"));
	CHECK(s.privilege() == Privilege::Staff);
	CHECK_THROWS_AS(s.require(Privilege::Owner), BusinessError);
	s.select(30);

	// Pop alice -> back to root #2 (book 20)
	s.pop();
	CHECK(s.user() == UserId("root"));
	CHECK(s.selected() == std::optional<ObjectID>{20});
	CHECK_FALSE(s.is_logged_in(UserId("alice")));
	CHECK(s.is_logged_in(UserId("root")));

	// Pop root #2 -> root #1 is STILL logged in (book 10)
	s.pop();
	CHECK(s.is_logged_in(UserId("root")));
	CHECK(s.selected() == std::optional<ObjectID>{10});

	// Pop root #1 -> guest
	s.pop();
	CHECK_FALSE(s.is_logged_in(UserId("root")));
	CHECK(s.privilege() == Privilege::Guest);
	CHECK_THROWS_AS(s.pop(), BusinessError);
}

TEST_CASE("Executor: genesis root, su/passwd/useradd/register/delete rules")
{
	TempDir tmp("accounts");
	const std::string pfx = tmp.prefix("db");

	Executor exec(pfx);

	// Genesis root exists; wrong password or passwordless guest login fails
	CHECK_THROWS_AS(exec.su(UserId("root"), Password("wrong")), BusinessError);
	CHECK_THROWS_AS(exec.su(UserId("root"), std::nullopt), BusinessError);
	CHECK_THROWS_AS(exec.su(UserId("nobody"), Password("123")), BusinessError);
	CHECK_THROWS_AS(exec.logout(), BusinessError);

	// Guest can register a {1} customer
	exec.register_user(UserId("cust1"), Password("p1"), Username("CustomerOne"));
	CHECK_THROWS_AS(exec.register_user(UserId("cust1"), Password("p2"), Username("Dup")),
					BusinessError);

	// Login as root
	exec.su(UserId("root"), Password("sjtu"));

	// Root -> root without password is NOT allowed (equal privilege)
	CHECK_THROWS_AS(exec.su(UserId("root"), std::nullopt), BusinessError);
	// Root -> root WITH password is allowed
	exec.su(UserId("root"), Password("sjtu"));
	exec.logout();

	// useradd privilege boundaries for Owner {7}
	CHECK_THROWS_AS(exec.useradd(UserId("bad0"), Password("p"), Privilege::Guest, Username("g")),
					BusinessError);
	CHECK_THROWS_AS(exec.useradd(UserId("bad7"), Password("p"), Privilege::Owner, Username("o")),
					BusinessError);
	CHECK_THROWS_AS(exec.useradd(UserId("bad2"), Password("p"), Privilege{2}, Username("x")),
					BusinessError);
	CHECK_THROWS_AS(exec.useradd(UserId("cust1"), Password("p"), Privilege::Staff, Username("dup")),
					BusinessError);

	exec.useradd(UserId("staff1"), Password("sp1"), Privilege::Staff, Username("StaffOne"));

	// Root -> staff1 without password succeeds (strictly higher privilege)
	exec.su(UserId("staff1"), std::nullopt);
	CHECK(exec.session.privilege() == Privilege::Staff);

	// Staff {3} can useradd {1} only, cannot useradd {3} or {7}
	CHECK_THROWS_AS(exec.useradd(UserId("staff2"), Password("p"), Privilege::Staff, Username("s2")),
					BusinessError);
	exec.useradd(UserId("cust2"), Password("cp2"), Privilege::Customer, Username("CustomerTwo"));

	// Staff cannot omit current password in passwd, and cannot delete users
	CHECK_THROWS_AS(exec.passwd(UserId("cust2"), std::nullopt, Password("newp")), BusinessError);
	CHECK_THROWS_AS(exec.passwd(UserId("cust2"), Password("wrong"), Password("newp")),
					BusinessError);
	exec.passwd(UserId("cust2"), Password("cp2"), Password("cp2_new"));
	CHECK_THROWS_AS(exec.delete_user(UserId("cust2")), BusinessError);

	// Staff -> cust2 without password succeeds; cust2 -> staff1 without password fails
	exec.su(UserId("cust2"), std::nullopt);
	CHECK_THROWS_AS(exec.su(UserId("staff1"), std::nullopt), BusinessError);

	// Pop back to root
	exec.logout(); // pop cust2
	// While staff1 is on stack, push root on top and try deleting staff1 -> must fail!
	exec.su(UserId("root"), Password("sjtu"));
	CHECK_THROWS_AS(exec.delete_user(UserId("staff1")), BusinessError);
	CHECK_THROWS_AS(exec.delete_user(UserId("nonexistent")), BusinessError);

	// Root can omit current password in passwd, but wrong provided current password still fails
	CHECK_THROWS_AS(exec.passwd(UserId("cust1"), Password("wrong"), Password("np")), BusinessError);
	exec.passwd(UserId("cust1"), std::nullopt, Password("p1_reset"));

	// Pop top root, pop staff1 -> back to bottom root; now staff1 is logged out and deletable
	exec.logout();
	exec.logout();
	exec.delete_user(UserId("staff1"));
	CHECK_THROWS_AS(exec.su(UserId("staff1"), std::nullopt), BusinessError);

	// Verify cust1 reset password works
	exec.su(UserId("cust1"), Password("p1_reset"));
}

TEST_CASE("Executor: select, nested modify -ISBN, indices, show_books, import, buy, and finance")
{
	TempDir tmp("books");
	const std::string pfx = tmp.prefix("db");

	Executor exec(pfx);
	exec.su(UserId("root"), Password("sjtu"));
	exec.useradd(UserId("staff"), Password("sp"), Privilege::Staff, Username("Staff"));
	exec.useradd(UserId("buyer"), Password("bp"), Privilege::Customer, Username("Buyer"));

	// No book selected -> modify / import must fail
	CHECK_THROWS_AS(exec.modify(Executor::BookPatch{.price = Money{100}}), BusinessError);
	CHECK_THROWS_AS(exec.import_book(5, Money{500}), BusinessError);

	// Select creates new book with default empty metadata & 0 stock/price
	exec.select(ISBN("978-B"));
	CHECK_THROWS_AS(exec.modify(Executor::BookPatch{}), BusinessError); // empty patch
	CHECK_THROWS_AS(exec.modify(Executor::BookPatch{.isbn = ISBN("978-B")}),
					BusinessError); // same ISBN forbidden
	CHECK_THROWS_AS(exec.modify(Executor::BookPatch{.price = Money{-1}}), BusinessError);

	exec.modify(Executor::BookPatch{
		.price = Money{4500},
		.name = BookName("Dune"),
		.author = Author("Herbert"),
		.keyword = Keyword("scifi|classic"),
	});

	// Nested login stack edge case: root holds book "978-B" selected;
	// nested staff selects "978-B", renames ISBN to "978-A", then logs out.
	// Root's selection MUST still point to the same book!
	exec.su(UserId("staff"), std::nullopt);
	exec.select(ISBN("978-B"));
	exec.modify(Executor::BookPatch{.isbn = ISBN("978-A")});
	exec.logout(); // back to root

	// Root imports into its still-selected book (now ISBN "978-A")
	CHECK_THROWS_AS(exec.import_book(0, Money{100}), BusinessError);
	CHECK_THROWS_AS(exec.import_book(5, Money{0}), BusinessError);
	exec.import_book(10, Money{20000}); // expense 200.00

	// Create a second book "978-C" with 0.00 price and same keyword "classic"
	exec.select(ISBN("978-C"));
	// Renaming to existing ISBN "978-A" must fail
	CHECK_THROWS_AS(exec.modify(Executor::BookPatch{.isbn = ISBN("978-A")}), BusinessError);
	exec.modify(Executor::BookPatch{
		.name = BookName("FreeBook"),
		.author = Author("Herbert"),
		.keyword = Keyword("classic|free"),
	});
	exec.import_book(3, Money{100}); // expense 1.00

	// Verify show_books across all 5 filter modes (sorted by ISBN ascending)
	auto all = exec.show_books({Executor::BookFilter::Field::All, ""});
	REQUIRE(all.size() == 2);
	CHECK(all[0].isbn == ISBN("978-A"));
	CHECK(all[0].stock == 10);
	CHECK(all[1].isbn == ISBN("978-C"));
	CHECK(all[1].stock == 3);

	auto by_isbn = exec.show_books({Executor::BookFilter::Field::Isbn, "978-A"});
	REQUIRE(by_isbn.size() == 1);
	CHECK(by_isbn[0].name == BookName("Dune"));
	CHECK(exec.show_books({Executor::BookFilter::Field::Isbn, "978-B"}).empty());

	auto by_name = exec.show_books({Executor::BookFilter::Field::Name, "Dune"});
	REQUIRE(by_name.size() == 1);
	CHECK(by_name[0].isbn == ISBN("978-A"));

	auto by_author = exec.show_books({Executor::BookFilter::Field::Author, "Herbert"});
	REQUIRE(by_author.size() == 2);
	CHECK(by_author[0].isbn == ISBN("978-A"));
	CHECK(by_author[1].isbn == ISBN("978-C"));

	auto by_kw = exec.show_books({Executor::BookFilter::Field::Keyword, "classic"});
	REQUIRE(by_kw.size() == 2);
	CHECK(by_kw[0].isbn == ISBN("978-A"));
	CHECK(by_kw[1].isbn == ISBN("978-C"));

	// Buyer purchases both paid book and 0.00-price book
	exec.su(UserId("buyer"), std::nullopt);
	CHECK_THROWS_AS(exec.buy(ISBN("978-A"), 0), BusinessError);
	CHECK_THROWS_AS(exec.buy(ISBN("978-A"), 11), BusinessError);
	CHECK_THROWS_AS(exec.buy(ISBN("978-NOPE"), 1), BusinessError);
	CHECK_THROWS_AS(exec.show_finance(std::nullopt), BusinessError); // buyer lacks {7}
	CHECK_THROWS_AS(exec.get_log(), BusinessError);

	CHECK(exec.buy(ISBN("978-A"), 2) == Money{9000}); // income 90.00
	CHECK(exec.buy(ISBN("978-C"), 1) == Money{0});	  // income 0.00, still 1 trade

	// Back to root: check finance (4 total trades: +200 exp, +1 exp, +90 inc, +0 inc)
	exec.logout();
	auto fin_all = exec.show_finance(std::nullopt);
	REQUIRE(fin_all.has_value());
	CHECK(fin_all->income == Money{9000});
	CHECK(fin_all->expense == Money{20100});

	CHECK_FALSE(exec.show_finance(0).has_value()); // Count == 0 -> empty line

	auto fin_last2 = exec.show_finance(2);
	REQUIRE(fin_last2.has_value());
	CHECK(fin_last2->income == Money{9000});
	CHECK(fin_last2->expense == Money{0});

	auto fin_last1 = exec.show_finance(1);
	REQUIRE(fin_last1.has_value());
	CHECK(fin_last1->income == Money{0});
	CHECK(fin_last1->expense == Money{0});

	CHECK_THROWS_AS(exec.show_finance(5), BusinessError);

	auto events = exec.get_log();
	CHECK(events.size() == exec.log.size());
	for(std::size_t i = 0; i < events.size(); ++i)
		CHECK(events[i].id == i);
}

TEST_CASE("Executor: persistence across restarts and empty-finance behavior")
{
	TempDir tmp("restart");
	const std::string pfx = tmp.prefix("db");

	std::size_t log_len_after_first = 0;
	{
		Executor exec(pfx);
		exec.su(UserId("root"), Password("sjtu"));

		// 0 transactions: show_finance() -> {0, 0}, show_finance(0) -> nullopt, show_finance(1) ->
		// throw
		auto zero = exec.show_finance(std::nullopt);
		REQUIRE(zero.has_value());
		CHECK(zero->income == Money{0});
		CHECK(zero->expense == Money{0});
		CHECK_FALSE(exec.show_finance(0).has_value());
		CHECK_THROWS_AS(exec.show_finance(1), BusinessError);

		exec.register_user(UserId("u1"), Password("pw1"), Username("User1"));
		exec.select(ISBN("ISBN-R1"));
		exec.modify(Executor::BookPatch{.price = Money{1234}, .name = BookName("Persist")});
		exec.import_book(4, Money{1000});
		log_len_after_first = exec.log.size();
	}

	// Reopen: session must be empty, root must NOT be duplicated, state must persist
	{
		Executor exec(pfx);
		CHECK(exec.session.privilege() == Privilege::Guest);
		CHECK(exec.log.size() == log_len_after_first);

		exec.su(UserId("u1"), Password("pw1"));
		CHECK(exec.buy(ISBN("ISBN-R1"), 3) == Money{3702});

		exec.su(UserId("root"), Password("sjtu"));
		auto fin = exec.show_finance(std::nullopt);
		REQUIRE(fin.has_value());
		CHECK(fin->income == Money{3702});
		CHECK(fin->expense == Money{1000});

		auto books = exec.show_books({Executor::BookFilter::Field::Name, "Persist"});
		REQUIRE(books.size() == 1);
		CHECK(books[0].stock == 1);
	}
}