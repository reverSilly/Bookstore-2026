#pragma once
#include "schema/events.hpp"
#include <projection/projection.hpp>
#include <schema/records.hpp>
#include <storage/FileHashMap.hpp>
#include <string>

namespace reverSilly::Bookstore
{
struct IsbnIndexProjection
{
	FileHashMap<ISBN, ObjectID> index;
	IsbnIndexProjection(std::string const &prefix) : index(prefix + "-isbn-index") {}
	void apply(Event const &e);
	void clear();
	void flush();
	constexpr static ProjectionId id{ProjectionId::IsbnIndex};
};
static_assert(IsProjection<IsbnIndexProjection>);
} // namespace reverSilly::Bookstore