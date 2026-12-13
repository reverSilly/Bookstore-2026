#include <cstddef>
#include <schema/events.hpp>

namespace reverSilly::Bookstore
{
template <typename T>
concept Projection = requires(T obj) {
	requires requires(Event const &e) { obj.apply(e); };
	obj.clear();
	obj.flush();
	T::id;
};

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
static_assert(to_int(ProjectionId::Count) <= std::size(Meta{}.offset));
} // namespace reverSilly::Bookstore