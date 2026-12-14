#include "doctest.h"
#include "log/EventLog.hpp"
#include "projection/AccountProjection.hpp"
#include "projection/BookBodyProjection.hpp"
#include "projection/BookFieldIndexProjection.hpp"
#include "projection/FinanceProjection.hpp"
#include "projection/IsbnIndexProjection.hpp"
#include "projection/KeywordIndexProjection.hpp"
#include "projection/ProjectionManager.hpp"
#include "projection/projection.hpp"
#include "schema/events.hpp"
#include "schema/records.hpp"

#include <cstdint>
#include <filesystem>
#include <stdexcept>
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
			  ("bookstore_proj_test_" + tag + "_" + std::to_string(++counter));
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

template <typename MultiMap, typename K>
std::vector<ObjectID> lookup_multimap(MultiMap &m, K const &k)
{
	std::vector<ObjectID> res;
	auto k_idx = m.template get<false>(k);
	if(k_idx == MultiMap::npos)
		return res;
	for(auto it = m.find(k_idx); it != m.end() && it.k.k == k; ++it)
		res.push_back(*it);
	return res;
}

Book make_book(const std::string &isbn, const std::string &name = "",
			   const std::string &author = "", const std::string &keyword = "",
			   Money price = Money{0}, std::int64_t stock = 0)
{
	return Book{
		.stock = stock,
		.price = price,
		.isbn = ISBN(isbn),
		.name = BookName(name),
		.author = Author(author),
		.keyword = Keyword(keyword),
	};
}

Account make_account(const std::string &uid, const std::string &pw, const std::string &uname,
					 Privilege priv)
{
	return Account{
		.userid = UserId(uid),
		.password = Password(pw),
		.username = Username(uname),
		.privilege = priv,
	};
}
} // namespace

TEST_CASE("AccountProjection: create, modify, delete, and invariant checks")
{
	TempDir tmp("account");
	AccountProjection proj(tmp.prefix("store"));

	Account root = make_account("root", "sjtu", "root", Privilege::Owner);
	Account alice = make_account("alice", "pw1", "Alice", Privilege::Staff);
	Account alice_v2 = make_account("alice", "pw2", "Alice", Privilege::Staff);

	proj.apply(Event{.operator_id = UserId(""), .payload = Event::AccountCreate{.account = root}});
	proj.apply(
		Event{.operator_id = UserId("root"), .payload = Event::AccountCreate{.account = alice}});

	// Ignores unrelated book events
	proj.apply(Event{
		.operator_id = UserId("alice"),
		.payload = Event::BookCreate{.book_id = 0, .book = make_book("978-0-13-110362-7")},
	});

	auto it_root = proj.data.find(UserId("root"));
	REQUIRE(it_root != proj.data.end());
	CHECK((*it_root).v == root);

	// Modify password
	proj.apply(Event{
		.operator_id = UserId("root"),
		.payload = Event::AccountModify{.before = alice, .after = alice_v2},
	});
	CHECK(proj.data.at(UserId("alice")) == alice_v2);

	// Duplicate create / missing delete / userid change must throw std::logic_error
	CHECK_THROWS_AS(proj.apply(Event{.operator_id = UserId("root"),
									 .payload = Event::AccountCreate{.account = alice}}),
					std::logic_error);
	Account renamed = make_account("bob", "pw2", "Bob", Privilege::Staff);
	CHECK_THROWS_AS(
		proj.apply(Event{.operator_id = UserId("root"),
						 .payload = Event::AccountModify{.before = alice_v2, .after = renamed}}),
		std::logic_error);

	proj.apply(Event{.operator_id = UserId("root"),
					 .payload = Event::AccountDelete{.userid = UserId("alice")}});
	CHECK(proj.data.find(UserId("alice")) == proj.data.end());
	CHECK_THROWS_AS(proj.apply(Event{.operator_id = UserId("root"),
									 .payload = Event::AccountDelete{.userid = UserId("alice")}}),
					std::logic_error);

	proj.flush();
	proj.clear();
	CHECK(proj.data.find(UserId("root")) == proj.data.end());
}

