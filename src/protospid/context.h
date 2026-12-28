#pragma once
#include "protospid/context_values.h"
#include "protospid/report.h"
#include "protospid/trace.h"

namespace protospid
{
	/// What a per-file stage may do besides returning its output. It only touches its own file's report.
	class file_context : public trace_context, public context_values
	{
	public:
		explicit file_context(file_report& report, const log_sink* sink = nullptr) :
			trace_context(sink, report.id), target(report) {}

		std::string_view id() const noexcept { return target.id; }

		void report(diagnostic d) { target.diagnostics.push_back(std::move(d)); }
		void note(std::string line) { target.notes.push_back(std::move(line)); }

		/// Keeps `text` until the file's stages are done and returns a view of it, which the stages after can read.
		std::string_view keep(std::string text)
		{
			kept.push_back(std::move(text));
			return kept.back();
		}

	private:
		file_report&            target;
		std::deque<std::string> kept{};
	};

	/// What a per-item stage may do: everything a `file_context` allows, and it knows the item it runs on and its place in the list.
	template <identifiable Item>
	class item_context : public file_context
	{
	public:
		item_context(file_report& report, const Item& item, std::size_t index, const log_sink* sink = nullptr) :
			file_context(report, sink), current(&item), position(index) {}

		const Item& item() const noexcept { return *current; }

		/// The index in the list the list stages made, which is also the index in `load_report::files`.
		std::size_t index() const noexcept { return position; }

	private:
		const Item* current;
		std::size_t position;
	};

	/// What a stage over the list of files or over all files may do.
	class run_context : public trace_context, public context_values
	{
	public:
		explicit run_context(load_report& report, const log_sink* sink = nullptr) :
			trace_context(sink), target(report) {}

		void report(std::size_t file_index, diagnostic d) { target.files.at(file_index).diagnostics.push_back(std::move(d)); }
		void report(diagnostic d) { target.general.push_back(std::move(d)); }
		void note(std::size_t file_index, std::string line) { target.files.at(file_index).notes.push_back(std::move(line)); }
		void summary(std::string line) { target.summary.push_back(std::move(line)); }

	private:
		load_report& target;
	};

	/// What a stage over the list of files may do.
	class list_context : public run_context
	{
	public:
		using run_context::run_context;
	};

	/// What an all-files stage may do.
	class merged_context : public run_context
	{
	public:
		using run_context::run_context;
	};

	/// What a report stage may do.
	class report_context : public trace_context, public context_values
	{
	public:
		explicit report_context(load_report& report, const log_sink* sink = nullptr) :
			trace_context(sink), target(report) {}

		const load_report& read_report() const noexcept { return target; }

		void report(diagnostic d) { target.general.push_back(std::move(d)); }
		void summary(std::string line) { target.summary.push_back(std::move(line)); }

	private:
		load_report& target;
	};
}
