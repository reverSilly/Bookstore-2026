#include "routes.hpp"

#include <cstdlib>
#include <executor/Executor.hpp>
#include <filesystem>
#include <httplib.h>
#include <iostream>
#include <mutex>
#include <string>

namespace
{
void print_usage(char const *prog)
{
	std::cout << "Usage: " << prog << " [options]\n"
			  << "  --host <addr>      Bind address (default: 127.0.0.1)\n"
			  << "  --port <port>      Listen port (default: 8080)\n"
			  << "  --prefix <path>    Storage file prefix (default: bookstore)\n"
			  << "  --web-dir <dir>    Static web frontend directory\n"
			  << "  -h, --help         Show this help message\n";
}
} // namespace

int main(int argc, char **argv)
{
	std::string host = "127.0.0.1";
	int port = 8080;
	std::string prefix = "bookstore";
	std::string web_dir = BOOKSTORE_DEFAULT_WEB_DIR;

	for(int i = 1; i < argc; ++i)
	{
		std::string arg = argv[i];
		if((arg == "--host") && i + 1 < argc)
			host = argv[++i];
		else if((arg == "--port") && i + 1 < argc)
			port = std::atoi(argv[++i]);
		else if((arg == "--prefix") && i + 1 < argc)
			prefix = argv[++i];
		else if((arg == "--web-dir") && i + 1 < argc)
			web_dir = argv[++i];
		else if(arg == "-h" || arg == "--help")
		{
			print_usage(argv[0]);
			return 0;
		}
		else
		{
			std::cerr << "Unknown or incomplete argument: " << arg << '\n';
			print_usage(argv[0]);
			return 1;
		}
	}

	if(!std::filesystem::exists(web_dir))
	{
		std::cerr << "Warning: web directory not found: " << web_dir
				  << " (pass --web-dir <path> if running from another directory)\n";
	}

	reverSilly::Bookstore::Executor exec(prefix);
	std::mutex exec_mtx;
	httplib::Server svr;

	reverSilly::Bookstore::web::register_routes(svr, exec, exec_mtx);

	if(!svr.set_mount_point("/", web_dir))
	{
		std::cerr << "Failed to mount static directory: " << web_dir << '\n';
		return 1;
	}

	std::cout << "Bookstore-2026 Web Server\n"
			  << "  URL:     http://" << host << ":" << port << "\n"
			  << "  Data:    " << prefix << "-*\n"
			  << "  Web Dir: " << web_dir << "\n";

	if(!svr.listen(host, port))
	{
		std::cerr << "Failed to listen on " << host << ":" << port << '\n';
		return 1;
	}
	return 0;
}
