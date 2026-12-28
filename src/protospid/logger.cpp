#include "protospid/logger.h"

namespace protospid
{
	namespace
	{
		void write(const log_sink& sink, const diagnostic& d, const source_lines& lines, std::string_view indent)
		{
			for (const auto& line : render(d, lines, indent)) {
				sink(line.severity == diagnostic::severity::error ? log_level::error : log_level::warning, line.text);
			}
		}
	}

	void log(const load_report& report, const log_sink& sink, bool show_source)
	{
		const auto info = [&](std::string_view text) { sink(log_level::info, text); };

		info(std::format("{:*^50}", " CONFIGS "));

		for (const auto& d : report.general)
			write(sink, d, {}, "\t");

		if (report.files.empty()) {
			if (report.general.empty())
				info("No config files found.");
		} else {
			info(std::format("{} config file(s) found", report.files.size()));
		}

		for (const auto& file : report.files) {
			info(std::format("\t{}", file.id));

			for (const auto& note : file.notes)
				info(std::format("\t\t{}", note));

			const auto lines = show_source ? file.read_source_lines() : source_lines{};
			for (const auto& d : file.diagnostics)
				write(sink, d, lines, "\t\t");

			if (file.skipped)
				sink(log_level::warning, "\t\tSKIPPED: the file is ignored because of the error above.");
		}

		for (const auto& line : report.summary)
			info(line);

		if (!report.files.empty() || !report.general.empty())
			info(std::format("{} error(s), {} warning(s), {} file(s) skipped.", report.errors(), report.warnings(), report.skipped()));
	}
}