TEST_CASE("BookBodyProjection: create, modify, stock updates, and invariant guards")
{
	TempDir tmp("bookbody");
	BookBodyProjection proj(tmp.prefix("store"));

	Book b0 = make_book("978-0-13-110362-7");
	Book b1 = make_book("978-0-13-110362-7", "C Programming", "K&R", "C|classic", Money{5500}, 0);

	// Non-zero initial stock is forbidden
	CHECK_THROWS_AS(
		proj.apply(
			Event{.operator_id = UserId("root"),
				  .payload = Event::BookCreate{.book_id = 10,
											   .book = make_book("bad", "", "", "", Money{0}, 1)}}),
		std::logic_error);

	proj.apply(Event{.operator_id = UserId("root"),
					 .payload = Event::BookCreate{.book_id = 10, .book = b0}});
	CHECK(proj.at(10) == b0);

	// Duplicate book_id rejected before appending dirty record
	CHECK_THROWS_AS(proj.apply(Event{.operator_id = UserId("root"),
									 .payload = Event::BookCreate{.book_id = 10, .book = b0}}),
					std::logic_error);
	CHECK(proj.data.size == 1);

	// Modify metadata
	proj.apply(Event{.operator_id = UserId("root"),
					 .payload = Event::BookModify{.book_id = 10, .before = b0, .after = b1}});
	CHECK(proj.at(10) == b1);

	// BookModify cannot alter stock or mismatch before
	Book b1_bad_stock = b1;
	b1_bad_stock.stock = 5;
	CHECK_THROWS_AS(
		proj.apply(Event{
			.operator_id = UserId("root"),
			.payload = Event::BookModify{.book_id = 10, .before = b1, .after = b1_bad_stock}}),
		std::logic_error);
	CHECK_THROWS_AS(
		proj.apply(Event{.operator_id = UserId("root"),
						 .payload = Event::BookModify{.book_id = 10, .before = b0, .after = b1}}),
		std::logic_error);

	// Import +10, Buy -3
	proj.apply(Event{
		.operator_id = UserId("root"),
		.payload = Event::BookStock{.book_id = 10, .delta_stock = 10, .amount = Money{20000}}});
	proj.apply(Event{
		.operator_id = UserId("cust"),
		.payload = Event::BookStock{.book_id = 10, .delta_stock = -3, .amount = Money{16500}}});
	CHECK(proj.at(10).stock == 7);

	// Over-buy (negative resulting stock) or zero delta must throw
	CHECK_THROWS_AS(
		proj.apply(Event{
			.operator_id = UserId("cust"),
			.payload = Event::BookStock{.book_id = 10, .delta_stock = -8, .amount = Money{0}}}),
		std::logic_error);
	CHECK_THROWS_AS(
		proj.apply(Event{
			.operator_id = UserId("cust"),
			.payload = Event::BookStock{.book_id = 10, .delta_stock = 0, .amount = Money{0}}}),
		std::logic_error);
	CHECK(proj.at(10).stock == 7);
}

TEST_CASE("IsbnIndexProjection: create, modify same/changed ISBN, and mismatch guards")
{
	TempDir tmp("isbn");
	IsbnIndexProjection proj(tmp.prefix("store"));

	Book b0 = make_book("ISBN-1");
	Book b0_renamed = make_book("ISBN-2", "Title");
	Book b0_meta_only = make_book("ISBN-2", "NewTitle");

	proj.apply(Event{.operator_id = UserId("root"),
					 .payload = Event::BookCreate{.book_id = 42, .book = b0}});
	CHECK(proj.index.at(ISBN("ISBN-1")) == 42);

	// Modify ISBN-1 -> ISBN-2
	proj.apply(
		Event{.operator_id = UserId("root"),
			  .payload = Event::BookModify{.book_id = 42, .before = b0, .after = b0_renamed}});
	CHECK(proj.index.find(ISBN("ISBN-1")) == proj.index.end());
	CHECK(proj.index.at(ISBN("ISBN-2")) == 42);

	// Modify metadata without changing ISBN
	proj.apply(Event{
		.operator_id = UserId("root"),
		.payload = Event::BookModify{.book_id = 42, .before = b0_renamed, .after = b0_meta_only}});
	CHECK(proj.index.at(ISBN("ISBN-2")) == 42);

	// Mismatching book_id on existing ISBN must throw
	CHECK_THROWS_AS(
		proj.apply(Event{
			.operator_id = UserId("root"),
			.payload = Event::BookModify{.book_id = 99, .before = b0_meta_only, .after = b0}}),
		std::logic_error);
}

