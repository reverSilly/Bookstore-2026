#pragma once
#include <cstddef>
#include <projection/projection.hpp>
#include <schema/records.hpp>
#include <storage/MemoryRiver.hpp>
#include <string>
#include <utility/overloaded.hpp>

namespace reverSilly::Bookstore
{
struct FinanceProjection
{
	MemoryRiver<FinancialPrefix> data;
	FinanceProjection(std::string const &prefix) : data(prefix + "-finance")
	{
		if(data.size == 0)
			data.push_back({});
	}
	void apply(Event const &e);
	void clear();
	void flush();
	std::size_t count() const;
	FinancialPrefix sum(std::size_t l, std::size_t r);
	constexpr static ProjectionId id{ProjectionId::Finance};
};
static_assert(IsProjection<FinanceProjection>);
} // namespace reverSilly::Bookstore