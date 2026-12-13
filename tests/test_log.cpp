#include "doctest.h"
#include "log/EventLog.hpp"
#include "schema/events.hpp"
#include "schema/records.hpp"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <variant>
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
			  ("bookstore_log_test_" + tag + "_" + std::to_string(++counter));
		fs::remove_all(dir);
		fs::create_directories(dir);
	}

	~TempDir()
	{
		std::error_code ec;
		fs::remove_all(dir, ec);
	}

	fs::path path(const std::string &name) const
	{
		return dir / name;
	}
};
} // namespace

TEST_CASE("Privilege: capability lattice and strict containment")
{
	static_assert(std::is_trivially_copyable_v<Privilege>);
	static_assert(sizeof(Privilege) == 1);

	Privilege def;
	CHECK(def == Privilege::Guest);

	CHECK(Privilege::Guest.has(Privilege::Guest));
	CHECK_FALSE(Privilege::Guest.has(Privilege::Customer));
	CHECK_FALSE(Privilege::Guest.has(Privilege::Staff));
	CHECK_FALSE(Privilege::Guest.has(Privilege::Owner));

	CHECK(Privilege::Customer.has(Privilege::Guest));
	CHECK(Privilege::Customer.has(Privilege::Customer));
	CHECK_FALSE(Privilege::Customer.has(Privilege::Staff));
	CHECK_FALSE(Privilege::Customer.has(Privilege::Owner));

	CHECK(Privilege::Staff.has(Privilege::Guest));
	CHECK(Privilege::Staff.has(Privilege::Customer));
	CHECK(Privilege::Staff.has(Privilege::Staff));
	CHECK_FALSE(Privilege::Staff.has(Privilege::Owner));

	CHECK(Privilege::Owner.has(Privilege::Guest));
	CHECK(Privilege::Owner.has(Privilege::Customer));
	CHECK(Privilege::Owner.has(Privilege::Staff));
	CHECK(Privilege::Owner.has(Privilege::Owner));

	auto strictly_higher = [](Privilege cur, Privilege target)
	{ return cur.has(target) && cur != target; };
	CHECK(strictly_higher(Privilege::Owner, Privilege::Staff));
	CHECK(strictly_higher(Privilege::Staff, Privilege::Customer));
	CHECK(strictly_higher(Privilege::Customer, Privilege::Guest));
	CHECK_FALSE(strictly_higher(Privilege::Staff, Privilege::Staff));
	CHECK_FALSE(strictly_higher(Privilege::Customer, Privilege::Staff));
}

TEST_CASE("Schema records and Event: traits and default values")
{
	static_assert(std::is_trivially_copyable_v<Meta>);
	static_assert(std::is_trivially_copyable_v<Account>);
	static_assert(std::is_trivially_copyable_v<Book>);
	static_assert(std::is_trivially_copyable_v<FinancialPrefix>);
	static_assert(std::is_trivially_copyable_v<Event>);

	Book b;
	CHECK(b.stock == 0);
	CHECK(b.price == Money{0});
	CHECK(b.isbn.str().empty());
	CHECK(b.name.str().empty());
	CHECK(b.author.str().empty());
	CHECK(b.keyword.str().empty());

	Event e;
	CHECK(e.id == 0);
	CHECK(e.operator_id.str().empty());
}

TEST_CASE("EventLog: empty state, monotonic id assignment, and out-of-range check")
{
	TempDir tmp("empty_and_ids");
	const fs::path log_file = tmp.path("events.log");

	EventLog log{log_file};
	CHECK(log.size() == 0);
	CHECK_THROWS_AS((void)log[0], std::out_of_range);

	Event e0{
		.id = 999, // must be overwritten with 0
		.operator_id = UserId("root"),
		.payload =
			Event::AccountCreate{
				.account =
					Account{
						.userid = UserId("root"),
						.password = Password("sjtu"),
						.username = Username("root"),
						.privilege = Privilege::Owner,
					},
			},
	};
	Event e1{
		.id = 42, // must be overwritten with 1
		.operator_id = UserId("root"),
		.payload = Event::AccountDelete{.userid = UserId("ghost")},
	};

	CHECK(log.push_back(e0) == 0);
	CHECK(log.push_back(e1) == 1);
	CHECK(log.size() == 2);
	CHECK_THROWS_AS((void)log[2], std::out_of_range);

	Event r0 = log[0];
	Event r1 = log[1];
	CHECK(r0.id == 0);
	CHECK(r1.id == 1);
	e0.id = 0;
	e1.id = 1;
	CHECK(r0 == e0);
	CHECK(r1 == e1);
}

