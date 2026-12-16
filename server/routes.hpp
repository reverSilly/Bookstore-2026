#pragma once

#include "json_codec.hpp"

#include <algorithm>
#include <cctype>
#include <cli/parser.hpp>
#include <cstdint>
#include <executor/Executor.hpp>
#include <format>
#include <httplib.h>
#include <mutex>
#include <nlohmann/json.hpp>
#include <optional>
#include <string>
#include <string_view>
#include <utility/error.hpp>
#include <utility/keyword.hpp>

namespace reverSilly::Bookstore::web
{
namespace detail
{
inline void ensure_printable_ascii(std::string_view sv, bool forbid_quote = false)
{
	if(sv.empty())
		throw BusinessError{"empty string"};
	for(std::uint8_t ch : sv)
	{
		if(!std::isprint(ch))
			throw BusinessError{std::format("input contains non-printable char {}", (int)ch)};
		if(forbid_quote && ch == '"')
			throw BusinessError{"input cannot contain double quote"};
	}
}

template <class F> inline F parse_book_text(std::string_view sv, bool forbid_quote = true)
{
	ensure_printable_ascii(sv, forbid_quote);
	if(sv.size() > F::capacity)
		throw BusinessError{std::format("string length exceeded limit {}", F::capacity)};
	return F{sv};
}

inline Keyword parse_book_keyword(std::string_view sv)
{
	auto kw = parse_book_text<Keyword>(sv, true);
	auto parts = split_keywords(sv);
	for(auto part : parts)
	{
		if(part.empty())
			throw BusinessError{"empty keyword segment"};
	}
	std::ranges::sort(parts);
	if(std::ranges::unique(parts).end() != parts.end())
		throw BusinessError{"duplicated keywords"};
	return kw;
}

inline std::string require_string(json const &body, char const *key)
{
	if(!body.contains(key) || !body[key].is_string())
		throw BusinessError{std::format("missing or invalid string field: {}", key)};
	return body[key].get<std::string>();
}

inline std::optional<std::string> optional_nonempty_string(json const &body, char const *key)
{
	if(!body.contains(key) || body[key].is_null())
		return std::nullopt;
	if(!body[key].is_string())
		throw BusinessError{std::format("invalid string field: {}", key)};
	auto s = body[key].get<std::string>();
	if(s.empty())
		return std::nullopt;
	return s;
}

inline std::int64_t require_int_field(json const &body, char const *key)
{
	if(!body.contains(key))
		throw BusinessError{std::format("missing field: {}", key)};
	if(body[key].is_string())
		return cli::parse_int(body[key].get<std::string>());
	if(body[key].is_number_integer())
	{
		auto val = body[key].get<std::int64_t>();
		return cli::parse_int(std::to_string(val));
	}
	throw BusinessError{std::format("invalid integer field: {}", key)};
}

inline void send_json(httplib::Response &res, int status, json const &payload)
{
	res.status = status;
	res.set_content(payload.dump(), "application/json; charset=utf-8");
}

template <class Fn>
inline void handle(httplib::Response &res, std::mutex &mtx, Fn &&fn)
{
	try
	{
		std::lock_guard lock(mtx);
		json data = fn();
		data["ok"] = true;
		send_json(res, 200, data);
	}
	catch(BusinessError const &err)
	{
		send_json(res, 400, {{"ok", false}, {"error", err.what()}});
	}
	catch(json::exception const &err)
	{
		send_json(res, 400, {{"ok", false}, {"error", std::string("invalid JSON: ") + err.what()}});
	}
	catch(std::exception const &err)
	{
		send_json(res, 500, {{"ok", false}, {"error", err.what()}});
	}
}
} // namespace detail

inline void register_routes(httplib::Server &svr, Executor &exec, std::mutex &mtx)
{
	// Session state
	svr.Get("/api/session",
			[&](httplib::Request const &, httplib::Response &res)
			{
				detail::handle(res, mtx, [&]() -> json { return {{"session", session_to_json(exec)}}; });
			});

	// su [UserID] ([Password])?
	svr.Post("/api/session/su",
			 [&](httplib::Request const &req, httplib::Response &res)
			 {
				 detail::handle(res, mtx,
								[&]() -> json
								{
									auto body = json::parse(req.body);
									auto uid = cli::parse_userid(detail::require_string(body, "userid"));
									std::optional<Password> pw;
									if(auto raw = detail::optional_nonempty_string(body, "password"))
										pw = cli::parse_password(*raw);
									exec.su(uid, pw);
									return {{"session", session_to_json(exec)}};
								});
			 });

	// logout
	svr.Post("/api/session/logout",
			 [&](httplib::Request const &, httplib::Response &res)
			 {
				 detail::handle(res, mtx,
								[&]() -> json
								{
									exec.logout();
									return {{"session", session_to_json(exec)}};
								});
			 });

	// Clear entire login stack (equivalent to ending a CLI session)
	svr.Post("/api/session/clear",
			 [&](httplib::Request const &, httplib::Response &res)
			 {
				 detail::handle(res, mtx,
								[&]() -> json
								{
									exec.session.clear();
									return {{"session", session_to_json(exec)}};
								});
			 });

	// register [UserID] [Password] [Username]
	svr.Post("/api/accounts/register",
			 [&](httplib::Request const &req, httplib::Response &res)
			 {
				 detail::handle(res, mtx,
								[&]() -> json
								{
									auto body = json::parse(req.body);
									auto uid = cli::parse_userid(detail::require_string(body, "userid"));
									auto pw = cli::parse_password(detail::require_string(body, "password"));
									auto raw_name = detail::require_string(body, "username");
									detail::ensure_printable_ascii(raw_name, false);
									auto uname = cli::parse_username(raw_name);
									exec.register_user(uid, pw, uname);
									return {{"session", session_to_json(exec)}};
								});
			 });

	// passwd [UserID] ([CurrentPassword])? [NewPassword]
	svr.Put("/api/accounts/passwd",
			[&](httplib::Request const &req, httplib::Response &res)
			{
				detail::handle(res, mtx,
							   [&]() -> json
							   {
								   auto body = json::parse(req.body);
								   auto uid = cli::parse_userid(detail::require_string(body, "userid"));
								   std::optional<Password> cur;
								   if(auto raw = detail::optional_nonempty_string(body, "current_password"))
									   cur = cli::parse_password(*raw);
								   auto next = cli::parse_password(detail::require_string(body, "new_password"));
								   exec.passwd(uid, cur, next);
								   return {{"session", session_to_json(exec)}};
							   });
			});

	// useradd [UserID] [Password] [Privilege] [Username]
	svr.Post("/api/accounts",
			 [&](httplib::Request const &req, httplib::Response &res)
			 {
				 detail::handle(res, mtx,
								[&]() -> json
								{
									auto body = json::parse(req.body);
									auto uid = cli::parse_userid(detail::require_string(body, "userid"));
									auto pw = cli::parse_password(detail::require_string(body, "password"));
									std::string priv_str;
									if(body.contains("privilege") && body["privilege"].is_number_integer())
										priv_str = std::to_string(body["privilege"].get<int>());
									else
										priv_str = detail::require_string(body, "privilege");
									auto priv = cli::parse_privilege(priv_str);
									auto raw_name = detail::require_string(body, "username");
									detail::ensure_printable_ascii(raw_name, false);
									auto uname = cli::parse_username(raw_name);
									exec.useradd(uid, pw, priv, uname);
									return {{"session", session_to_json(exec)}};
								});
			 });

	// delete [UserID]
	svr.Delete(R"(/api/accounts/([^/]+))",
			   [&](httplib::Request const &req, httplib::Response &res)
			   {
				   detail::handle(res, mtx,
								  [&]() -> json
								  {
									  auto uid = cli::parse_userid(req.matches[1].str());
									  exec.delete_user(uid);
									  return {{"session", session_to_json(exec)}};
								  });
			   });

	// show (-ISBN=... | -name="..." | -author="..." | -keyword="...")?
	svr.Get("/api/books",
			[&](httplib::Request const &req, httplib::Response &res)
			{
				detail::handle(res, mtx,
							   [&]() -> json
							   {
								   std::string field = req.has_param("field") ? req.get_param_value("field") : "all";
								   std::string value = req.has_param("value") ? req.get_param_value("value") : "";

								   Executor::BookFilter filter{.type = Executor::BookFilter::Field::All, .value = {}};
								   if(field == "all" || field.empty())
								   {
									   filter.type = Executor::BookFilter::Field::All;
								   }
								   else if(field == "isbn")
								   {
									   detail::ensure_printable_ascii(value, false);
									   (void)cli::parse_isbn(value);
									   filter = {.type = Executor::BookFilter::Field::Isbn, .value = value};
								   }
								   else if(field == "name")
								   {
									   (void)detail::parse_book_text<BookName>(value, true);
									   filter = {.type = Executor::BookFilter::Field::Name, .value = value};
								   }
								   else if(field == "author")
								   {
									   (void)detail::parse_book_text<Author>(value, true);
									   filter = {.type = Executor::BookFilter::Field::Author, .value = value};
								   }
								   else if(field == "keyword")
								   {
									   (void)detail::parse_book_text<Keyword>(value, true);
									   if(value.find('|') != std::string::npos)
										   throw BusinessError{"multiple keywords in book filter"};
									   filter = {.type = Executor::BookFilter::Field::Keyword, .value = value};
								   }
								   else
								   {
									   throw BusinessError{std::format("unsupported book filter: {}", field)};
								   }

								   auto books = exec.show_books(filter);
								   json arr = json::array();
								   for(auto const &b : books)
									   arr.push_back(book_to_json(b));
								   return {{"books", std::move(arr)}};
							   });
			});

	// buy [ISBN] [Quantity]
	svr.Post("/api/books/buy",
			 [&](httplib::Request const &req, httplib::Response &res)
			 {
				 detail::handle(res, mtx,
								[&]() -> json
								{
									auto body = json::parse(req.body);
									auto raw_isbn = detail::require_string(body, "isbn");
									detail::ensure_printable_ascii(raw_isbn, false);
									auto isbn = cli::parse_isbn(raw_isbn);
									auto qty = detail::require_int_field(body, "quantity");
									Money total = exec.buy(isbn, qty);
									return {
										{"total", money_to_json(total)},
										{"session", session_to_json(exec)},
									};
								});
			 });

	// select [ISBN]
	svr.Post("/api/books/select",
			 [&](httplib::Request const &req, httplib::Response &res)
			 {
				 detail::handle(res, mtx,
								[&]() -> json
								{
									auto body = json::parse(req.body);
									auto raw_isbn = detail::require_string(body, "isbn");
									detail::ensure_printable_ascii(raw_isbn, false);
									auto isbn = cli::parse_isbn(raw_isbn);
									exec.select(isbn);
									return {{"session", session_to_json(exec)}};
								});
			 });

	// modify (-ISBN=... | -name="..." | -author="..." | -keyword="..." | -price=...)+
	svr.Patch("/api/books/selected",
			  [&](httplib::Request const &req, httplib::Response &res)
			  {
				  detail::handle(res, mtx,
								 [&]() -> json
								 {
									 auto body = json::parse(req.body);
									 Executor::BookPatch patch;
									 if(auto v = detail::optional_nonempty_string(body, "isbn"))
									 {
										 detail::ensure_printable_ascii(*v, false);
										 patch.isbn = cli::parse_isbn(*v);
									 }
									 if(auto v = detail::optional_nonempty_string(body, "name"))
										 patch.name = detail::parse_book_text<BookName>(*v, true);
									 if(auto v = detail::optional_nonempty_string(body, "author"))
										 patch.author = detail::parse_book_text<Author>(*v, true);
									 if(auto v = detail::optional_nonempty_string(body, "keyword"))
										 patch.keyword = detail::parse_book_keyword(*v);
									 if(auto v = detail::optional_nonempty_string(body, "price"))
										 patch.price = cli::parse_money(*v);

									 exec.modify(patch);
									 return {{"session", session_to_json(exec)}};
								 });
			  });

	// import [Quantity] [TotalCost]
	svr.Post("/api/books/import",
			 [&](httplib::Request const &req, httplib::Response &res)
			 {
				 detail::handle(res, mtx,
								[&]() -> json
								{
									auto body = json::parse(req.body);
									auto qty = detail::require_int_field(body, "quantity");
									auto cost = cli::parse_money(detail::require_string(body, "total_cost"));
									exec.import_book(qty, cost);
									return {{"session", session_to_json(exec)}};
								});
			 });

	// show finance ([Count])?
	svr.Get("/api/finance",
			[&](httplib::Request const &req, httplib::Response &res)
			{
				detail::handle(res, mtx,
							   [&]() -> json
							   {
								   std::optional<std::size_t> count;
								   if(req.has_param("count"))
								   {
									   auto raw = req.get_param_value("count");
									   if(!raw.empty())
										   count = static_cast<std::size_t>(cli::parse_int(raw));
								   }
								   auto summary = exec.show_finance(count);
								   if(!summary)
									   return {{"empty", true}, {"summary", nullptr}};
								   return {{"empty", false}, {"summary", finance_to_json(*summary)}};
							   });
			});

	// log / report finance / report employee (raw structured Event stream)
	svr.Get("/api/logs",
			[&](httplib::Request const &, httplib::Response &res)
			{
				detail::handle(res, mtx,
							   [&]() -> json
							   {
								   auto events = exec.get_log();
								   json arr = json::array();
								   for(auto const &ev : events)
									   arr.push_back(event_to_json(ev, exec));
								   return {{"events", std::move(arr)}};
							   });
			});
}
} // namespace reverSilly::Bookstore::web
