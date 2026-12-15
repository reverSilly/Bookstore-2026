#pragma once
#include <optional>
#include <ostream>
#include <schema/events.hpp>
#include <schema/records.hpp>
#include <span>

namespace reverSilly::Bookstore::cli
{
void render_books(std::ostream &os, std::span<Book const> books);
void render_finance(std::ostream &os, std::optional<FinancialPrefix> summary);

void render_report_finance(std::ostream &, std::span<Event const>);
void render_report_employee(std::ostream &, std::span<Event const>);
void render_log(std::ostream &, std::span<Event const>);
} // namespace reverSilly::Bookstore::cli