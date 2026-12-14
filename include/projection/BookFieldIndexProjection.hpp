#pragma once
#include "schema/events.hpp"
#include "utility/error.hpp"
#include "utility/overloaded.hpp"
#include <projection/projection.hpp>
#include <schema/records.hpp>
#include <storage/FileHashMultiMap.hpp>
#include <type_traits>
#include <variant>

namespace reverSilly::Bookstore
{

template <ProjectionId Id, auto fieldPtr, auto &suffix> struct BookFieldIndexProjection
{
	using Key = std::remove_cvref_t<decltype(Book{}.*fieldPtr)>;
	FileHashMultiMap<Key, ObjectID> index;
	BookFieldIndexProjection(std::string const &prefix) : index(prefix + suffix) {}
	void apply(Event const &e)
	{
		std::visit(
			overloaded{[this](Event::BookCreate const &e)
					   {
						   auto &k = e.book.*fieldPtr;
						   if(!k.str().empty())
							   ensure(index.insert(index.template get<true>(k), e.book_id));
					   },
					   [this](Event::BookModify const &e)
					   {
						   auto &kbef = e.before.*fieldPtr;
						   auto &kaft = e.after.*fieldPtr;
						   if(kbef != kaft)
						   {
							   if(!kbef.str().empty())
								   ensure(index.erase(index.template get<false>(kbef), e.book_id));
							   if(!kaft.str().empty())
								   ensure(index.insert(index.template get<true>(kaft), e.book_id));
						   }
					   },
					   [](auto &&) {}},
			e.payload);
	}
	void clear()
	{
		index.clear();
	}
	void flush()
	{
		index.flush();
	}
	constexpr static ProjectionId id{Id};
};
inline constexpr char name_index_str[] = "-name-index";
inline constexpr char author_index_str[] = "-author-index";
using NameIndexProjection =
	BookFieldIndexProjection<ProjectionId::NameIndex, &Book::name, name_index_str>;
using AuthorIndexProjection =
	BookFieldIndexProjection<ProjectionId::AuthorIndex, &Book::author, author_index_str>;
static_assert(IsProjection<NameIndexProjection>);
static_assert(IsProjection<AuthorIndexProjection>);
} // namespace reverSilly::Bookstore