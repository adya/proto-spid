#pragma once

namespace protospid
{
	/// An empty input. Head of a pipeline.
	struct no_input
	{};

	/// A stage that takes no input and outputs the value it holds.
	template <class T>
	struct just
	{
		T value;

		template <class Context>
		T operator()(no_input, Context&) const
		{
			return value;
		}
	};

	template <class T>
	just(T&&) -> just<T>;
}
