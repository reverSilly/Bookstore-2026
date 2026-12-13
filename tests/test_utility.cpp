#include "doctest.h"
#include "utility/FixedString.hpp"
#include "utility/hash.hpp"

#include <cstdint>
#include <stdexcept>
#include <string>
#include <type_traits>

namespace
{
using reverSilly::FixedString;
using reverSilly::Fnv1aHash;
} // namespace

TEST_CASE("FixedString: layout traits, default construction, and zero-padding")
{
	using ISBN = FixedString<20>;
	static_assert(std::is_trivially_copyable_v<ISBN>);
	static_assert(std::has_unique_object_representations_v<ISBN>);
	static_assert(sizeof(ISBN) == 21);

	ISBN empty;
	CHECK(empty.str().empty());
	for(char c : empty.data)
		CHECK(c == '\0');

	ISBN from_empty("");
	CHECK(empty == from_empty);
	CHECK(Fnv1aHash{}(empty) == Fnv1aHash{}(from_empty));
}

TEST_CASE("FixedString: exact max length, overflow check, and comparison")
{
	using ISBN = FixedString<20>;

	const std::string max20(20, '9');
	ISBN full(max20);
	CHECK(full.str() == max20);
	CHECK(full.data[20] == '\0');

	const std::string over21(21, '9');
	CHECK_THROWS_AS((void)ISBN{over21}, std::out_of_range);

	ISBN a("978-0-13-110362-7");
	ISBN b("978-0-201-63361-0");
	ISBN c("978-0-13-110362-7");
	CHECK(a == c);
	CHECK(a != b);
	CHECK(a < b);
	CHECK(b > a);

	FixedString<10> s1("abc");
	FixedString<10> s2("abcd");
	CHECK(s1 < s2);
}

TEST_CASE("Fnv1aHash: deterministic and distinguishes distinct keys")
{
	Fnv1aHash hasher;

	CHECK(hasher(std::int64_t{0}) == hasher(std::int64_t{0}));
	CHECK(hasher(std::int64_t{1}) != hasher(std::int64_t{2}));

	FixedString<30> u1("root");
	FixedString<30> u2("root");
	FixedString<30> u3("Root");
	CHECK(hasher(u1) == hasher(u2));
	CHECK(hasher(u1) != hasher(u3));
}