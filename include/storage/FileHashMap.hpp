#pragma once
#include <cstddef>
#include <cstdint>
#include <format>
#include <stdexcept>
#include <storage/MemoryRiver.hpp>
#include <utility/hash.hpp>
#include <utility>

namespace reverSilly
{

template <typename K, typename V, std::size_t Nbucket = 262147, typename Hash = Fnv1aHash>
	requires std::is_trivially_copyable_v<K> && std::is_trivially_copyable_v<V>
struct FileHashMap
{
	constexpr static std::size_t npos = ~std::size_t{};
	struct Slot
	{
		K k;
		V v;
		enum class State : std::uint8_t
		{
			Empty = 0,
			Live,
			Tombstone
		} state;
	};

	struct const_iterator
	{
		Slot slot;
		std::size_t i;
		FileHashMap *parent;
		const_iterator &operator++()
		{
			++i;
			for(; i < Nbucket && (slot = parent->table[i], slot.state != Slot::State::Live); ++i)
				;
			return *this;
		}
		Slot const &operator*() const
		{
			return slot;
		}
		friend bool operator==(const_iterator const &a, const_iterator const &b)
		{
			return a.parent == b.parent && a.i == b.i;
		}
	};
	const_iterator iterator(std::size_t i)
	{
		return const_iterator{table[i], i, this};
	}
	const_iterator begin()
	{
		const_iterator res{.i = npos, .parent = this};
		return ++res;
	}
	const_iterator end()
	{
		return const_iterator{.i = Nbucket, .parent = this};
	}

	Hash hasher;
	MemoryRiver<Slot> table;
	FileHashMap(const std::filesystem::path &path) : table(path)
	{
		if(table.size == 0)
			table.resize(Nbucket);
		if(table.size != Nbucket)
			throw std::invalid_argument{
				std::format("incompatible file size for FileHashMap: expected {}, got {}", Nbucket,
							table.size)};
	}

	struct ProbeResult
	{
		Slot slot;
		std::size_t slot_i, last_tombstone_i;
	};
	ProbeResult probe(K const &k)
	{
		std::size_t tombstone = npos;
		for(std::size_t i = hash(k), cnt = 0; cnt < Nbucket; ++cnt, (++i) %= Nbucket)
		{
			if(auto cur = table[i]; cur.state == Slot::State::Live)
			{
				if(cur.k == k)
					return {.slot = cur, .slot_i = i, .last_tombstone_i = tombstone};
			}
			else if(cur.state == Slot::State::Empty)
				return {{}, npos, tombstone != npos ? tombstone : i};
			else if(cur.state == Slot::State::Tombstone && tombstone == npos)
				tombstone = i;
		}
		return {.slot_i = npos, .last_tombstone_i = tombstone};
	}

	V at(K const &k)
	{
		auto [slot, i, _] = probe(k);
		if(i != npos)
			return slot.v;
		throw std::out_of_range{""};
	}
	bool erase(const_iterator it)
	{
		if(it.i >= Nbucket)
			return false;
		it.slot.state = Slot::State::Tombstone;
		table.let(it.i, it.slot);
		return true;
	}

	auto insert(K const &k, V const &v)
	{
		return insert_impl<false, true>(k, v);
	}
	auto insert_or_assign(K const &k, V const &v)
	{
		return insert_impl<true, true>(k, v);
	}
	bool assign(K const &k, V const &v)
	{
		return insert_impl<true, false>(k, v).second != end();
	}
	const_iterator find(K const &k)
	{
		return insert_impl<false, false>(k, {}).second;
	}

	void clear()
	{
		table.resize(0);
		table.resize(Nbucket);
	}

	void flush()
	{
		table.flush();
	}

	std::size_t hash(K const &k) const
	{
		return hasher(k) % Nbucket;
	}

	template <bool assign, bool insert>
	std::pair<bool, const_iterator> insert_impl(K const &k, V const &v)
	{
		auto [slot, i, tombstone] = probe(k);
		if(i != npos)
		{
			if constexpr(assign)
			{
				slot.v = v;
				table.let(i, slot);
			}
			return {false, const_iterator{slot, i, this}};
		}
		if constexpr(!insert)
			return {false, end()};

		slot.k = k;
		slot.v = v;
		slot.state = Slot::State::Live;
		if(tombstone != npos)
			table.let(tombstone, slot);
		else
			throw std::overflow_error{"FileHashMap has no capacity to insert new item."};
		return {true, const_iterator{slot, tombstone, this}};
	}
};
} // namespace reverSilly