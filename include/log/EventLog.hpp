#pragma once
#include <cstddef>
#include <schema/events.hpp>
#include <storage/MemoryRiver.hpp>

namespace reverSilly::Bookstore
{
struct EventLog
{
	MemoryRiver<Event> data;

	std::size_t push_back(Event e)
	{
		e.id = size();
		return data.push_back(e);
	}
	void flush()
	{
		data.flush();
	}
	Event operator[](std::size_t i)
	{
		return data[i];
	}
	std::size_t size() const
	{
		return data.size;
	}
};
} // namespace reverSilly::Bookstore