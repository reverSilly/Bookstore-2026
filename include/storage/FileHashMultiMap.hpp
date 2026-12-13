#pragma once

#include "MemoryRiver.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <vector>

namespace reverSilly
{
template <typename K, typename V, std::size_t Nbucket = 65537>
	requires std::is_trivially_copyable_v<K> && std::is_trivially_copyable_v<V>
struct FileHashMultiMap
{
	static constexpr std::uint32_t npos = ~std::uint32_t{0};
	struct Key
	{
		K k;
		std::uint32_t next_idx = npos, val_idx = npos;
		friend bool operator==(Key const &, Key const &) = default;
	};
	struct alignas(4096) Block
	{
		constexpr static std::uint32_t cap = (4096 - 2 * sizeof(std::uint32_t)) / sizeof(V);
		std::uint32_t len = 0, next = npos;
		std::array<V, cap> data;
		V back() const
		{
			return data[len - 1];
		}
		V &back()
		{
			return data[len - 1];
		}
		auto end()
		{
			return data.begin() + len;
		}
		auto end() const
		{
			return data.begin() + len;
		}
		auto begin()
		{
			return data.begin();
		}
		auto begin() const
		{
			return data.begin();
		}
		friend bool operator==(Block const &a, Block const &b)
		{
			if(a.len != b.len || a.next != b.next)
				return false;
			return std::equal(a.begin(), a.end(), b.begin(), b.end());
		}
	};
	static_assert(sizeof(Block) == 4096);

	MemoryRiver<std::uint32_t> bucket; // size 65537
	MemoryRiver<Key> key;
	MemoryRiver<Block> block;

	FileHashMultiMap(const std::string &prefix = "")
		: bucket(prefix + "bucket"), key(prefix + "key"), block(prefix + "block")
	{
		if(bucket.size == 0)
			bucket.append(Nbucket, npos);
	}
	template <bool insert> std::uint32_t get(K const &k)
	{
		size_t h = hash(k) % Nbucket;
		auto beg = bucket[h];
		for(auto j = beg; j != npos;)
		{
			Key cur = key[j];
			if(cur.k == k)
				return j;
			j = cur.next_idx;
		}
		if constexpr(insert)
		{
			std::uint32_t nx = key.push_back(Key{.k = k, .next_idx = beg, .val_idx = npos});
			bucket.let(h, nx);
			return nx;
		}
		return npos;
	}

	bool insert(std::uint32_t k_idx, V v)
	{
		Key k = key[k_idx];
		std::uint32_t i = k.val_idx;
		if(i == npos)
		{
			Block b{.len = 1, .next = npos, .data = {v}};
			k.val_idx = block.push_back(b);
			key.let(k_idx, k);
			return true;
		}
		else
		{
			for(Block b;; i = b.next)
			{
				b = block[i];
				if(v <= b.back() || b.next == npos)
				{
					if(auto j = std::lower_bound(b.begin(), b.end(), v); j == b.end() || *j != v)
					{
						if(b.len < Block::cap)
						{
							std::copy_backward(j, b.end(), b.end() + 1);
							*j = v;
							++b.len;
							block.let(i, b);
						}
						else
						{
							std::vector<V> res(b.begin(), b.end());
							res.push_back(v);
							std::sort(res.begin(), res.end());
							std::uint32_t mid = (Block::cap + 1) / 2;
							Block right{.len = Block::cap + 1 - mid, .next = b.next};
							b.len = mid;
							std::copy_n(res.begin(), mid, b.begin());
							std::copy(res.begin() + mid, res.end(), right.begin());
							b.next = block.push_back(right);
							block.let(i, b);
						}
						return true;
					}
					else
						return false;
				}
			}
			throw std::logic_error{""};
		}
	}

