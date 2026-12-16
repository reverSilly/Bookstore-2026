#pragma once

#include <functional>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

#include <httplib.h>
#include <nlohmann/json.hpp>

#include <cli/parser.hpp>
#include <executor/Executor.hpp>
#include <projection/BookBodyProjection.hpp>
#include <utility/error.hpp>

#include "json_codec.hpp"

namespace reverSilly::Bookstore::web
{

using json = nlohmann::json;

inline json parse_json_body(httplib::Request const &req)
{
	if(req.body.empty())
		return json::object();
	try
	{
		auto parsed = json::parse(req.body);
		if(!parsed.is_object())
			throw BusinessError{"request body must be a JSON object"};
		return parsed;
	}
	catch(BusinessError const &)
	{
		throw;
	}
	catch(std::exception const &)
	{
		throw BusinessError{"invalid JSON payload"};
	}
}

inline std::string require_string(json const &body, char const *key)
{
	if(!body.contains(key) || !body[key].is_string())
		throw BusinessError{std::format("missing or invalid string field '{}'", key)};
	return body[key].get<std::string>();
}

inline std::optional<std::string> optional_nonempty_string(json const &body, char const *key)
{
	if(!body.contains(key) || body[key].is_null())
		return std::nullopt;
	if(!body[key].is_string())
		throw BusinessError{std::format("invalid string field '{}'", key)};
	auto val = body[key].get<std::string>();
	if(val.empty())
		return std::nullopt;
	return val;
}

inline std::int64_t require_int_field(json const &body, char const *key)
{
	if(!body.contains(key))
		throw BusinessError{std::format("missing field '{}'", key)};
	if(body[key].is_string())
		return cli::parse_int(body[key].get<std::string>());
	if(body[key].is_number_integer())
	{
		auto val = body[key].get<std::int64_t>();
		return cli::parse_int(std::to_string(val));
	}
	throw BusinessError{std::format("invalid integer field '{}'", key)};
}

inline Money require_money_field(json const &body, char const *key)
{
	if(!body.contains(key))
		throw BusinessError{std::format("missing field '{}'", key)};
	if(body[key].is_string())
		return cli::parse_money(body[key].get<std::string>());
	throw BusinessError{std::format("field '{}' must be a decimal string", key)};
}

inline void respond_json(httplib::Response &res, int status, json const &payload)
{
	res.status = status;
	res.set_content(payload.dump(), "application/json; charset=utf-8");
}

inline void register_routes(httplib::Server &svr, Executor &exec, std::mutex &mtx)
{
	auto guarded = [&mtx](std::function<json(httplib::Request const &)> handler)
	{
		return [&mtx, handler = std::move(handler)](httplib::Request const &req,
													httplib::Response &res)
		{
			try
			{
				std::lock_guard<std::mutex> lock(mtx);
				respond_json(res, 200, handler(req));
			}
			catch(BusinessError const &err)
			{
				respond_json(res, 400, json{{"ok", false}, {"error", err.what()}});
			}
			catch(std::exception const &err)
			{
				respond_json(res, 500, json{{"ok", false}, {"error", err.what()}});
			}
		};
	};

	// Session
	svr.Get("/api/session", guarded([&exec](httplib::Request const &)
									{ return session_to_json(exec); }));

	svr.Post("/api/session/su", guarded([&exec](httplib::Request const &req)
										{
											auto body = parse_json_body(req);
											auto uid = cli::parse_userid(require_string(body, "userid"));
											std::optional<Password> pw;
											if(auto pw_str = optional_nonempty_string(body, "password"))
												pw = cli::parse_password(*pw_str);
											exec.su(uid, pw);
											return session_to_json(exec);
										}));

	svr.Post("/api/session/logout", guarded([&exec](httplib::Request const &)
											{
												exec.logout();
												return session_to_json(exec);
											}));

	// Accounts
	svr.Post("/api/accounts/register",
			 guarded([&exec](httplib::Request const &req)
					 {
						 auto body = parse_json_body(req);
						 auto uid = cli::parse_userid(require_string(body, "userid"));
						 auto pw = cli::parse_password(require_string(body, "password"));
						 auto name = cli::parse_username(require_string(body, "username"));
						 exec.register_user(uid, pw, name);
						 return json{{"ok", true}};
					 }));

	svr.Put("/api/accounts/passwd",
			guarded([&exec](httplib::Request const &req)
					{
						auto body = parse_json_body(req);
						auto uid = cli::parse_userid(require_string(body, "userid"));
						std::optional<Password> cur;
						if(auto cur_str = optional_nonempty_string(body, "current_password"))
							cur = cli::parse_password(*cur_str);
						auto next = cli::parse_password(require_string(body, "new_password"));
						exec.passwd(uid, cur, next);
						return json{{"ok", true}};
					}));

	svr.Post("/api/accounts",
			 guarded([&exec](httplib::Request const &req)
					 {
						 auto body = parse_json_body(req);
						 auto uid = cli::parse_userid(require_string(body, "userid"));
						 auto pw = cli::parse_password(require_string(body, "password"));
						 std::string priv_str;
						 if(body.contains("privilege") && body["privilege"].is_number_integer())
							 priv_str = std::to_string(body["privilege"].get<int>());
						 else
							 priv_str = require_string(body, "privilege");
						 auto priv = cli::parse_privilege(priv_str);
						 auto name = cli::parse_username(require_string(body, "username"));
						 exec.useradd(uid, pw, priv, name);
						 return json{{"ok", true}};
					 }));

	svr.Delete(R"(/api/accounts/([^/]+))",
			   guarded([&exec](httplib::Request const &req)
					   {
						   auto uid = cli::parse_userid(req.matches[1].str());
						   exec.delete_user(uid);
						   return json{{"ok", true}};
					   }));

	// Books
	svr.Get("/api/books",
			guarded([&exec](httplib::Request const &req)
					{
						std::string field = req.has_param("field") ? req.get_param_value("field") : "all";
						std::string value = req.has_param("value") ? req.get_param_value("value") : "";

						Executor::BookFilter filter{.type = Executor::BookFilter::Field::All,
													.value = ""};
						if(field == "all" || field.empty())
						{
							filter.type = Executor::BookFilter::Field::All;
						}
						else if(field == "isbn")
						{
							(void)cli::parse_isbn(value);
							filter = {.type = Executor::BookFilter::Field::Isbn, .value = value};
						}
						else if(field == "name")
						{
							(void)parse_book_name_raw(value);
							filter = {.type = Executor::BookFilter::Field::Name, .value = value};
						}
						else if(field == "author")
						{
							(void)parse_author_raw(value);
							filter = {.type = Executor::BookFilter::Field::Author, .value = value};
						}
						else if(field == "keyword")
						{
							validate_ascii_text(value, Keyword::capacity, true, "keyword");
							if(value.find('|') != std::string::npos)
								throw BusinessError{"multiple keywords not allowed in filter"};
							filter = {.type = Executor::BookFilter::Field::Keyword, .value = value};
						}
						else
						{
							throw BusinessError{std::format("unsupported filter field: {}", field)};
						}

						auto books = exec.show_books(filter);
						json arr = json::array();
						for(auto const &b : books)
							arr.push_back(book_to_json(b));
						return json{{"ok", true}, {"books", std::move(arr)}};
					}));

	svr.Post("/api/books/buy",
			 guarded([&exec](httplib::Request const &req)
					 {
						 auto body = parse_json_body(req);
						 auto isbn = cli::parse_isbn(require_string(body, "isbn"));
						 auto qty = require_int_field(body, "quantity");
						 Money total = exec.buy(isbn, qty);
						 return json{
							 {"ok", true},
							 {"total", format_money(total)},
							 {"total_cents", total.cents},
						 };
					 }));

	svr.Post("/api/books/select",
			 guarded([&exec](httplib::Request const &req)
					 {
						 auto body = parse_json_body(req);
						 auto isbn = cli::parse_isbn(require_string(body, "isbn"));
						 exec.select(isbn);
						 return session_to_json(exec);
					 }));

	svr.Patch("/api/books/selected",
			  guarded([&exec](httplib::Request const &req)
					  {
						  auto body = parse_json_body(req);
						  Executor::BookPatch patch{};
						  if(body.contains("isbn") && !body["isbn"].is_null())
						  {
							  if(!body["isbn"].is_string())
								  throw BusinessError{"isbn must be a string"};
							  patch.isbn = cli::parse_isbn(body["isbn"].get<std::string>());
						  }
						  if(body.contains("name") && !body["name"].is_null())
						  {
							  if(!body["name"].is_string())
								  throw BusinessError{"name must be a string"};
							  patch.name = parse_book_name_raw(body["name"].get<std::string>());
						  }
						  if(body.contains("author") && !body["author"].is_null())
						  {
							  if(!body["author"].is_string())
								  throw BusinessError{"author must be a string"};
							  patch.author = parse_author_raw(body["author"].get<std::string>());
						  }
						  if(body.contains("keyword") && !body["keyword"].is_null())
						  {
							  if(!body["keyword"].is_string())
								  throw BusinessError{"keyword must be a string"};
							  patch.keyword = parse_keyword_raw(body["keyword"].get<std::string>());
						  }
						  if(body.contains("price") && !body["price"].is_null())
						  {
							  patch.price = require_money_field(body, "price");
						  }
						  exec.modify(patch);
						  return session_to_json(exec);
					  }));

	svr.Post("/api/books/import",
			 guarded([&exec](httplib::Request const &req)
					 {
						 auto body = parse_json_body(req);
						 auto qty = require_int_field(body, "quantity");
						 auto cost = require_money_field(body, "total_cost");
						 exec.import_book(qty, cost);
						 return session_to_json(exec);
					 }));

	// Finance & Logs
	svr.Get("/api/finance",
			guarded([&exec](httplib::Request const &req)
					{
						std::optional<std::size_t> count;
						if(req.has_param("count"))
						{
							auto raw = req.get_param_value("count");
							if(!raw.empty())
								count = static_cast<std::size_t>(cli::parse_int(raw));
						}
						auto res = exec.show_finance(count);
						if(!res.has_value())
						{
							return json{
								{"ok", true},
								{"empty", true},
								{"income", nullptr},
								{"expense", nullptr},
							};
						}
						return json{
							{"ok", true},
							{"empty", false},
							{"income", format_money(res->income)},
							{"income_cents", res->income.cents},
							{"expense", format_money(res->expense)},
							{"expense_cents", res->expense.cents},
						};
					}));

	svr.Get("/api/logs",
			guarded([&exec](httplib::Request const &)
					{
						auto events = exec.get_log();
						auto &books = exec.pm.get<BookBodyProjection>();
						json arr = json::array();
						json books_by_id = json::object();

						for(auto const &ev : events)
						{
							arr.push_back(event_to_json(ev));
							auto record_book_ref = [&books, &books_by_id](ObjectID bid)
							{
								auto key = std::to_string(bid);
								if(books_by_id.contains(key))
									return;
								try
								{
									books_by_id[key] = book_to_json(books.at(bid));
								}
								catch(...)
								{
								}
							};
							std::visit(
								[&](auto const &payload)
								{
									using T = std::decay_t<decltype(payload)>;
									if constexpr(std::is_same_v<T, Event::BookCreate> ||
												 std::is_same_v<T, Event::BookModify> ||
												 std::is_same_v<T, Event::BookStock>)
									{
										record_book_ref(payload.book_id);
									}
								},
								ev.payload);
						}

						return json{
							{"ok", true},
							{"events", std::move(arr)},
							{"books_by_id", std::move(books_by_id)},
						};
					}));
}

} // namespace reverSilly::Bookstore::web
