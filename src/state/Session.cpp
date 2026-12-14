#include <algorithm>
#include <format>
#include <schema/records.hpp>
#include <state/Session.hpp>
#include <utility/error.hpp>

namespace reverSilly::Bookstore
{
void Session::push(UserId const &user, Privilege priv)
{
	stack.push_back({.user = user, .selected = std::nullopt, .privilege = priv});
}
void Session::pop()
{
	if(stack.empty())
		throw BusinessError{"logout while no logged in account"};
	stack.pop_back();
}
UserId Session::user() const
{
	if(stack.empty())
		return {};
	return stack.back().user;
}
Privilege Session::privilege() const
{
	if(stack.empty())
		return {};
	return stack.back().privilege;
}
std::optional<ObjectID> Session::selected() const
{
	if(stack.empty())
		return std::nullopt;
	return stack.back().selected;
}
void Session::select(ObjectID id)
{
	if(stack.empty())
		throw BusinessError{"select when no account logged in"};
	stack.back().selected = id;
}
bool Session::is_logged_in(UserId const &user) const
{
	return std::ranges::any_of(stack, [user](auto &i) { return i.user == user; });
}
void Session::require(Privilege priv) const
{
	if(!privilege().has(priv))
		throw BusinessError{
			std::format("have no privilege to do operation: required {}", priv.bits)};
}
void Session::clear()
{
	stack.clear();
}
} // namespace reverSilly::Bookstore