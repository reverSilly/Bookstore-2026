#include "schema/records.hpp"
#include <projection/BookBodyProjection.hpp>
#include <utility/error.hpp>
#include <utility/overloaded.hpp>
#include <variant>

namespace reverSilly::Bookstore
{
void BookBodyProjection::apply(Event const &e)
{
	std::visit(overloaded{[this](Event::BookCreate const &e)
						  {
							  ensure(e.book.stock == 0, "create book stock not zero");
							  ensure(index.find(e.book_id) == index.end(), "index already exist");
							  auto pos = data.push_back(e.book);
							  ensure(index.insert(e.book_id, pos).first, "index already exist");
						  },
						  [this](Event::BookModify const &e)
						  {
							  ensure(e.before.stock == e.after.stock);
							  auto v = index.at(e.book_id);
							  ensure(data[v] == e.before);
							  data.let(v, e.after);
						  },
						  [this](Event::BookStock const &e)
						  {
							  ensure(e.delta_stock != 0);
							  auto v = index.at(e.book_id);
							  auto book = data[v];
							  book.stock += e.delta_stock;
							  ensure(book.stock >= 0);
							  data.let(v, book);
						  },
						  [](auto &&) {}},
			   e.payload);
}
void BookBodyProjection::clear()
{
	data.resize(0);
	index.clear();
}
void BookBodyProjection::flush()
{
	data.flush();
	index.flush();
}
Book BookBodyProjection::at(ObjectID id)
{
	return data[index.at(id)];
}
} // namespace reverSilly::Bookstore