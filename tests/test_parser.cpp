#include "cli/parser.hpp"
#include "doctest.h"
#include "executor/Executor.hpp"
#include "schema/records.hpp"
#include "utility/error.hpp"
#include "utility/money.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace
{
using namespace reverSilly::Bookstore;
using namespace reverSilly::Bookstore::cli;
using Field = Executor::BookFilter::Field;
} // namespace

TEST_CASE("Parser: tokenize spaces, CRLF, and non-printable rejection")
{
	CHECK(tokenize("").empty());
	CHECK(tokenize("     ").empty());
	CHECK(tokenize("\r").empty());
	CHECK(tokenize("   \r").empty());

	auto t1 = tokenize("su root sjtu");
	REQUIRE(t1.size() == 3);
	CHECK(t1[0] == "su");
	CHECK(t1[1] == "root");
	CHECK(t1[2] == "sjtu");

	auto t2 = tokenize("   show   -name=\"C++\"   \r");
	REQUIRE(t2.size() == 2);
	CHECK(t2[0] == "show");
	CHECK(t2[1] == "-name=\"C++\"");

	// Boundary printable ASCII: '!' (0x21) and '~' (0x7E)
	auto t3 = tokenize("! ~");
	REQUIRE(t3.size() == 2);
	CHECK(t3[0] == "!");
	CHECK(t3[1] == "~");

	// Illegal whitespace / control / non-ASCII characters
	CHECK_THROWS_AS(tokenize("su\troot"), BusinessError);
	CHECK_THROWS_AS(tokenize("su\nroot"), BusinessError);
	CHECK_THROWS_AS(tokenize("su\vroot"), BusinessError);
	CHECK_THROWS_AS(tokenize("su root\r\r"), BusinessError);
	CHECK_THROWS_AS(tokenize("su\rroot"), BusinessError);
	CHECK_THROWS_AS(tokenize(std::string_view{"a\0b", 3}), BusinessError);
	CHECK_THROWS_AS(tokenize(std::string{"abc"} + static_cast<char>(0x7F)), BusinessError);
	CHECK_THROWS_AS(tokenize("su \xE4\xB9\xA6"), BusinessError);
}

TEST_CASE("Parser: parse_userid and parse_password")
{
	CHECK(parse_userid("root") == UserId("root"));
	CHECK(parse_userid("User_09_AZ") == UserId("User_09_AZ"));
	std::string max30(30, 'a');
	std::string over31(31, 'a');
	CHECK(parse_userid(max30) == UserId(max30));
	CHECK(parse_password(max30) == Password(max30));

	for(std::string_view bad : std::vector<std::string_view>{"", over31, "a-b", "a.b", "a b", "a@b",
															 "a\tb", "\xE4\xB9\xA6"})
	{
		CHECK_THROWS_AS(parse_userid(bad), BusinessError);
		CHECK_THROWS_AS(parse_password(bad), BusinessError);
	}
}

TEST_CASE("Parser: parse_username and parse_isbn")
{
	CHECK(parse_username("Alice!~\"|@#$") == Username("Alice!~\"|@#$"));
	std::string u30(30, 'x');
	std::string u31(31, 'x');
	CHECK(parse_username(u30) == Username(u30));
	CHECK_THROWS_AS(parse_username(""), BusinessError);
	CHECK_THROWS_AS(parse_username(u31), BusinessError);
	CHECK_THROWS_AS(parse_username("Alice Bob"), BusinessError);
	CHECK_THROWS_AS(parse_username("Alice\tBob"), BusinessError);
	CHECK_THROWS_AS(parse_username(std::string{"a"} + static_cast<char>(0x7F)), BusinessError);
	CHECK_THROWS_AS(parse_username("\xE4\xB9\xA6"), BusinessError);

	// Quotes and pipes are valid in ISBN
	CHECK(parse_isbn("\"978-0|13\"") == ISBN("\"978-0|13\""));
	std::string i20(20, '9');
	std::string i21(21, '9');
	CHECK(parse_isbn(i20) == ISBN(i20));
	CHECK_THROWS_AS(parse_isbn(""), BusinessError);
	CHECK_THROWS_AS(parse_isbn(i21), BusinessError);
	CHECK_THROWS_AS(parse_isbn("123 456"), BusinessError);
	CHECK_THROWS_AS(parse_isbn("123\t456"), BusinessError);
	CHECK_THROWS_AS(parse_isbn("\xE4\xB9\xA6"), BusinessError);
}

