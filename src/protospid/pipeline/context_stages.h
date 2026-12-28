#pragma once
#include "protospid/context_values.h"
#include "protospid/pipeline/stages.h"
#include "protospid/type_list.h"

namespace protospid::detail
{
	/// A stage that sets a value in its context and passes its input on.
	template <class T>
	struct set_value
	{
		T value;

		template <class In, std::derived_from<context_values> Context>
		In operator()(In in, Context& context) const
		{
			context.template set<T>(value);
			return in;
		}
	};

	/// A stage that removes a value from its context and passes its input on.
	template <class T>
	struct erase_value
	{
		template <class In, std::derived_from<context_values> Context>
		In operator()(In in, Context& context) const
		{
			context.template erase<T>();
			return in;
		}
	};

	/// A stage that edits a value in its context and passes its input on.
	template <class T, class Edit>
	struct edit_value
	{
		Edit edit;

		template <class In, std::derived_from<context_values> Context>
		In operator()(In in, Context& context) const
		{
			context.template edit<T>(edit);
			return in;
		}
	};

	/// A stage that edits a value in its context from its input and passes the input on.
	template <class T, class Edit>
	struct edit_value_from
	{
		Edit edit;

		template <class In, std::derived_from<context_values> Context>
		In operator()(In in, Context& context) const
		{
			context.template edit<T>([&](T& value) { edit(value, std::as_const(in)); });
			return in;
		}
	};
}
