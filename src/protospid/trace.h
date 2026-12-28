#pragma once

namespace protospid
{
	enum class log_level
	{
		trace,
		debug,
		info,
		warning,
		error
	};

	/// Where the lines of a log go, one call per line.
	using log_sink = std::function<void(log_level, std::string_view)>;

	namespace detail
	{
		/// The name of `T` as the compiler spells it, without the `class`/`struct` keyword.
		template <class T>
		constexpr std::string_view type_name()
		{
			std::string_view name = __FUNCSIG__;
			name.remove_prefix(name.find("type_name<") + 10);
			name.remove_suffix(name.size() - name.rfind(">("));
			name.remove_prefix(name.find(' ') + 1);
			return name;
		}
	}

	/// What a stage may log while a pipeline is traced (a `log_sink` provided to the pipeline). Without a sink every call does nothing, formatting included.
	class trace_context
	{
	public:
		/// Whether a sink is attached. Check it before gathering anything expensive just to log it.
		bool tracing() const noexcept { return sink != nullptr; }

		template <class... Args>
		void trace(std::format_string<Args...> format, Args&&... args) const
		{
			if (sink)
				emit(log_level::trace, std::format(format, std::forward<Args>(args)...));
		}

		template <class... Args>
		void debug(std::format_string<Args...> format, Args&&... args) const
		{
			if (sink)
				emit(log_level::debug, std::format(format, std::forward<Args>(args)...));
		}

	protected:
		/// `prefix` starts every line, followed by ": ". It must outlive the context.
		explicit trace_context(const log_sink* sink, std::string_view prefix = {}) noexcept :
			sink(sink), prefix(prefix) {}

	private:
		void emit(log_level level, const std::string& text) const;

		const log_sink*  sink;
		std::string_view prefix;
	};
}