	bool erase(std::uint32_t k_idx, V v)
	{
		Key k = key[k_idx];
		std::uint32_t pv = npos;
		for(std::uint32_t i = k.val_idx; i != npos;)
		{
			Block b = block[i];
			if(v <= b.back())
			{
				if(auto j = std::lower_bound(b.begin(), b.end(), v); j != b.end() && *j == v)
				{
					std::copy(j + 1, b.end(), j);
					--b.len;
					if(b.len > 0)
						block.let(i, b);
					else
					{
						if(pv == npos)
						{
							if(b.next == npos)
								erase(k.k);
							else
							{
								k.val_idx = b.next;
								key.let(k_idx, k);
							}
						}
						else
						{
							Block l = block[pv];
							l.next = b.next;
							block.let(pv, l);
						}
					}
					return true;
				}
				else
					return false;
			}
			pv = i;
			i = b.next;
		}
		return false;
	}

	bool erase(K const &k)
	{
		std::uint32_t pv = npos;
		size_t h = hash(k) % Nbucket;
		Key kk;
		for(std::uint32_t i = bucket[h]; i != npos;)
		{
			kk = key[i];
			if(kk.k == k)
			{
				if(pv == npos)
					bucket.let(h, kk.next_idx);
				else
				{
					Key nx = key[pv];
					nx.next_idx = kk.next_idx;
					key.let(pv, nx);
				}
				return true;
			}
			pv = i;
			i = kk.next_idx;
		}
		return false;
	}

	void clear()
	{
		key.resize(0);
		block.resize(0);
		bucket.resize(0);
		bucket.append(Nbucket, npos);
	}

	struct Iterator
	{
		Block b;
		Key k;
		FileHashMultiMap *parent;
		std::uint32_t datai, bucketi;

		void step()
		{
			if(b.next != npos)
			{
				b = parent->block[b.next];
				datai = 0;
			}
			else if(k.next_idx != npos)
			{
				k = parent->key[k.next_idx];
				if(k.val_idx != npos)
					b = parent->block[k.val_idx];
				else
					b = {};
				datai = 0;
			}
			else
			{
				++bucketi;
				if(bucketi == Nbucket)
					*this = {};
				else
				{
					if(std::uint32_t keyi = parent->bucket[bucketi]; keyi != npos)
						k = parent->key[keyi];
					else
						k = {.val_idx = npos};
					if(k.val_idx != npos)
						b = parent->block[k.val_idx];
					else
						b = {};
					datai = 0;
				}
			}
		}

		void proceed()
		{
			while(parent && datai >= b.len)
				step();
		}

		Iterator &operator++()
		{
			++datai;
			proceed();
			return *this;
		}
		V operator*() const
		{
			return b.data[datai];
		}
		explicit operator bool() const
		{
			return parent;
		}
		friend bool operator==(Iterator const &a, Iterator const &b)
		{
			if(a.parent == nullptr && b.parent == nullptr)
				return true;
			if(a.parent != b.parent)
				return false;
			if(a.bucketi != b.bucketi)
				return false;
			if(a.k != b.k)
				return false;
			if(a.datai != b.datai)
				return false;
			return a.b == b.b;
		}
	};

	Iterator find(std::uint32_t k_idx)
	{
		if(k_idx == npos)
			return end();
		Key k = key[k_idx];
		if(k.val_idx != npos)
			return Iterator{.b = block[k.val_idx],
							.k = k,
							.parent = this,
							.datai = 0,
							.bucketi = static_cast<std::uint32_t>(hash(k.k) % Nbucket)};
		else
			return end();
	}

	Iterator begin()
	{
		Iterator res{.parent = this, .bucketi = npos};
		res.proceed();
		return res;
	}

	Iterator end()
	{
		return {};
	}

	constexpr static size_t hash(const K &key)
	{
		constexpr size_t offset_basis = 14695981039346656037ULL;
		constexpr size_t prime = 1099511628211ULL;

		size_t hash = offset_basis;
		for(auto b : std::bit_cast<std::array<unsigned char, sizeof(K)>>(key))
		{
			hash ^= b;
			hash *= prime;
		}
		return hash;
	}
};
} // namespace reverSilly
