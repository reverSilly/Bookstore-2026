#pragma once

#include <cstdint>
#include <executor/Executor.hpp>
#include <schema/records.hpp>
#include <span>
#include <string_view>
#include <vector>

namespace reverSilly::Bookstore::cli
{
std::vector<std::string_view> tokenize(std::string_view line);
UserId parse_userid(std::string_view);
Password parse_password(std::string_view);
Username parse_username(std::string_view);
ISBN parse_isbn(std::string_view);
Privilege parse_privilege(std::string_view);
std::int64_t parse_int(std::string_view);
Money parse_money(std::string_view);

Executor::BookFilter parse_book_filter(std::string_view);
Executor::BookPatch parse_book_patch(std::span<std::string_view const>);
} // namespace reverSilly::Bookstore::cli