TEST_CASE("NameIndexProjection & AuthorIndexProjection: skip empty, multi-value, and modify")
{
	TempDir tmp("field_index");
	NameIndexProjection names(tmp.prefix("store"));
	AuthorIndexProjection authors(tmp.prefix("store"));

	Book empty_book = make_book("ISBN-1");
	names.apply(Event{.operator_id = UserId("root"),
					  .payload = Event::BookCreate{.book_id = 1, .book = empty_book}});
	authors.apply(Event{.operator_id = UserId("root"),
						.payload = Event::BookCreate{.book_id = 1, .book = empty_book}});
	CHECK(lookup_multimap(names.index, BookName("")).empty());
	CHECK(lookup_multimap(authors.index, Author("")).empty());

	Book b1_v1 = make_book("ISBN-1", "Algorithms", "CLRS");
	Book b2_v1 = make_book("ISBN-2", "Algorithms", "Sedgewick");
	names.apply(
		Event{.operator_id = UserId("root"),
			  .payload = Event::BookModify{.book_id = 1, .before = empty_book, .after = b1_v1}});
	authors.apply(
		Event{.operator_id = UserId("root"),
			  .payload = Event::BookModify{.book_id = 1, .before = empty_book, .after = b1_v1}});

	names.apply(Event{.operator_id = UserId("root"),
					  .payload = Event::BookCreate{.book_id = 2, .book = b2_v1}});
	authors.apply(Event{.operator_id = UserId("root"),
						.payload = Event::BookCreate{.book_id = 2, .book = b2_v1}});

	CHECK(lookup_multimap(names.index, BookName("Algorithms")) == std::vector<ObjectID>{1, 2});
	CHECK(lookup_multimap(authors.index, Author("CLRS")) == std::vector<ObjectID>{1});
	CHECK(lookup_multimap(authors.index, Author("Sedgewick")) == std::vector<ObjectID>{2});

	// Modify book 1 name to something else
	Book b1_v2 = make_book("ISBN-1", "CLRS 4e", "CLRS");
	names.apply(Event{.operator_id = UserId("root"),
					  .payload = Event::BookModify{.book_id = 1, .before = b1_v1, .after = b1_v2}});
	CHECK(lookup_multimap(names.index, BookName("Algorithms")) == std::vector<ObjectID>{2});
	CHECK(lookup_multimap(names.index, BookName("CLRS 4e")) == std::vector<ObjectID>{1});
}

TEST_CASE("KeywordIndexProjection: split, modify, and empty-segment guard")
{
	TempDir tmp("keyword");
	KeywordIndexProjection kw(tmp.prefix("store"));

	Book b0 = make_book("ISBN-1");
	Book b1 = make_book("ISBN-1", "", "", "math|magic|quantum");
	Book b2 = make_book("ISBN-2", "", "", "magic|physics");
	Book b1_v2 = make_book("ISBN-1", "", "", "cs|magic");

	kw.apply(Event{.operator_id = UserId("root"),
				   .payload = Event::BookCreate{.book_id = 10, .book = b0}});
	kw.apply(Event{.operator_id = UserId("root"),
				   .payload = Event::BookModify{.book_id = 10, .before = b0, .after = b1}});
	kw.apply(Event{.operator_id = UserId("root"),
				   .payload = Event::BookCreate{.book_id = 20, .book = b2}});

	CHECK(lookup_multimap(kw.index, Keyword("math")) == std::vector<ObjectID>{10});
	CHECK(lookup_multimap(kw.index, Keyword("magic")) == std::vector<ObjectID>{10, 20});
	CHECK(lookup_multimap(kw.index, Keyword("quantum")) == std::vector<ObjectID>{10});
	CHECK(lookup_multimap(kw.index, Keyword("physics")) == std::vector<ObjectID>{20});

	kw.apply(Event{.operator_id = UserId("root"),
				   .payload = Event::BookModify{.book_id = 10, .before = b1, .after = b1_v2}});
	CHECK(lookup_multimap(kw.index, Keyword("math")).empty());
	CHECK(lookup_multimap(kw.index, Keyword("quantum")).empty());
	CHECK(lookup_multimap(kw.index, Keyword("cs")) == std::vector<ObjectID>{10});
	CHECK(lookup_multimap(kw.index, Keyword("magic")) == std::vector<ObjectID>{10, 20});

	// Empty keyword segment must throw before modifying index
	Book bad_kw = make_book("ISBN-1", "", "", "valid||broken");
	CHECK_THROWS_AS(
		kw.apply(
			Event{.operator_id = UserId("root"),
				  .payload = Event::BookModify{.book_id = 10, .before = b1_v2, .after = bad_kw}}),
		std::logic_error);
	CHECK(lookup_multimap(kw.index, Keyword("valid")).empty());
	CHECK(lookup_multimap(kw.index, Keyword("cs")) == std::vector<ObjectID>{10});
	CHECK(lookup_multimap(kw.index, Keyword("magic")) == std::vector<ObjectID>{10, 20});
}

