#pragma once

#include "MemoryRiver.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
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
	struct Key
	{
		K k;
		int next_idx = -1, val_idx = -1;
	};
	struct alignas(4096) Block
	{
		constexpr static size_t cap = (4096 - 2 * sizeof(int)) / sizeof(V);
		int len, next = -1;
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
		auto begin()
		{
			return data.begin();
		}
	};
	static_assert(sizeof(Block) == 4096);

	MemoryRiver<int> bucket; // size 65537
	MemoryRiver<Key> key;
	MemoryRiver<Block> block;

	FileHashMultiMap(const std::string &prefix = "")
		: bucket(prefix + "bucket"), key(prefix + "key"), block(prefix + "block")
	{
		if(bucket.size == 0)
			bucket.append(Nbucket, -1);
	}
	template <bool insert> int get(K const &k)
	{
		size_t h = hash(k) % Nbucket;
		int beg = bucket[h];
		for(int j = beg; j != -1;)
		{
			Key cur = key[j];
			if(cur.k == k)
				return j;
			j = cur.next_idx;
		}
		if constexpr(insert)
		{
			int nx = key.push_back(Key{.k = k, .next_idx = beg, .val_idx = -1});
			bucket.let(h, nx);
			return nx;
		}
		return -1;
	}

	bool insert(int k_idx, V v)
	{
		Key k = key[k_idx];
		int i = k.val_idx;
		if(i == -1)
		{
			Block b{.len = 1, .next = -1, .data = {v}};
			k.val_idx = block.push_back(b);
			key.let(k_idx, k);
			return true;
		}
		else
		{
			for(Block b;; i = b.next)
			{
				b = block[i];
				if(v <= b.back() || b.next == -1)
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
							int mid = (Block::cap + 1) / 2;
							Block right{.len = (int)Block::cap + 1 - mid, .next = b.next};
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

	bool erase(int k_idx, V v)
	{
		Key k = key[k_idx];
		int pv = -1;
		for(int i = k.val_idx; i != -1;)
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
						if(pv == -1)
						{
							if(b.next == -1)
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
		int pv = -1;
		size_t h = hash(k) % Nbucket;
		Key kk;
		for(int i = bucket[h]; i != -1;)
		{
			kk = key[i];
			if(kk.k == k)
			{
				if(pv == -1)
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
		bucket.append(Nbucket, -1);
	}

	struct Iterator
	{
		Block b;
		Key k;
		FileHashMultiMap *parent;
		int datai, bucketi;

		void step()
		{
			if(datai == b.len)
			{
				if(b.next != -1)
				{
					b = parent->block[b.next];
					datai = 0;
				}
				else if(k.next_idx != -1)
				{
					k = parent->key[k.next_idx];
					if(k.val_idx != -1)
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
						if(int keyi = parent->bucket[bucketi]; keyi != -1)
							k = parent->key[keyi];
						else
							k = {.val_idx = -1};
						if(k.val_idx != -1)
							b = parent->block[k.val_idx];
						else
							b = {};
						datai = 0;
					}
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
	};

	Iterator find(int k_idx)
	{
		Key k = key[k_idx];
		if(k.val_idx != -1)
			return Iterator{.cur = block[k.val_idx],
							.k = key,
							.parent = this,
							.datai = 0,
							.bucketi = hash(k.k) % Nbucket};
		else
			return Iterator{};
	}

	Iterator begin()
	{
		Iterator res{.parent = this, .bucketi = -1};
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
