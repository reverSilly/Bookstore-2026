#pragma once
#include <concepts>
#include <log/EventLog.hpp>
#include <projection/AccountProjection.hpp>
#include <projection/BookBodyProjection.hpp>
#include <projection/BookFieldIndexProjection.hpp>
#include <projection/FinanceProjection.hpp>
#include <projection/IsbnIndexProjection.hpp>
#include <projection/KeywordIndexProjection.hpp>
#include <projection/projection.hpp>
#include <schema/records.hpp>
#include <storage/MemoryRiver.hpp>
#include <string>
#include <tuple>
#include <utility/error.hpp>
#include <utility>

namespace reverSilly::Bookstore
{
template <typename... Ps> struct BasicProjectionManager
{
	EventLog &log;
	MemoryRiver<Meta> meta_file;
	Meta meta;
	using Projections = std::tuple<Ps...>;
	Projections projections;

	BasicProjectionManager(EventLog &log, std::string const &prefix)
		: log{log}, meta_file(prefix + "-meta"), projections(Ps(prefix)...)
	{
		if(meta_file.size == 0)
		{
			meta.magic = Meta::kMagic;
			meta.version = Meta::kVersion;
			meta_file.push_back(meta);
		}
		else
		{
			ensure(meta_file.size == 1);
			meta_file.read(meta, 0);
			ensure(meta.magic == Meta::kMagic);
			if(meta.version != Meta::kVersion)
			{
				clear();
				flush();
			}
			ensure(((meta.offset[to_int(Ps::id)] <= log.size()) && ...));
		}
	}

	template <IsProjection P>
		requires(std::same_as<P, Ps> || ...)
	P &get()
	{
		auto &p = std::get<P>(projections);
		auto &off = meta.offset[to_int(P::id)];
		for(; off < log.size(); ++off)
			p.apply(log[off]);
		return p;
	}

	void clear()
	{
		(std::get<Ps>(projections).clear(), ...);
		meta = {.magic = Meta::kMagic, .version = Meta::kVersion};
	}

	void flush()
	{
		log.flush();
		(std::get<Ps>(projections).flush(), ...);
		meta_file.let(0, meta);
		meta_file.flush();
	}

	~BasicProjectionManager()
	{
		try
		{
			flush();
		}
		catch(...)
		{
		}
	}

	constexpr static std::size_t sizeProjection = sizeof...(Ps);
	static_assert((IsProjection<Ps> && ...));
	static_assert(((to_int(Ps::id) < to_int(ProjectionId::Count)) && ...));
	static_assert(
		[]() consteval
		{
			std::array ids{Ps::id...};
			for(int i = 0; i < sizeProjection; ++i)
				for(int j = 0; j < i; ++i)
					if(ids[i] == ids[j])
						return false;
			return true;
		});
};
using ProjectionManager =
	BasicProjectionManager<AccountProjection, BookBodyProjection, IsbnIndexProjection,
						   NameIndexProjection, AuthorIndexProjection, KeywordIndexProjection,
						   FinanceProjection>;

static_assert(std::tuple_size_v<ProjectionManager::Projections> == to_int(ProjectionId::Count));
} // namespace reverSilly::Bookstore