TEST_CASE("EventLog: all 6 payload variants round-trip across reopen")
{
	TempDir tmp("all_variants");
	const fs::path log_file = tmp.path("events.log");

	Account staff_before{
		.userid = UserId("alice"),
		.password = Password("old_pw"),
		.username = Username("Alice"),
		.privilege = Privilege::Staff,
	};
	Account staff_after = staff_before;
	staff_after.password = Password("new_pw");

	Book book_init{
		.stock = 0,
		.price = Money{0},
		.isbn = ISBN("978-0-13-110362-7"),
		.name = BookName(""),
		.author = Author(""),
		.keyword = Keyword(""),
	};
	Book book_edited{
		.stock = 0,
		.price = Money{5999},
		.isbn = ISBN("978-0-13-110362-7"),
		.name = BookName("The C Programming Language"),
		.author = Author("K&R"),
		.keyword = Keyword("C|programming|classic"),
	};

	std::vector<Event> expected = {
		Event{
			.id = 0,
			.operator_id = UserId("root"),
			.payload = Event::AccountCreate{.account = staff_before},
		},
		Event{
			.id = 1,
			.operator_id = UserId("alice"),
			.payload = Event::AccountModify{.before = staff_before, .after = staff_after},
		},
		Event{
			.id = 2,
			.operator_id = UserId("alice"),
			.payload = Event::BookCreate{.book_id = 0, .book = book_init},
		},
		Event{
			.id = 3,
			.operator_id = UserId("alice"),
			.payload = Event::BookModify{.book_id = 0, .before = book_init, .after = book_edited},
		},
		Event{
			.id = 4,
			.operator_id = UserId("alice"),
			.payload = Event::BookStock{.book_id = 0, .delta_stock = 10, .amount = Money{30000}},
		},
		Event{
			.id = 5,
			.operator_id = UserId("bob"),
			.payload = Event::BookStock{.book_id = 0, .delta_stock = -2, .amount = Money{11998}},
		},
		Event{
			.id = 6,
			.operator_id = UserId("bob"),
			.payload = Event::BookStock{.book_id = 0, .delta_stock = -1, .amount = Money{0}},
		},
		Event{
			.id = 7,
			.operator_id = UserId("root"),
			.payload = Event::AccountDelete{.userid = UserId("alice")},
		},
	};

	{
		EventLog log{log_file};
		for(std::size_t i = 0; i < expected.size(); ++i)
			CHECK(log.push_back(expected[i]) == i);
		log.flush();
	}

	{
		EventLog reopened{log_file};
		REQUIRE(reopened.size() == expected.size());
		for(std::size_t i = 0; i < expected.size(); ++i)
		{
			Event got = reopened[i];
			CHECK(got == expected[i]);
			CHECK(got.id == i);
		}
		CHECK(std::holds_alternative<Event::AccountCreate>(reopened[0].payload));
		CHECK(std::holds_alternative<Event::AccountModify>(reopened[1].payload));
		CHECK(std::holds_alternative<Event::BookCreate>(reopened[2].payload));
		CHECK(std::holds_alternative<Event::BookModify>(reopened[3].payload));
		CHECK(std::holds_alternative<Event::BookStock>(reopened[4].payload));
		CHECK(std::holds_alternative<Event::BookStock>(reopened[5].payload));
		CHECK(std::holds_alternative<Event::BookStock>(reopened[6].payload));
		CHECK(std::holds_alternative<Event::AccountDelete>(reopened[7].payload));

		// Append after reopen continues monotonic id sequence
		Event extra{
			.id = 0,
			.operator_id = UserId("root"),
			.payload = Event::BookStock{.book_id = 0, .delta_stock = 5, .amount = Money{15000}},
		};
		CHECK(reopened.push_back(extra) == expected.size());
		extra.id = expected.size();
		CHECK(reopened[expected.size()] == extra);
		CHECK(reopened.size() == expected.size() + 1);
	}
}

TEST_CASE("EventLog: batch append and random-access persistence")
{
	TempDir tmp("batch");
	const fs::path log_file = tmp.path("batch.log");
	constexpr std::size_t kCount = 200;

	std::vector<Event> expected;
	expected.reserve(kCount);
	{
		EventLog log{log_file};
		for(std::size_t i = 0; i < kCount; ++i)
		{
			Event e{
				.id = i,
				.operator_id = UserId("op_" + std::to_string(i % 7)),
				.payload =
					Event::BookStock{
						.book_id = static_cast<ObjectID>(i % 13),
						.delta_stock = (i % 2 == 0) ? static_cast<std::int64_t>(i + 1)
													: -static_cast<std::int64_t>(i + 1),
						.amount = Money{static_cast<std::int64_t>(i * 105)},
					},
			};
			CHECK(log.push_back(e) == i);
			expected.push_back(e);
		}
		log.flush();
	}

	EventLog reopened{log_file};
	REQUIRE(reopened.size() == kCount);
	for(std::size_t i = kCount; i > 0; --i)
		CHECK(reopened[i - 1] == expected[i - 1]);
}

TEST_CASE("EventLog: rejects truncated/corrupted log file on open")
{
	TempDir tmp("corrupt");
	const fs::path bad_file = tmp.path("bad.log");

	{
		std::ofstream out(bad_file, std::ios::binary);
		const char garbage[7] = {'b', 'a', 'd', 'd', 'a', 't', 'a'};
		out.write(garbage, sizeof(garbage));
	}

	CHECK_THROWS_AS((void)EventLog{bad_file}, std::invalid_argument);
}