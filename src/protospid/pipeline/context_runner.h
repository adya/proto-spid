#pragma once
#include "protospid/pipeline/plan.h"

namespace protospid::detail
{
	/// Runs in a context it was given, in the scope of that context, and never leaves it.
	template <class Context>
	class context_runner
	{
	public:
		static constexpr bool advances = false;

		explicit context_runner(Context& context) :
			where_(&context) {}

		/// Runs the stages and returns what the last one returned. What a stage throws is not caught.
		template <class Scope, class Plan>
		decltype(auto) run(Plan& plan) const
		{
			return plan.template get<Scope>()(no_input{}, *where_);
		}

	private:
		Context* where_;
	};
}
