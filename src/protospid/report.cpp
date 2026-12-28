#include "protospid/report.h"

namespace protospid
{
	namespace
	{
		std::size_t count(const load_report& report, diagnostic::severity severity)
		{
			std::size_t total = std::ranges::count_if(report.general, [&](const diagnostic& d) { return d.severity_ == severity; });
			for (const auto& file : report.files)
				total += std::ranges::count_if(file.diagnostics, [&](const diagnostic& d) { return d.severity_ == severity; });
			return total;
		}

		void gather_lines(const diagnostic& d, std::vector<line_number>& lines)
		{
			if (d.has_location())
				lines.push_back(d.location.line());
			for (const auto& child : d.children)
				gather_lines(child, lines);
		}
	}

	source_lines file_report::read_source_lines() const
	{
		source_lines lines;

		std::vector<line_number> wanted;
		for (const auto& d : diagnostics)
			gather_lines(d, wanted);
		if (wanted.empty() || source.empty())
			return lines;

		std::ranges::sort(wanted);
		const auto last = std::ranges::unique(wanted);
		wanted.erase(last.begin(), last.end());

		std::ifstream stream(source, std::ios::binary);
		if (!stream)
			return lines;

		std::string content;
		line_number line = 1;
		auto        next = wanted.begin();
		while (next != wanted.end() && std::getline(stream, content)) {
			if (line == *next) {
				while (content.ends_with('\r'))
					content.pop_back();
				lines.emplace(line, content);
				++next;
			}
			++line;
		}
		return lines;
	}

	std::size_t load_report::errors() const
	{
		return count(*this, diagnostic::severity::error);
	}

	std::size_t load_report::warnings() const
	{
		return count(*this, diagnostic::severity::warning);
	}

	std::size_t load_report::skipped() const
	{
		return static_cast<std::size_t>(std::ranges::count_if(files, [](const file_report& f) { return f.skipped; }));
	}
}