TEST_CASE("Parser: parse_privilege")
{
	CHECK(parse_privilege("1") == Privilege::Customer);
	CHECK(parse_privilege("3") == Privilege::Staff);
	CHECK(parse_privilege("7") == Privilege::Owner);

	for(std::string_view bad :
		std::vector<std::string_view>{"", "0", "2", "4", "5", "6", "8", "01", "+3", "7 ", "root"})
		CHECK_THROWS_AS(parse_privilege(bad), BusinessError);
}

TEST_CASE("Parser: parse_int boundaries and format")
{
	CHECK(parse_int("0") == 0);
	CHECK(parse_int("00") == 0);
	CHECK(parse_int("05") == 5);
	CHECK(parse_int("1") == 1);
	CHECK(parse_int("0000000001") == 1);
	CHECK(parse_int("2147483647") == 2147483647LL);

	for(std::string_view bad : std::vector<std::string_view>{
			"", "-1", "+1", "1.0", "1a", " 1", "1 ", "2147483648", "9999999999", "00000000001"})
		CHECK_THROWS_AS(parse_int(bad), BusinessError);
}

TEST_CASE("Parser: parse_money exact cents and boundaries")
{
	CHECK(parse_money("0") == Money{0});
	CHECK(parse_money("0.0") == Money{0});
	CHECK(parse_money("0.00") == Money{0});
	CHECK(parse_money("0.1") == Money{10});
	CHECK(parse_money("0.01") == Money{1});
	CHECK(parse_money("10") == Money{1000});
	CHECK(parse_money("10.5") == Money{1050});
	CHECK(parse_money("10.05") == Money{1005});
	CHECK(parse_money("10.50") == Money{1050});
	CHECK(parse_money("9999999999999") == Money{999999999999900LL});
	CHECK(parse_money("9999999999.99") == Money{999999999999LL});

	for(std::string_view bad :
		std::vector<std::string_view>{"", ".", ".5", "5.", "1.2.3", "10.123", "-1.00", "+1.00",
									  "1a.0", "10 0", "12345678901234", "12345678901.12"})
		CHECK_THROWS_AS(parse_money(bad), BusinessError);
}

TEST_CASE("Parser: parse_book_filter valid and invalid cases")
{
	auto f_isbn = parse_book_filter("-ISBN=978-0-13");
	CHECK(f_isbn.type == Field::Isbn);
	CHECK(f_isbn.value == "978-0-13");

	// Quotes inside ISBN are literal characters, not stripped
	auto f_qisbn = parse_book_filter("-ISBN=\"123\"");
	CHECK(f_qisbn.type == Field::Isbn);
	CHECK(f_qisbn.value == "\"123\"");

	auto f_name = parse_book_filter("-name=\"C++_Primer\"");
	CHECK(f_name.type == Field::Name);
	CHECK(f_name.value == "C++_Primer");

	auto f_author = parse_book_filter("-author=\"Lippman\"");
	CHECK(f_author.type == Field::Author);
	CHECK(f_author.value == "Lippman");

	auto f_kw = parse_book_filter("-keyword=\"cpp\"");
	CHECK(f_kw.type == Field::Keyword);
	CHECK(f_kw.value == "cpp");

	// Exact max lengths: ISBN 20, quoted fields 60
	std::string max_isbn = "-ISBN=" + std::string(20, '1');
	CHECK(parse_book_filter(max_isbn).value.size() == 20);
	std::string max_name = "-name=\"" + std::string(60, 'a') + "\"";
	CHECK(parse_book_filter(max_name).value.size() == 60);

	// Over max lengths
	CHECK_THROWS_AS(parse_book_filter("-ISBN=" + std::string(21, '1')), BusinessError);
	CHECK_THROWS_AS(parse_book_filter("-name=\"" + std::string(61, 'a') + "\""), BusinessError);
	CHECK_THROWS_AS(parse_book_filter("-author=\"" + std::string(61, 'a') + "\""), BusinessError);
	CHECK_THROWS_AS(parse_book_filter("-keyword=\"" + std::string(61, 'a') + "\""), BusinessError);

	// Unknown / wrong-case / disallowed flags
	for(std::string_view bad : std::vector<std::string_view>{
			"", "-isbn=123", "-price=10.00", "-foo=bar", "ISBN=123",
			// Empty values
			"-ISBN=", "-name=\"\"", "-author=\"\"", "-keyword=\"\"",
			// Missing or extra quotes
			"-name=abc", "-name=\"abc", "-name=abc\"", "-name=\"a\"b\"", "-author=abc",
			"-keyword=abc",
			// Spaces or control chars
			"-ISBN=12 34", "-name=\"a b\"", "-author=\"a\tb\"",
			// Multiple or empty-segment keywords forbidden in show
			"-keyword=\"a|b\"", "-keyword=\"|a\"", "-keyword=\"a|\"", "-keyword=\"|\""})
		CHECK_THROWS_AS(parse_book_filter(bad), BusinessError);
}

