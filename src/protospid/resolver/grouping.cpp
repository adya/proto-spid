#include "protospid/resolver/grouping.h"

#include "protospid/syntax.h"
#include "protospid/utils.h"

namespace protospid::detail
{
	head head_of(std::span<const parser::token> tokens)
	{
		head result{ tokens, {}, false };
		if (tokens.size() != 1)
			return result;

		const auto* function = tokens.front().as<parser::token::function>();
		const auto* word = function ? function->name->as<parser::token::word>() : tokens.front().as<parser::token::word>();
		if (word && !word->quoted)
			result.name = word->text;
		result.is_call = function != nullptr;
		return result;
	}

	namespace
	{
		using token = parser::token;

		struct match
		{
			std::size_t kind{};
			std::size_t line{};
		};

		class grouper
		{
		public:
			grouper(grouped_data& data, std::span<const kind_info> kinds, std::span<const modifier_info> modifiers, file_context& context) :
				data(data), kinds(kinds), modifiers(modifiers), context(context) {}

			void take(std::size_t index)
			{
				const auto& item = data.items[index];
				try {
					if (item.malformed)
						take_malformed(item);
					else if (item.is_annotation())
						take_annotation(index);
					else
						take_declaration(index);
				} catch (const diagnostic& error) {
					context.report(error);
					fail();
				}
			}

			/// Annotations with no declaration after them belong to the record before them.
			void finish()
			{
				if (pending.empty())
					return;
				if (!current) {
					context.report(diagnostic::record_expected_primary(data.items[pending.front()].loc()));
					return;
				}
				attach_pending();
			}

		private:
			grouped_data&                  data;
			std::span<const kind_info>     kinds;
			std::span<const modifier_info> modifiers;
			file_context&                  context;

			std::optional<std::size_t> current{};

			/// Annotations that wait for the line under them.
			std::vector<std::size_t> pending{};
			bool                     pending_broken{ false };

			raw_record& record() { return data.records[*current]; }

			void fail()
			{
				if (current)
					record().broken = true;
				pending.clear();
				pending_broken = false;
			}

			void start(std::size_t kind, location loc)
			{
				data.records.push_back({ kind, {}, std::exchange(pending_broken, false), loc });
				current = data.records.size() - 1;
			}

			bool has_primary_annotation() const
			{
				return std::ranges::any_of(kinds, [](const kind_info& k) {
					return std::ranges::any_of(k.lines, [](const line_info& l) { return l.annotation && l.primary; });
				});
			}

			void take_malformed(const parser::item& item)
			{
				// One that starts with `[` was meant to be an annotation.
				if (!item.text.starts_with('[')) {
					fail();
				} else if (has_primary_annotation()) {
					pending.clear();
					pending_broken = true;
					start(no_kind, item.loc());
				} else {
					pending.clear();
					pending_broken = true;
				}
			}

			std::optional<match> find_in(std::size_t kind, const head& written, bool annotation, bool literal) const
			{
				const auto lines = kinds[kind].lines;
				for (std::size_t i = 0; i < lines.size(); ++i) {
					if (lines[i].annotation == annotation && lines[i].literal == literal && lines[i].matches(written))
						return match{ kind, i };
				}
				return std::nullopt;
			}

			/// The line that takes `written`, of the current record's kind if it has one. Words and calls are tried first.
			std::optional<match> find(const head& written, bool annotation) const
			{
				for (const bool literal : { true, false }) {
					if (current && data.records[*current].kind != no_kind) {
						if (const auto found = find_in(data.records[*current].kind, written, annotation, literal))
							return found;
					}
					for (std::size_t kind = 0; kind < kinds.size(); ++kind) {
						if (const auto found = find_in(kind, written, annotation, literal))
							return found;
					}
				}
				return std::nullopt;
			}

			bool has_line(const raw_record& r, std::size_t line) const
			{
				return std::ranges::any_of(r.lines, [&](const raw_line& l) { return l.line == line; });
			}

			bool excluded(const raw_record& r, const line_info& added) const
			{
				for (const auto& existing : r.lines) {
					for (const auto& theirs : kinds[existing.kind].lines[existing.line].claims) {
						for (const auto& mine : added.claims) {
							if (mine.member == theirs.member && mine.alternative != theirs.alternative)
								return true;
						}
					}
				}
				return false;
			}

			bool can_take(const match& m) const
			{
				if (!current)
					return false;
				const auto& r = data.records[*current];
				const auto& line = kinds[m.kind].lines[m.line];
				return r.kind == m.kind && !has_line(r, m.line) && !excluded(r, line);
			}

