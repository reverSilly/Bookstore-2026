#include "doctest.h"
#include "storage/FileHashMap.hpp"
#include "storage/FileHashMultiMap.hpp"
#include "storage/MemoryRiver.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <random>
#include <set>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace
{
namespace fs = std::filesystem;
using reverSilly::FileHashMap;
using reverSilly::FileHashMultiMap;
using reverSilly::MemoryRiver;

struct TempDir
{
	fs::path dir;

	explicit TempDir(const std::string &tag)
	{
		static std::uint64_t counter = 0;
		dir =
			fs::temp_directory_path() / ("bookstore_test_" + tag + "_" + std::to_string(++counter));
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

struct SampleRecord
{
	std::int64_t id{};
	std::int32_t count{};
	std::array<char, 20> label{};

	friend bool operator==(SampleRecord const &, SampleRecord const &) = default;
};

struct FixedKey
{
	std::array<char, 64> raw{};

	static FixedKey from(std::string_view sv)
	{
		FixedKey k{};
		std::size_t n = std::min(sv.size(), k.raw.size() - 1);
		std::memcpy(k.raw.data(), sv.data(), n);
		return k;
	}

	friend bool operator==(FixedKey const &, FixedKey const &) = default;
};

struct ConstantHash
{
	template <typename K> constexpr std::size_t operator()(K const &) const noexcept
	{
		return 0;
	}
};

template <typename Map, typename K> std::vector<int> collect_key(Map &m, K const &k)
{
	std::vector<int> out;
	auto k_idx = m.template get<false>(k);
	for(auto it = m.find(k_idx); it && it.k.k == k; ++it)
		out.push_back(*it);
	return out;
}

template <typename Map>
std::vector<std::pair<decltype(std::declval<typename Map::Key>().k),
					  decltype(*std::declval<typename Map::Iterator>())>>
collect_all(Map &m)
{
	using K = decltype(std::declval<typename Map::Key>().k);
	using V = decltype(*std::declval<typename Map::Iterator>());
	std::vector<std::pair<K, V>> out;
	for(auto it = m.begin(); it != m.end(); ++it)
	{
		CHECK(static_cast<bool>(it));
		out.emplace_back(it.k.k, *it);
	}
	return out;
}
} // namespace

// ============================================================================
// MemoryRiver tests
// ============================================================================

TEST_CASE("MemoryRiver: push_back, read, operator[], let, and persistence across reopen")
{
	TempDir tmp("river_basic");
	const auto file = tmp.path("ints.bin");

	{
		MemoryRiver<int> river(file);
		CHECK(river.size == 0);
		CHECK(river.push_back(10) == 0);
		CHECK(river.push_back(20) == 1);
		CHECK(river.push_back(30) == 2);
		CHECK(river.size == 3);

		CHECK(river[0] == 10);
		CHECK(river[1] == 20);
		CHECK(river[2] == 30);

		river.let(1, 200);
		int v = 0;
		river.read(v, 1);
		CHECK(v == 200);
		river.flush();
	}

	// Reopen and verify persistence
	{
		MemoryRiver<int> river(file);
		CHECK(river.size == 3);
		CHECK(river[0] == 10);
		CHECK(river[1] == 200);
		CHECK(river[2] == 30);
	}
}

TEST_CASE("MemoryRiver: append across multiple 4KB batches")
{
	TempDir tmp("river_append");
	const auto file = tmp.path("batch.bin");

	{
		MemoryRiver<std::uint32_t> river(file);
		river.append(0, 42u);
		CHECK(river.size == 0);

		constexpr std::size_t N = 5000; // > 4096 / sizeof(uint32_t)
		constexpr std::uint32_t sentinel = ~std::uint32_t{0};
		river.append(N, sentinel);
		CHECK(river.size == N);
		CHECK(river[0] == sentinel);
		CHECK(river[1024] == sentinel);
		CHECK(river[N - 1] == sentinel);
	}

	{
		MemoryRiver<std::uint32_t> river(file);
		CHECK(river.size == 5000);
		CHECK(river[0] == ~std::uint32_t{0});
		CHECK(river[4999] == ~std::uint32_t{0});
	}
}

TEST_CASE("MemoryRiver: resize grow, shrink, and truncate-to-zero")
{
	TempDir tmp("river_resize");
	const auto file = tmp.path("resize.bin");

	MemoryRiver<int> river(file);
	river.push_back(11);
	river.push_back(22);
	river.push_back(33);

	// Grow: existing data must NOT be wiped, new slots zero-filled
	river.resize(8);
	CHECK(river.size == 8);
	CHECK(river[0] == 11);
	CHECK(river[1] == 22);
	CHECK(river[2] == 33);
	for(std::size_t i = 3; i < 8; ++i)
		CHECK(river[i] == 0);

	river.let(7, 77);
	CHECK(river[7] == 77);

	// Shrink
	river.resize(2);
	CHECK(river.size == 2);
	CHECK(river[0] == 11);
	CHECK(river[1] == 22);
	CHECK_THROWS_AS(river[2], std::out_of_range);

	// Truncate to 0 and reuse
	river.resize(0);
	CHECK(river.size == 0);
	CHECK(river.push_back(99) == 0);
	CHECK(river.size == 1);
	CHECK(river[0] == 99);
}

TEST_CASE("MemoryRiver: out-of-range and misaligned file errors")
{
	TempDir tmp("river_err");
	const auto file = tmp.path("err.bin");

	{
		MemoryRiver<std::int64_t> river(file);
		std::int64_t dst = 0;
		CHECK_THROWS_AS(river[0], std::out_of_range);
		CHECK_THROWS_AS(river.read(dst, 0), std::out_of_range);
		CHECK_THROWS_AS(river.let(0, 123), std::out_of_range);
	}

	// Create a file whose byte size is not a multiple of sizeof(int64_t)
	const auto bad_file = tmp.path("misaligned.bin");
	{
		std::ofstream ofs(bad_file, std::ios::binary);
		const char bytes[5] = {1, 2, 3, 4, 5};
		ofs.write(bytes, sizeof(bytes));
	}
	CHECK_THROWS_AS((void)MemoryRiver<std::int64_t>{bad_file}, std::invalid_argument);
}

TEST_CASE("MemoryRiver: POD struct round-trip")
{
	TempDir tmp("river_pod");
	const auto file = tmp.path("records.bin");

	SampleRecord r0{.id = 1001, .count = 5, .label = {"alpha"}};
	SampleRecord r1{.id = 2002, .count = 9, .label = {"beta"}};

	{
		MemoryRiver<SampleRecord> river(file);
		CHECK(river.push_back(r0) == 0);
		CHECK(river.push_back(r1) == 1);
	}
	{
		MemoryRiver<SampleRecord> river(file);
		CHECK(river.size == 2);
		CHECK(river[0] == r0);
		CHECK(river[1] == r1);
	}
}

// ============================================================================
// FileHashMultiMap tests
// ============================================================================

TEST_CASE("FileHashMultiMap: empty map, npos lookup, and key without values")
{
	TempDir tmp("fhm_empty");
	using Map = FileHashMultiMap<int, int, 17>;
	Map m((tmp.dir / "idx_").string());

	CHECK(m.get<false>(42) == Map::npos);
	CHECK(m.find(Map::npos) == m.end());
	CHECK_FALSE(static_cast<bool>(m.find(Map::npos)));
	CHECK(m.begin() == m.end());
	CHECK_FALSE(static_cast<bool>(m.begin()));
	CHECK_FALSE(m.erase(42));

	// Key allocated via get<true> with no inserted values yet (val_idx == npos)
	auto idx = m.get<true>(42);
	CHECK(idx != Map::npos);
	CHECK(m.find(idx) == m.end());
	CHECK(m.begin() == m.end());
}

TEST_CASE("FileHashMultiMap: single key insert, dedup, sorted order, and erase")
{
	TempDir tmp("fhm_single");
	using Map = FileHashMultiMap<int, int, 17>;
	Map m((tmp.dir / "idx_").string());

	auto k_idx = m.get<true>(7);
	CHECK(m.insert(k_idx, 30));
	CHECK(m.insert(k_idx, 10));
	CHECK(m.insert(k_idx, 20));
	CHECK_FALSE(m.insert(k_idx, 10)); // duplicate

	CHECK(collect_key(m, 7) == std::vector<int>{10, 20, 30});

	CHECK_FALSE(m.erase(k_idx, 999));
	CHECK(m.erase(k_idx, 20));
	CHECK(collect_key(m, 7) == std::vector<int>{10, 30});

	CHECK(m.erase(k_idx, 10));
	CHECK(m.erase(k_idx, 30));
	// Last element erased -> key unlinked from bucket
	CHECK(m.get<false>(7) == Map::npos);
	CHECK(m.begin() == m.end());
}

TEST_CASE("FileHashMultiMap: block splits, multi-block erase, and head/mid block unlink")
{
	TempDir tmp("fhm_split");
	using Map = FileHashMultiMap<int, std::int64_t, 17>;
	Map m((tmp.dir / "idx_").string());

	// For int64_t, Block::cap == (4096 - 8) / 8 == 511.
	// Inserting 1300 values forces at least 3 blocks.
	constexpr int N = 1300;
	std::vector<std::int64_t> vals(N);
	for(int i = 0; i < N; ++i)
		vals[i] = static_cast<std::int64_t>(i) * 3;
	std::mt19937 rng(12345);
	std::shuffle(vals.begin(), vals.end(), rng);

	auto k_idx = m.get<true>(1);
	for(auto v : vals)
		CHECK(m.insert(k_idx, v));
	// Duplicate check across multi-block chain
	CHECK_FALSE(m.insert(k_idx, vals[0]));
	CHECK_FALSE(m.insert(k_idx, vals[N / 2]));
	CHECK_FALSE(m.insert(k_idx, vals[N - 1]));

	auto collect64 = [&]()
	{
		std::vector<std::int64_t> out;
		for(auto it = m.find(m.get<false>(1)); it && it.k.k == 1; ++it)
			out.push_back(*it);
		return out;
	};

	auto got = collect64();
	REQUIRE(got.size() == N);
	CHECK(std::is_sorted(got.begin(), got.end()));
	CHECK(got.front() == 0);
	CHECK(got.back() == static_cast<std::int64_t>(N - 1) * 3);

	// Erase entire first block region (tests pv == npos && b.next != npos)
	for(int i = 0; i < 400; ++i)
		CHECK(m.erase(k_idx, static_cast<std::int64_t>(i) * 3));
	// Erase a middle chunk (tests unlinking an interior block, pv != npos)
	for(int i = 550; i < 950; ++i)
		CHECK(m.erase(k_idx, static_cast<std::int64_t>(i) * 3));

	got = collect64();
	std::vector<std::int64_t> expected;
	for(int i = 400; i < 550; ++i)
		expected.push_back(static_cast<std::int64_t>(i) * 3);
	for(int i = 950; i < N; ++i)
		expected.push_back(static_cast<std::int64_t>(i) * 3);
	CHECK(got == expected);

	// Erase all remaining values
	for(auto v : expected)
		CHECK(m.erase(k_idx, v));
	CHECK(m.get<false>(1) == Map::npos);
	CHECK(m.begin() == m.end());
}

TEST_CASE("FileHashMultiMap: hash collisions, full-table iteration, and Iterator equality")
{
	TempDir tmp("fhm_collision");
	// Tiny bucket count forces multi-key chains in every bucket
	using Map = FileHashMultiMap<int, int, 5>;
	Map m((tmp.dir / "idx_").string());

	std::set<std::pair<int, int>> expected;
	for(int k = 0; k < 25; ++k)
	{
		auto idx = m.get<true>(k);
		// Leave every 5th key empty (val_idx == npos) to test empty-key skipping
		if(k % 5 == 0)
			continue;
		for(int v = 0; v < 4; ++v)
		{
			int val = k * 10 + (3 - v);
			CHECK(m.insert(idx, val));
			expected.emplace(k, val);
		}
	}

	// Verify per-key lookup
	for(int k = 0; k < 25; ++k)
	{
		if(k % 5 == 0)
			CHECK(collect_key(m, k).empty());
		else
			CHECK(collect_key(m, k) ==
				  std::vector<int>{k * 10, k * 10 + 1, k * 10 + 2, k * 10 + 3});
	}

	// Verify full-table traversal visits every (key, value) exactly once
	auto all = collect_all(m);
	CHECK(all.size() == expected.size());
	std::set<std::pair<int, int>> all_set(all.begin(), all.end());
	CHECK(all_set == expected);

	// Verify Iterator equality semantics
	auto it1 = m.find(m.get<false>(1));
	auto it2 = m.find(m.get<false>(1));
	CHECK(it1 == it2);
	++it2;
	CHECK(it1 != it2);
	CHECK(m.end() == m.end());

	// Erase several keys (covering head, middle, and tail of colliding bucket chains)
	for(int k : {1, 6, 11, 16, 21, 24})
	{
		CHECK(m.erase(k));
		for(int v = 0; v < 4; ++v)
			expected.erase({k, k * 10 + v});
	}
	CHECK_FALSE(m.erase(1));

	auto after = collect_all(m);
	CHECK(after.size() == expected.size());
	CHECK(std::set<std::pair<int, int>>(after.begin(), after.end()) == expected);
}

TEST_CASE("FileHashMultiMap: FixedKey persistence across reopen and clear()")
{
	TempDir tmp("fhm_persist");
	const std::string prefix = (tmp.dir / "author_").string();
	using Map = FileHashMultiMap<FixedKey, std::int64_t, 65537>;

	const FixedKey k1 = FixedKey::from("Knuth");
	const FixedKey k2 = FixedKey::from("Dijkstra");

	{
		Map m(prefix);
		auto i1 = m.get<true>(k1);
		auto i2 = m.get<true>(k2);
		CHECK(m.insert(i1, 100));
		CHECK(m.insert(i1, 50));
		CHECK(m.insert(i2, 7));
	}

	// Reopen: data must survive restart
	{
		Map m(prefix);
		std::vector<std::int64_t> v1;
		for(auto it = m.find(m.get<false>(k1)); it && it.k.k == k1; ++it)
			v1.push_back(*it);
		CHECK(v1 == std::vector<std::int64_t>{50, 100});

		std::vector<std::int64_t> v2;
		for(auto it = m.find(m.get<false>(k2)); it && it.k.k == k2; ++it)
			v2.push_back(*it);
		CHECK(v2 == std::vector<std::int64_t>{7});

		// clear() resets map cleanly
		m.clear();
		CHECK(m.get<false>(k1) == Map::npos);
		CHECK(m.begin() == m.end());

		auto i1 = m.get<true>(k1);
		CHECK(m.insert(i1, 999));
	}

	// Reopen after clear + reinsert
	{
		Map m(prefix);
		std::vector<std::int64_t> v1;
		for(auto it = m.find(m.get<false>(k1)); it && it.k.k == k1; ++it)
			v1.push_back(*it);
		CHECK(v1 == std::vector<std::int64_t>{999});
		CHECK(m.get<false>(k2) == Map::npos);
	}
}

TEST_CASE("FileHashMultiMap: randomized differential test against std::map<int, std::set<int>>")
{
	TempDir tmp("fhm_fuzz");
	using Map = FileHashMultiMap<int, int, 17>;
	Map m((tmp.dir / "fuzz_").string());

	std::map<int, std::set<int>> ref;
	std::mt19937 rng(20261213);
	std::uniform_int_distribution<int> key_dist(0, 39);
	std::uniform_int_distribution<int> val_dist(0, 199);
	std::uniform_int_distribution<int> op_dist(0, 99);

	for(int step = 0; step < 2000; ++step)
	{
		int op = op_dist(rng);
		int k = key_dist(rng);
		int v = val_dist(rng);

		if(op < 55)
		{
			// insert
			auto idx = m.get<true>(k);
			bool got = m.insert(idx, v);
			bool exp = ref[k].insert(v).second;
			CHECK(got == exp);
		}
		else if(op < 85)
		{
			// erase (k, v)
			auto idx = m.get<false>(k);
			bool got = (idx != Map::npos) ? m.erase(idx, v) : false;
			bool exp = false;
			if(auto it = ref.find(k); it != ref.end())
			{
				exp = (it->second.erase(v) > 0);
				if(it->second.empty())
					ref.erase(it);
			}
			CHECK(got == exp);
		}
		else if(op < 92)
		{
			// erase whole key
			bool got = m.erase(k);
			bool exp = (ref.erase(k) > 0);
			CHECK(got == exp);
		}
		else
		{
			// verify single key
			auto got = collect_key(m, k);
			std::vector<int> exp;
			if(auto it = ref.find(k); it != ref.end())
				exp.assign(it->second.begin(), it->second.end());
			CHECK(got == exp);
		}

		if(step % 250 == 249)
		{
			std::set<std::pair<int, int>> exp_all;
			for(auto const &[rk, rset] : ref)
				for(int rv : rset)
					exp_all.emplace(rk, rv);
			auto got_all = collect_all(m);
			CHECK(got_all.size() == exp_all.size());
			CHECK(std::set<std::pair<int, int>>(got_all.begin(), got_all.end()) == exp_all);
		}
	}
}

// ============================================================================
// FileHashMap tests
// ============================================================================

TEST_CASE("FileHashMap: insert, find, at, assign, insert_or_assign, erase, and clear")
{
	TempDir tmp("flat_basic");
	using Map = FileHashMap<int, int, 17>;
	Map m(tmp.path("flat.bin"));

	CHECK(m.begin() == m.end());
	CHECK(m.find(1) == m.end());
	CHECK_THROWS_AS(m.at(1), std::out_of_range);
	CHECK_FALSE(m.assign(1, 10));
	CHECK_FALSE(m.erase(m.end()));

	auto [ok1, it1] = m.insert(1, 100);
	CHECK(ok1);
	CHECK((*it1).k == 1);
	CHECK((*it1).v == 100);
	CHECK(m.at(1) == 100);

	// insert on existing key does NOT overwrite
	auto [ok_dup, it_dup] = m.insert(1, 999);
	CHECK_FALSE(ok_dup);
	CHECK((*it_dup).v == 100);
	CHECK(m.at(1) == 100);

	// assign updates existing key
	CHECK(m.assign(1, 200));
	CHECK(m.at(1) == 200);

	// insert_or_assign updates existing (returns false) and inserts new (returns true)
	auto [ins_existing, it_upd] = m.insert_or_assign(1, 300);
	CHECK_FALSE(ins_existing);
	CHECK((*it_upd).v == 300);
	CHECK(m.at(1) == 300);

	auto [ins_new, it_new] = m.insert_or_assign(2, 400);
	CHECK(ins_new);
	CHECK((*it_new).k == 2);
	CHECK((*it_new).v == 400);

	// erase via iterator
	CHECK(m.erase(m.find(1)));
	CHECK(m.find(1) == m.end());
	CHECK_THROWS_AS(m.at(1), std::out_of_range);
	CHECK(m.at(2) == 400);

	// clear resets entire table
	m.clear();
	CHECK(m.begin() == m.end());
	CHECK(m.find(2) == m.end());
}

TEST_CASE("FileHashMap: tombstone probe chain, duplicate-after-tombstone, and slot reuse")
{
	TempDir tmp("flat_tombstone");
	// ConstantHash forces every key to start probing at slot 0
	using Map = FileHashMap<int, int, 5, ConstantHash>;
	Map m(tmp.path("tomb.bin"));

	REQUIRE(m.insert(10, 100).first); // slot 0
	REQUIRE(m.insert(20, 200).first); // slot 1
	REQUIRE(m.insert(30, 300).first); // slot 2

	// Delete head of probe chain (slot 0 -> Tombstone)
	REQUIRE(m.erase(m.find(10)));
	CHECK(m.find(10) == m.end());
	// Keys behind the tombstone must still be reachable
	CHECK(m.at(20) == 200);
	CHECK(m.at(30) == 300);

	// Regression: inserting an existing key sitting behind a tombstone must NOT duplicate it
	CHECK_FALSE(m.insert(30, 999).first);
	CHECK(m.at(30) == 300);

	// insert_or_assign on key behind tombstone must update in place without duplicating
	CHECK_FALSE(m.insert_or_assign(30, 333).first);
	CHECK(m.at(30) == 333);

	std::map<int, int> live;
	for(auto it = m.begin(); it != m.end(); ++it)
		live[(*it).k] = (*it).v;
	const std::map<int, int> expected_live{{20, 200}, {30, 333}};
	CHECK(live == expected_live);

	// Inserting a brand-new key reuses the first tombstone (slot 0)
	auto [ok40, it40] = m.insert(40, 400);
	CHECK(ok40);
	CHECK(it40.i == 0);
	CHECK(m.at(40) == 400);
}

TEST_CASE("FileHashMap: full table overflow and all-tombstone termination")
{
	TempDir tmp("flat_full");
	using Map = FileHashMap<int, int, 5, ConstantHash>;
	Map m(tmp.path("full.bin"));

	for(int i = 0; i < 5; ++i)
		CHECK(m.insert(i, i * 10).first);

	// Table is full: lookup of missing key terminates cleanly; insert throws overflow_error
	CHECK(m.find(999) == m.end());
	CHECK_THROWS_AS(m.insert(999, 1), std::overflow_error);
	CHECK_THROWS_AS(m.insert_or_assign(999, 1), std::overflow_error);
	// Updating an existing key still works when full
	CHECK(m.assign(2, 222));
	CHECK(m.at(2) == 222);

	// Erase all 5 entries -> table is 100% Tombstones, 0 Empty slots
	for(int i = 0; i < 5; ++i)
		CHECK(m.erase(m.find(i)));
	CHECK(m.begin() == m.end());
	CHECK(m.find(999) == m.end()); // must not infinite-loop

	// Inserting into an all-tombstone table must succeed by reusing a tombstone
	CHECK(m.insert(77, 777).first);
	CHECK(m.at(77) == 777);
}

TEST_CASE("FileHashMap: persistence across reopen and incompatible Nbucket detection")
{
	TempDir tmp("flat_persist");
	const auto file = tmp.path("persist.bin");

	{
		FileHashMap<FixedKey, std::int64_t, 31> m(file);
		CHECK(m.insert(FixedKey::from("root"), 7).first);
		CHECK(m.insert(FixedKey::from("alice"), 3).first);
		CHECK(m.insert(FixedKey::from("bob"), 1).first);
		CHECK(m.erase(m.find(FixedKey::from("alice"))));
		m.flush();
	}

	{
		FileHashMap<FixedKey, std::int64_t, 31> m(file);
		CHECK(m.at(FixedKey::from("root")) == 7);
		CHECK(m.at(FixedKey::from("bob")) == 1);
		CHECK(m.find(FixedKey::from("alice")) == m.end());

		int count = 0;
		for(auto it = m.begin(); it != m.end(); ++it)
			++count;
		CHECK(count == 2);
	}

	// Opening the same file with a different Nbucket must throw invalid_argument
	using WrongMap = FileHashMap<FixedKey, std::int64_t, 17>;
	CHECK_THROWS_AS((void)WrongMap{file}, std::invalid_argument);
}

TEST_CASE("FileHashMap: randomized differential test against std::unordered_map<int, int>")
{
	TempDir tmp("flat_fuzz");
	using Map = FileHashMap<int, int, 127>;
	Map m(tmp.path("fuzz.bin"));

	std::unordered_map<int, int> ref;
	std::mt19937 rng(20261214);
	std::uniform_int_distribution<int> key_dist(0, 79); // <= 80 / 127 (~0.63 load)
	std::uniform_int_distribution<int> val_dist(-10000, 10000);
	std::uniform_int_distribution<int> op_dist(0, 99);

	for(int step = 0; step < 2000; ++step)
	{
		int op = op_dist(rng);
		int k = key_dist(rng);
		int v = val_dist(rng);

		if(op < 30)
		{
			auto [got_ok, got_it] = m.insert(k, v);
			auto [exp_it, exp_ok] = ref.emplace(k, v);
			CHECK(got_ok == exp_ok);
			CHECK((*got_it).v == exp_it->second);
		}
		else if(op < 55)
		{
			auto [got_ok, got_it] = m.insert_or_assign(k, v);
			auto [exp_it, exp_ok] = ref.insert_or_assign(k, v);
			CHECK(got_ok == exp_ok);
			CHECK((*got_it).v == exp_it->second);
		}
		else if(op < 70)
		{
			bool got = m.assign(k, v);
			bool exp = false;
			if(auto it = ref.find(k); it != ref.end())
			{
				it->second = v;
				exp = true;
			}
			CHECK(got == exp);
		}
		else if(op < 90)
		{
			auto it = m.find(k);
			bool got = (it != m.end()) ? m.erase(it) : false;
			bool exp = (ref.erase(k) > 0);
			CHECK(got == exp);
		}
		else
		{
			auto it = m.find(k);
			auto rit = ref.find(k);
			if(rit == ref.end())
			{
				CHECK(it == m.end());
				CHECK_THROWS_AS(m.at(k), std::out_of_range);
			}
			else
			{
				REQUIRE(it != m.end());
				CHECK((*it).v == rit->second);
				CHECK(m.at(k) == rit->second);
			}
		}

		if(step % 250 == 249)
		{
			std::unordered_map<int, int> got_all;
			for(auto it = m.begin(); it != m.end(); ++it)
			{
				auto [_, inserted] = got_all.emplace((*it).k, (*it).v);
				CHECK(inserted); // no duplicate keys in table
			}
			CHECK(got_all == ref);
		}
	}
}