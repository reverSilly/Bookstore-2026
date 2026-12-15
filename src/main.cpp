#include <cli/dispatcher.hpp>
#include <executor/Executor.hpp>
#include <iostream>

int main()
{
	std::cin.tie(nullptr);
	std::ios::sync_with_stdio(false);
	std::string line;
	reverSilly::Bookstore::Executor e("bookstore");
	while(std::getline(std::cin, line))
	{
		if(!reverSilly::Bookstore::cli::dispatch(line, e, std::cout))
			break;
	}
	return 0;
}