#include "schema/events.hpp"
#include "utility/error.hpp"
#include <projection/IsbnIndexProjection.hpp>
#include <utility/overloaded.hpp>
#include <variant>

namespace reverSilly::Bookstore
{
void IsbnIndexProjection::apply(Event const &e)
{
	std::visit(overloaded{[this](Event::BookCreate const &e)
						  { ensure(index.insert(e.book.isbn, e.book_id).first); },
						  [this](Event::BookModify const &e)
						  {
							  auto bef = index.find(e.before.isbn);
							  ensure(bef != index.end());
							  ensure((*bef).v == e.book_id);
							  if(e.before.isbn != e.after.isbn)
							  {
								  ensure(index.erase(bef));
								  ensure(index.insert(e.after.isbn, e.book_id).first);
							  }
						  },
						  [](auto &&) {}},
			   e.payload);
}
void IsbnIndexProjection::clear()
{
	index.clear();
}
void IsbnIndexProjection::flush()
{
	index.flush();
}
} // namespace reverSilly::Bookstore