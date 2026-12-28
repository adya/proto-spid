#pragma once
#include <execution>
#include <numeric>

namespace protospid::executor
{
	/// Runs `work(0)` ... `work(count - 1)`. `work` doesn't throw.
	template <class T>
	concept strategy = requires(const T& e, std::size_t count, const std::function<void(std::size_t)>& work) { e(count, work); };

	/// One file after another, on the calling thread.
	struct serial
	{
		void operator()(std::size_t count, const std::function<void(std::size_t)>& work) const
		{
			for (std::size_t i = 0; i < count; ++i)
				work(i);
		}
	};

	/// Files at the same time. Stages must not share mutable state.
	struct parallel
	{
		void operator()(std::size_t count, const std::function<void(std::size_t)>& work) const
		{
			std::vector<std::size_t> indices(count);
			std::iota(indices.begin(), indices.end(), std::size_t{ 0 });
			std::for_each(std::execution::par, indices.begin(), indices.end(), work);
		}
	};
}
