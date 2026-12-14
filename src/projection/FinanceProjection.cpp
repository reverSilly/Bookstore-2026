#include "schema/events.hpp"
#include "schema/records.hpp"
#include "utility/error.hpp"
#include <cstddef>
#include <projection/FinanceProjection.hpp>
#include <utility/overloaded.hpp>
#include <variant>

namespace reverSilly::Bookstore
{
void FinanceProjection::apply(Event const &e)
{
	std::visit(overloaded{[this](Event::BookStock const &e)
						  {
							  ensure(e.delta_stock != 0);
							  ensure(e.amount >= Money{0});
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
std::size_t FinanceProjection::count() const
{
	return data.size - 1;
}
FinancialPrefix FinanceProjection::sum(std::size_t l, std::size_t r)
{
	ensure(l <= r && r <= count(), "projection FinanceProjection.range out of range");
	auto L = data[l], R = data[r];
	return {R.income - L.income, R.expense - L.expense};
}
} // namespace reverSilly::Bookstore