			/// Adds the line to the current record, or reports why it can't.
			void add(const match& m, std::size_t item, std::optional<header_choice> choice = std::nullopt)
			{
				auto&       r = record();
				const auto& line = kinds[m.kind].lines[m.line];
				const auto& source = data.items[item];

				if (r.kind == no_kind) {
					r.lines.push_back({ item, m.kind, m.line, std::move(choice) });
					return;
				}
				if (r.kind != m.kind) {
					context.report(diagnostic::record_foreign_line(source.loc()));
					r.broken = true;
					return;
				}
				// A repeatable line, and each copy an expansion writes, may be there several times.
				if (!line.repeatable && has_line(r, m.line)) {
					context.report(diagnostic::record_duplicate_line(source.loc()));
					r.broken = true;
					return;
				}
				if (excluded(r, line)) {
					context.report(diagnostic::record_exclusive_line(source.loc()));
					r.broken = true;
					return;
				}
				r.lines.push_back({ item, m.kind, m.line, std::move(choice) });
			}

			void attach_pending()
			{
				for (const auto item : pending) {
					const auto written = head_of(data.items[item].contents);
					if (const auto found = find(written, true))
						add(*found, item);
				}
				pending.clear();
				if (std::exchange(pending_broken, false) && current)
					record().broken = true;
			}

			void take_annotation(std::size_t index)
			{
				const auto& item = data.items[index];
				const auto  found = find(head_of(item.contents), true);
				if (!found) {
					context.report(diagnostic::record_unknown_annotation(item.text, item.loc()));
					pending_broken = true;
					return;
				}

				if (!kinds[found->kind].lines[found->line].primary) {
					pending.push_back(index);
					return;
				}

				if (!can_take(*found))
					start(found->kind, item.loc());
				attach_pending();
				add(*found, index);
			}

			void take_declaration(std::size_t index)
			{
				const auto& item = data.items[index];
				const auto  sides = split(item);

				const auto written = head_of(sides.header);

				// A header a custom reader takes gets an expansion as it is written.
				const auto taken = find(written, false);
				if (!taken || kinds[taken->kind].lines[taken->line].literal) {
					if (auto choices = expand_header(sides.header, modifiers)) {
						take_choices(index, std::move(*choices));
						return;
					}
				}

				if (!taken)
					reject(sides.header);
				place(*taken, index, std::nullopt);
			}

			void take_choices(std::size_t index, std::vector<header_choice> choices)
			{
				std::vector<std::pair<match, header_choice>> found;
				for (auto& choice : choices) {
					const auto* word = choice.name.as<token::word>();
					const auto* function = choice.name.as<token::function>();
					if (function)
						word = function->name->as<token::word>();

					head written{ { &choice.name, 1 }, word && !word->quoted ? std::string_view{ word->text } : std::string_view{}, function != nullptr };
					const auto taken = find(written, false);
					if (!taken)
						reject({ &choice.name, 1 });
					if (!kinds[taken->kind].lines[taken->line].repeatable)
						throw diagnostic::syntax_not_repeatable(written.name, choice.name.loc());
					found.emplace_back(*taken, std::move(choice));
				}
				for (auto& [taken, choice] : found)
					place(taken, index, std::move(choice));
			}

			void place(const match& m, std::size_t index, std::optional<header_choice> choice)
			{
				const auto& item = data.items[index];
				if (kinds[m.kind].lines[m.line].primary && !can_take(m)) {
					start(m.kind, pending.empty() ? item.loc() : data.items[pending.front()].loc());
				} else if (!current) {
					context.report(diagnostic::record_expected_primary(item.loc()));
					pending.clear();
					pending_broken = false;
					return;
				}
				attach_pending();
				add(m, index, std::move(choice));
			}

			[[noreturn]] void reject(std::span<const token> header) const
			{
				std::vector<std::string_view> keywords;
				std::vector<std::string_view> calls;
				for (const auto& kind : kinds) {
					for (const auto& line : kind.lines) {
						if (!line.annotation)
							line.names(keywords, calls);
					}
				}
				reject_header(header, keywords, calls);
			}
		};
	}

	grouped_data group(parser::output parsed, std::span<const kind_info> kinds, std::span<const modifier_info> modifiers, file_context& context)
	{
		grouped_data data{ std::move(parsed.items), std::move(parsed.lines), {} };

		grouper builder{ data, kinds, modifiers, context };
		for (std::size_t i = 0; i < data.items.size(); ++i)
			builder.take(i);
		builder.finish();
		return data;
	}
}
