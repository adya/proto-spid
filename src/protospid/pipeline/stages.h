#pragma once
#include "protospid/trace.h"

namespace protospid::detail
{
	template <class T>
	struct pass_through
	{
		template <class Context>
		T operator()(T in, Context&) const
		{
			return in;
		}
	};

	/// The stages of one scope, run one after another.
	template <class Context, class In, class Out = In, class Fn = pass_through<In>>
	class stages
	{
	public:
		using context_type = Context;
		using input = In;
		using output = Out;

		explicit stages(Fn fn = {}) :
			fn(std::move(fn)) {}

		/// `name` is what the trace calls the stage.
		template <class Stage>
			requires std::invocable<const Stage&, Out, Context&>
		auto then(std::string name, Stage stage) &&
		{
			using next = std::invoke_result_t<const Stage&, Out, Context&>;
			auto chained = [previous = std::move(fn), stage = std::move(stage), name = std::move(name)](In in, Context& context) -> next {
				Out&& input = previous(std::forward<In>(in), context);
				context.trace("{} begin", name);
				next output = stage(std::forward<Out>(input), context);
				context.trace("{} end", name);
				return output;
			};
			return stages<Context, In, next, decltype(chained)>{ std::move(chained) };
		}

		/// A stage traced by the name of its type.
		template <class Stage>
			requires std::invocable<const Stage&, Out, Context&>
		auto then(Stage stage) &&
		{
			return std::move(*this).then(std::string{ type_name<Stage>() }, std::move(stage));
		}

		Out operator()(In in, Context& context) const
		{
			return fn(std::forward<In>(in), context);
		}

	private:
		Fn fn;
	};
}
