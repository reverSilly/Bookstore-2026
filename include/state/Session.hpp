#pragma once
#include <optional>
#include <schema/records.hpp>
#include <vector>

namespace reverSilly::Bookstore
{
struct Session
{
	struct Frame
	{
		UserId user;
		std::optional<ObjectID> selected;
		Privilege privilege; // second source of truth!
	};
	std::vector<Frame> stack;
	void push(UserId const &user, Privilege priv);
	void pop();
	UserId user() const;
	Privilege privilege() const;
	std::optional<ObjectID> selected() const;
	void select(ObjectID);
	bool is_logged_in(UserId const &) const;
	void require(Privilege priv) const;
	void clear();
};
} // namespace reverSilly::Bookstore