TEST_CASE("Parser: parse_book_patch valid combinations, keyword order, and rejection")
{
	// Full 5-field patch
	std::vector<std::string_view> all_args{"-price=49.5", "-keyword=\"zeta|alpha|beta\"",
										   "-author=\"Knuth\"", "-name=\"TAOCP\"",
										   "-ISBN=0-201-89683-4"};
	auto patch = parse_book_patch(all_args);
	CHECK_FALSE(patch.empty());
	CHECK(patch.price == Money{4950});
	CHECK(patch.isbn == ISBN("0-201-89683-4"));
	CHECK(patch.name == BookName("TAOCP"));
	CHECK(patch.author == Author("Knuth"));
	// Must preserve original input order, not sorted order
	CHECK(patch.keyword == Keyword("zeta|alpha|beta"));

	// Zero price is legal in modify
	std::vector<std::string_view> zero_price{"-price=0"};
	auto p_zero = parse_book_patch(zero_price);
	CHECK(p_zero.price == Money{0});
	CHECK_FALSE(p_zero.isbn.has_value());

	// Empty argument span
	std::vector<std::string_view> empty_args;
	CHECK_THROWS_AS(parse_book_patch(empty_args), BusinessError);

	// Duplicate flags
	for(std::vector<std::string_view> dup :
		std::vector<std::vector<std::string_view>>{{"-ISBN=1", "-ISBN=2"},
												   {"-name=\"a\"", "-name=\"b\""},
												   {"-author=\"a\"", "-author=\"b\""},
												   {"-keyword=\"a\"", "-keyword=\"b\""},
												   {"-price=1", "-price=2"}})
		CHECK_THROWS_AS(parse_book_patch(dup), BusinessError);

	// Unknown flag mixed with valid flag
	std::vector<std::string_view> unknown{"-price=10", "-unknown=1"};
	CHECK_THROWS_AS(parse_book_patch(unknown), BusinessError);

	// Keyword segment edge cases: empty segments and duplicates
	for(std::string_view bad_kw : std::vector<std::string_view>{
			"-keyword=\"\"", "-keyword=\"|\"", "-keyword=\"|a\"", "-keyword=\"a|\"",
			"-keyword=\"a||b\"", "-keyword=\"a|a\"", "-keyword=\"a|b|a\"", "-keyword=\"c|b|a|b\""})
	{
		std::vector<std::string_view> args{bad_kw};
		CHECK_THROWS_AS(parse_book_patch(args), BusinessError);
	}

	// Bad field values inside patch
	for(std::string_view bad_arg :
		std::vector<std::string_view>{"-ISBN=", "-ISBN=1 2", "-name=noquote", "-author=\"a\"b\"",
									  "-price=", "-price=1.234", "-price=-5"})
	{
		std::vector<std::string_view> args{bad_arg};
		CHECK_THROWS_AS(parse_book_patch(args), BusinessError);
	}
}