#include <cli/renderer.hpp>
#include <format>
#include <ostream>
#include <span>

namespace reverSilly::Bookstore::cli
{
void render_books(std::ostream &os, std::span<Book const> books)
{
	if(books.empty())
		os << '\n';
	else
		for(auto &b : books)
		{
			os << b.isbn.str() << '\t' << b.name.str() << '\t' << b.author.str() << '\t'
			   << b.keyword.str() << '\t' << b.price << '\t' << b.stock << '\n';
		}
}
void render_finance(std::ostream &os, std::optional<FinancialPrefix> summary)
{
	if(!summary)
		os << '\n';
	else
		os << "+ " << summary->income << " - " << summary->expense << '\n';
}

} // namespace reverSilly::Bookstore::cli