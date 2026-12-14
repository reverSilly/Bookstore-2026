#include <projection/KeywordIndexProjection.hpp>
#include <ranges>
#include <schema/events.hpp>
#include <schema/records.hpp>
#include <string_view>
#include <utility/error.hpp>
#include <utility/keyword.hpp>
#include <utility/overloaded.hpp>
#include <variant>
#include <vector>

namespace reverSilly::Bookstore
{
namespace
{
void check_no_empty(std::vector<std::string_view> const &v)
{
	for(auto s : v)
		ensure(!s.empty());
}
} // namespace
void KeywordIndexProjection::apply(Event const &e)
{
	std::visit(overloaded{[this](Event::BookCreate const &e)
						  {
							  auto parts = split_keywords(e.book.keyword.str());
							  check_no_empty(parts);
							  for(auto s : parts)
								  ensure(index.insert(index.get<true>(Keyword{s}), e.book_id));
						  },
						  [this](Event::BookModify const &e)
						  {
							  if(e.before.keyword != e.after.keyword)
							  {
								  auto bparts = split_keywords(e.before.keyword.str());
								  auto aparts = split_keywords(e.after.keyword.str());
								  check_no_empty(bparts);
								  check_no_empty(aparts);
								  for(auto s : bparts)
									  ensure(index.erase(index.get<false>(Keyword{s}), e.book_id));
								  for(auto s : aparts)
									  ensure(index.insert(index.get<true>(Keyword{s}), e.book_id));
							  }
						  },
						  [](auto &&) {}},
			   e.payload);
}
void KeywordIndexProjection::clear()
{
	index.clear();
}
void KeywordIndexProjection::flush()
{
	index.flush();
}
} // namespace reverSilly::Bookstore