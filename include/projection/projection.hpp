#pragma once
#include <concepts>
#include <cstddef>
#include <schema/events.hpp>
#include <type_traits>

namespace reverSilly::Bookstore
{
enum class ProjectionId : std::size_t
{
	Account = 0,
	BookBody,
	IsbnIndex,
	NameIndex,
	AuthorIndex,
	KeywordIndex,
	Finance,
	Count
};
constexpr std::size_t to_int(ProjectionId i)
{
	return static_cast<std::size_t>(i);
}
static_assert(to_int(ProjectionId::Count) <= Meta{}.offset.size());

template <typename T>
concept IsProjection = requires(T obj, Event const &e, std::string const &prefix) {
	requires std::constructible_from<T, std::string>;
	obj.apply(e);
	obj.clear();
	obj.flush();
	T::id;
	requires std::same_as<std::remove_cvref_t<decltype(T::id)>, ProjectionId>;
};

} // namespace reverSilly::Bookstore