TEST_CASE("FinanceProjection: sentinel, prefix sum ranges, zero-amount buy, and clear")
{
	TempDir tmp("finance");
	FinanceProjection fin(tmp.prefix("store"));

	CHECK(fin.count() == 0);
	auto empty_sum = fin.sum(0, 0);
	CHECK(empty_sum.income == Money{0});
	CHECK(empty_sum.expense == Money{0});

	// Import 100.00, Buy 25.50, Buy 0.00 (still counts as 1 transaction)
	fin.apply(Event{.operator_id = UserId("root"),
					.payload =
						Event::BookStock{.book_id = 0, .delta_stock = 10, .amount = Money{10000}}});
	fin.apply(
		Event{.operator_id = UserId("cust"),
			  .payload = Event::BookStock{.book_id = 0, .delta_stock = -2, .amount = Money{2550}}});
	fin.apply(
		Event{.operator_id = UserId("cust"),
			  .payload = Event::BookStock{.book_id = 0, .delta_stock = -1, .amount = Money{0}}});

	REQUIRE(fin.count() == 3);
	auto all = fin.sum(0, 3);
	CHECK(all.income == Money{2550});
	CHECK(all.expense == Money{10000});

	auto last2 = fin.sum(1, 3);
	CHECK(last2.income == Money{2550});
	CHECK(last2.expense == Money{0});

	auto last1 = fin.sum(2, 3);
	CHECK(last1.income == Money{0});
	CHECK(last1.expense == Money{0});

	CHECK_THROWS_AS((void)fin.sum(2, 1), std::logic_error);
	CHECK_THROWS_AS((void)fin.sum(0, 4), std::logic_error);
	CHECK_THROWS_AS(
		fin.apply(Event{
			.operator_id = UserId("cust"),
			.payload = Event::BookStock{.book_id = 0, .delta_stock = 0, .amount = Money{100}}}),
		std::logic_error);

	fin.clear();
	CHECK(fin.count() == 0);
	CHECK(fin.sum(0, 0).income == Money{0});
	CHECK(fin.sum(0, 0).expense == Money{0});
}

TEST_CASE("ProjectionManager: Sync-on-Borrow, independent offsets, and persistence across reopen")
{
	TempDir tmp("mgr_sync");
	const std::string pfx = tmp.prefix("db");
	const fs::path log_path = tmp.prefix("events.log");

	{
		EventLog log{log_path};
		ProjectionManager mgr{log, pfx};

		// Event 0: AccountCreate
		log.push_back(Event{
			.operator_id = UserId(""),
			.payload =
				Event::AccountCreate{
					.account = make_account("root", "sjtu", "root", Privilege::Owner),
				},
		});
		// Event 1: BookCreate (id = 1)
		Book b1_init = make_book("978-1");
		log.push_back(Event{
			.operator_id = UserId("root"),
			.payload = Event::BookCreate{.book_id = 1, .book = b1_init},
		});
		// Event 2: BookModify (id = 1)
		Book b1_edited =
			make_book("978-1", "Dune", "Frank Herbert", "scifi|classic", Money{4500}, 0);
		log.push_back(Event{
			.operator_id = UserId("root"),
			.payload = Event::BookModify{.book_id = 1, .before = b1_init, .after = b1_edited},
		});
		// Event 3: BookStock import +5 (cost 120.00)
		log.push_back(Event{
			.operator_id = UserId("root"),
			.payload = Event::BookStock{.book_id = 1, .delta_stock = 5, .amount = Money{12000}},
		});
		// Event 4: BookStock buy -2 (income 90.00)
		log.push_back(Event{
			.operator_id = UserId("cust"),
			.payload = Event::BookStock{.book_id = 1, .delta_stock = -2, .amount = Money{9000}},
		});

		// Borrow ONLY AccountProjection: only Account offset advances to 5
		auto &acc = mgr.get<AccountProjection>();
		CHECK(acc.data.find(UserId("root")) != acc.data.end());
		CHECK(mgr.meta.offset[to_int(ProjectionId::Account)] == 5);
		CHECK(mgr.meta.offset[to_int(ProjectionId::BookBody)] == 0);
		CHECK(mgr.meta.offset[to_int(ProjectionId::Finance)] == 0);
		CHECK(mgr.meta.offset[to_int(ProjectionId::KeywordIndex)] == 0);
	} // destructor flushes EventLog, projections, and Meta

	// Reopen and verify independent offsets persisted & lazy sync works on other projections
	{
		EventLog log{log_path};
		ProjectionManager mgr{log, pfx};

		CHECK(mgr.meta.offset[to_int(ProjectionId::Account)] == 5);
		CHECK(mgr.meta.offset[to_int(ProjectionId::BookBody)] == 0);
		CHECK(mgr.meta.offset[to_int(ProjectionId::Finance)] == 0);

		auto &body = mgr.get<BookBodyProjection>();
		CHECK(body.at(1).stock == 3);
		CHECK(body.at(1).name == BookName("Dune"));

		auto &fin = mgr.get<FinanceProjection>();
		CHECK(fin.count() == 2);
		auto total = fin.sum(0, 2);
		CHECK(total.income == Money{9000});
		CHECK(total.expense == Money{12000});

		auto &kw = mgr.get<KeywordIndexProjection>();
		CHECK(lookup_multimap(kw.index, Keyword("scifi")) == std::vector<ObjectID>{1});
		CHECK(lookup_multimap(kw.index, Keyword("classic")) == std::vector<ObjectID>{1});

		auto &isbn = mgr.get<IsbnIndexProjection>();
		CHECK(isbn.index.at(ISBN("978-1")) == 1);

		auto &names = mgr.get<NameIndexProjection>();
		CHECK(lookup_multimap(names.index, BookName("Dune")) == std::vector<ObjectID>{1});

		auto &authors = mgr.get<AuthorIndexProjection>();
		CHECK(lookup_multimap(authors.index, Author("Frank Herbert")) == std::vector<ObjectID>{1});
	}
}

