
#include <algorithm>
#include <array>
#include <cstdint>
#include <format>
#include <stdexcept>
#include <string_view>
namespace reverSilly
{
template <std::size_t N> struct FixedString
{
	std::array<std::uint8_t, N> data;
	FixedString(std::string_view sv) : data{}
	{
		if(sv.length() >= N)
			throw std::out_of_range{
				std::format("string length {} > FixedString capacity {}", sv.length(), N)};
		std::copy(sv.begin(), sv.end(), data.begin());
	}
	std::string_view str() const
	{
		return {data.begin()};
	}
	auto begin() {}
};
} // namespace reverSilly