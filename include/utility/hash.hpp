#pragma once
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <type_traits>
namespace reverSilly
{
struct Fnv1aHash
{
	template <typename K>
		requires std::has_unique_object_representations_v<K>
	constexpr std::size_t operator()(const K &key) const
	{
		constexpr size_t offset_basis = 14695981039346656037ULL;
		constexpr size_t prime = 1099511628211ULL;

		size_t hash = offset_basis;
		for(auto b : std::bit_cast<std::array<std::uint8_t, sizeof(K)>>(key))
		{
			hash ^= b;
			hash *= prime;
		}
		return hash;
	}
};
} // namespace reverSilly