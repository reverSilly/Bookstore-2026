#pragma once
#include <ranges>
#include <string_view>
#include <vector>

namespace reverSilly::Bookstore
{
inline auto split_keywords(std::string_view sv)
{
	std::vector<std::string_view> res;
	for(auto s : sv | std::views::split('|'))
		res.push_back({s.begin(), s.end()});
	return res;
}
} // namespace reverSilly::Bookstore