TEST_CASE("ProjectionManager: version mismatch triggers clear & lazy rebuild, bad magic throws")
{
	TempDir tmp("mgr_version");
	const std::string pfx = tmp.prefix("db");
	const fs::path log_path = tmp.prefix("events.log");

	using SubsetManager = BasicProjectionManager<AccountProjection, FinanceProjection>;

	{
		EventLog log{log_path};
		SubsetManager mgr{log, pfx};
		log.push_back(Event{
			.operator_id = UserId(""),
			.payload =
				Event::AccountCreate{
					.account = make_account("root", "sjtu", "root", Privilege::Owner),
				},
		});
		log.push_back(Event{
			.operator_id = UserId("root"),
			.payload = Event::BookStock{.book_id = 0, .delta_stock = 4, .amount = Money{800}},
		});
		CHECK(mgr.get<AccountProjection>().data.find(UserId("root")) !=
			  mgr.get<AccountProjection>().data.end());
		CHECK(mgr.get<FinanceProjection>().count() == 1);
	}

	// Simulate schema version bump in meta file
	{
		reverSilly::MemoryRiver<Meta> meta_file(pfx + "-meta");
		REQUIRE(meta_file.size == 1);
		Meta m{};
		meta_file.read(m, 0);
		m.version = Meta::kVersion + 1;
		meta_file.let(0, m);
		meta_file.flush();
	}

	// Reopening must reset offsets to 0 and rebuild lazily
	{
		EventLog log{log_path};
		SubsetManager mgr{log, pfx};
		CHECK(mgr.meta.version == Meta::kVersion);
		CHECK(mgr.meta.offset[to_int(ProjectionId::Account)] == 0);
		CHECK(mgr.meta.offset[to_int(ProjectionId::Finance)] == 0);

		CHECK(mgr.get<AccountProjection>().data.find(UserId("root")) !=
			  mgr.get<AccountProjection>().data.end());
		CHECK(mgr.get<FinanceProjection>().count() == 1);
		CHECK(mgr.get<FinanceProjection>().sum(0, 1).expense == Money{800});
	}

	// Corrupt magic must throw std::logic_error instead of wiping data
	{
		reverSilly::MemoryRiver<Meta> meta_file(pfx + "-meta");
		Meta m{};
		meta_file.read(m, 0);
		m.magic ^= 1ULL;
		meta_file.let(0, m);
		meta_file.flush();
	}

	{
		EventLog log{log_path};
		CHECK_THROWS_AS((void)SubsetManager(log, pfx), std::logic_error);
	}
}