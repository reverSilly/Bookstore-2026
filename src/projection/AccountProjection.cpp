#include <projection/AccountProjection.hpp>
#include <projection/projection.hpp>
#include <schema/records.hpp>
#include <storage/FileHashMap.hpp>
#include <utility/error.hpp>
#include <utility/overloaded.hpp>
#include <variant>

namespace reverSilly::Bookstore
{
void AccountProjection::apply(Event const &e)
{
	std::visit(overloaded{[this](Event::AccountCreate const &e)
						  {
							  ensure(data.insert(e.account.userid, e.account).first,
									 "create account already exist");
						  },
						  [this](Event::AccountModify const &e)
						  {
							  ensure(e.before.userid == e.after.userid, "user id changed");
							  ensure(data.assign(e.after.userid, e.after),
									 "modify account not exist");
						  },
						  [this](Event::AccountDelete const &e)
						  { ensure(data.erase(data.find(e.userid)), "delete account not exist"); },
						  [](auto &&) {}},
			   e.payload);
}
void AccountProjection::clear()
{
	data.clear();
}
void AccountProjection::flush()
{
	data.flush();
}
} // namespace reverSilly::Bookstore