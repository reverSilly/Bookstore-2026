#pragma once
#include <projection/projection.hpp>
#include <schema/events.hpp>
#include <schema/records.hpp>
#include <storage/FileHashMultiMap.hpp>

namespace reverSilly::Bookstore
{
struct KeywordIndexProjection
{
	FileHashMultiMap<Keyword, ObjectID> index;
	KeywordIndexProjection(std::string const &prefix) : index(prefix + "-keyword-index") {}
	void apply(Event const &e);
	void clear();
	void flush();
	constexpr static ProjectionId id{ProjectionId::KeywordIndex};
};
static_assert(IsProjection<KeywordIndexProjection>);
} // namespace reverSilly::Bookstore