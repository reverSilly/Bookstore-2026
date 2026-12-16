#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <mutex>
#include <string>
#include <string_view>

#include <httplib.h>

#include <executor/Executor.hpp>

#include "routes.hpp"

namespace
{
httplib::Server *g_server = nullptr;

void handle_signal(int)
{
	if(g_server)
		g_server->stop();
}

void print_usage(char const *prog)
{
	std::cout << "Usage: " << prog << " [options]\n"
			  << "  --host <addr>   Bind address (default: 127.0.0.1)\n"
			  << "  --port <port>   Listen port (default: 8080)\n"
			  << "  --db <prefix>   Database file prefix (default: bookstore)\n"
			  << "  --web <dir>     Static web directory (default: web)\n"
			  << "  --help          Show this help message\n";
}
} // namespace

int main(int argc, char **argv)
{
	std::string host = "127.0.0.1";
	int port = 8080;
	std::string db_prefix = "bookstore";
	std::string web_dir = "web";
	bool web_dir_explicit = false;

	for(int i = 1; i < argc; ++i)
	{
		std::string_view arg = argv[i];
		auto next_value = [&](char const *opt) -> std::string
		{
			if(i + 1 >= argc)
			{
				std::cerr << "Missing value for " << opt << "\n";
				std::exit(1);
			}
			return argv[++i];
		};

		if(arg == "--host")
			host = next_value("--host");
		else if(arg == "--port")
			port = std::stoi(next_value("--port"));
		else if(arg == "--db")
			db_prefix = next_value("--db");
		else if(arg == "--web")
		{
			web_dir = next_value("--web");
			web_dir_explicit = true;
		}
		else if(arg == "--help" || arg == "-h")
		{
			print_usage(argv[0]);
			return 0;
		}
		else
		{
			std::cerr << "Unknown option: " << arg << "\n";
			print_usage(argv[0]);
			return 1;
		}
	}

	namespace fs = std::filesystem;
	if(!web_dir_explicit && !fs::exists(web_dir))
	{
		if(fs::exists("../web"))
			web_dir = "../web";
	}

	reverSilly::Bookstore::Executor exec(db_prefix);
	std::mutex exec_mutex;
	httplib::Server svr;
	g_server = &svr;

	std::signal(SIGINT, handle_signal);
	std::signal(SIGTERM, handle_signal);

	reverSilly::Bookstore::web::register_routes(svr, exec, exec_mutex);

	if(!fs::exists(web_dir) || !svr.set_mount_point("/", web_dir))
	{
		std::cerr << "Warning: static web directory not found: " << web_dir
				  << " (pass --web <path>)\n";
	}

	std::cout << "Bookstore-2026 server listening on http://" << host << ":" << port
			  << " (db=" << db_prefix << ", web=" << web_dir << ")\n";

	if(!svr.listen(host, port))
	{
		std::cerr << "Failed to bind " << host << ":" << port << "\n";
		return 1;
	}

	g_server = nullptr;
	return 0;
}
