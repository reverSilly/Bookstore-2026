#include "schema/events.hpp"
#include <projection/FinanceProjection.hpp>
#include <variant>

namespace reverSilly::Bookstore
{
void FinanceProjection::apply(Event const &e)
{
	std::visit(overloaded{[this](Event::BookStock const &e)
						  {
							  auto l = data[data.size - 1];
							  if(e.delta_stock > 0)
								  l.expense = l.expense + e.amount;
							  if(e.delta_stock < 0)
								  l.income = l.income + e.amount;
							  data.push_back(l);
						  },
						  [](auto &&) {}},
			   e.payload);
}
void FinanceProjection::clear()
{
	data.resize(0);
	data.push_back({});
}
void FinanceProjection::flush()
{
	data.flush();
}
} // namespace reverSilly::Bookstore