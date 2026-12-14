#pragma once
#include "schema/events.hpp"
#include <cstddef>
#include <projection/projection.hpp>
#include <schema/records.hpp>
#include <storage/FileHashMap.hpp>
#include <storage/MemoryRiver.hpp>

namespace reverSilly::Bookstore
{
struct BookBodyProjection
{
	MemoryRiver<Book> data;
	FileHashMap<ObjectID, std::size_t> index;
	BookBodyProjection(const std::string prefix)
		: data(prefix + "-bookbody-data"), index(prefix + "-bookbody-index")
	{
	}
	void apply(Event const &e);
	void clear();
	void flush();
	Book at(ObjectID);
	constexpr static ProjectionId id{ProjectionId::BookBody};
};
static_assert(IsProjection<BookBodyProjection>);
} // namespace reverSilly::Bookstore