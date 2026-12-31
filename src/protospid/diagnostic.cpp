#include "protospid/diagnostic.h"

using diagnostic = protospid::diagnostic;

diagnostic diagnostic::preprocessor_unknown_directive(const protospid::lexer::token& tok)
{
	return { code::preprocessor_unknown_directive, severity::error,
		std::format("Unknown preprocessor directive '{}'", tok.value),
		tok.loc };
}

diagnostic diagnostic::preprocessor_unexpected_endif(const protospid::lexer::token& tok)
{
	return { code::preprocessor_unexpected_endif, severity::error,
		"'#endif' without a matching '#if'",
		tok.loc };
}

diagnostic diagnostic::preprocessor_unexpected_else(const protospid::lexer::token& tok)
{
	return { code::preprocessor_unexpected_else, severity::error,
		std::format("'{}' without a matching '#if' (or after '#else')", tok.value),
		tok.loc };
}

diagnostic diagnostic::preprocessor_unterminated_if(const protospid::lexer::token& tok)
{
	return { code::preprocessor_unterminated_if, severity::error,
		"'#if' without a matching '#endif'",
		tok.loc };
}

diagnostic diagnostic::preprocessor_expected_condition(const protospid::lexer::token& tok)
{
	return { code::preprocessor_expected_condition, severity::error,
		"Expected a condition after the directive",
		tok.loc };
}

diagnostic diagnostic::preprocessor_unknown_function(std::string_view expected, const protospid::lexer::token& tok)
{
	return { code::preprocessor_unknown_function, severity::error,
		std::format("Unknown preprocessor function '{}'; expected {}", tok.value, expected),
		tok.loc };
}

diagnostic diagnostic::preprocessor_expected_argument(std::string_view function, const protospid::lexer::token& tok)
{
	return { code::preprocessor_expected_argument, severity::error,
		std::format("Expected an argument inside '{}(...)'", function),
		tok.loc };
}

diagnostic diagnostic::preprocessor_unclosed_function(std::string_view function, const protospid::lexer::token& tok)
{
	return { code::preprocessor_unclosed_function, severity::error,
		std::format("Expected ')' to close '{}(...)'", function),
		tok.loc };
}

diagnostic diagnostic::preprocessor_unbalanced_paren(const protospid::lexer::token& tok)
{
	return { code::preprocessor_unbalanced_paren, severity::error,
		"Unbalanced parenthesis in preprocessor condition",
		tok.loc };
}

diagnostic diagnostic::preprocessor_absolute_path_not_allowed(std::string_view arg, const protospid::lexer::token& tok)
{
	return { code::preprocessor_absolute_path_not_allowed, severity::error,
		std::format("Absolute paths are not allowed in exists(): '{}'", arg),
		tok.loc };
}

diagnostic diagnostic::preprocessor_path_traversal_not_allowed(std::string_view arg, const protospid::lexer::token& tok)
{
	return { code::preprocessor_path_traversal_not_allowed, severity::error,
		std::format("Path traversal ('..') is not allowed in exists(): '{}'", arg),
		tok.loc };
}

diagnostic diagnostic::preprocessor_path_not_allowed(std::string_view arg, const protospid::lexer::token& tok)
{
	return { code::preprocessor_path_not_allowed, severity::error,
		std::format("Paths are not allowed in active(): '{}'; expected a plain file name (e.g. 'MyMod.esp')", arg),
		tok.loc };
}

diagnostic diagnostic::preprocessor_invalid_active_argument(std::string_view arg, std::string_view expected, const protospid::lexer::token& tok)
{
	return { code::preprocessor_invalid_active_argument, severity::error,
		std::format("active() expects {}, got '{}'", expected, arg),
		tok.loc };
}

diagnostic diagnostic::preprocessor_ambiguous_config(std::string_view picked, const std::vector<std::string>& candidates, std::string_view silencer, const protospid::lexer::token& tok)
{
	const auto disambiguated = [](std::string_view path) {
		return path.find('/') == std::string_view::npos ? std::format("./{}", path) : std::string(path);
	};

	std::string options;
	for (const auto& c : candidates) {
		if (!options.empty())
			options += ", ";
		options += disambiguated(c);
	}

	return { code::preprocessor_ambiguous_config, severity::warning,
		std::format("Ambiguous config file: '{}' (closest to the root) will be used. To target a specific one use: {}. To match any and silence this warning use '{}'.",
			disambiguated(picked), options, silencer),
		tok.loc };
}

diagnostic diagnostic::preprocessor_plugins_txt_unavailable(const protospid::lexer::token& tok)
{
	return { code::preprocessor_plugins_txt_unavailable, severity::warning,
		std::format("'plugins.txt' could not be read; {}() checks for plugins are assumed to pass.", tok.value),
		tok.loc };
}

diagnostic diagnostic::preprocessor_function_error(std::string_view function, std::string_view message, const protospid::lexer::token& tok)
{
	return { code::preprocessor_function_error, severity::error,
		std::format("{}(): {}", function, message),
		tok.loc };
}

diagnostic diagnostic::preprocessor_trailing_text(std::string_view directive, const protospid::lexer::token& tok)
{
	const auto hint = directive == "#else"sv && tok.value == "if"sv ? " Did you mean '#elseif'?"sv : ""sv;
	return { code::preprocessor_trailing_text, severity::warning,
		std::format("'{}' after '{}' is ignored; nothing may follow it on the same line.{}", tok.value, directive, hint),
		tok.loc };
}

diagnostic diagnostic::parser_unknown_character(const protospid::lexer::token& tok)
{
	return { code::parser_unknown_character, severity::error,
		std::format("Unexpected character '{}'; put it in quotes to use it as text", tok.value),
		tok.loc };
}

diagnostic diagnostic::parser_invalid_number(std::string_view reason, const protospid::lexer::token& tok)
{
	return { code::parser_invalid_number, severity::error,
		std::format("Invalid number '{}': {}", tok.value, reason),
		tok.loc };
}

diagnostic diagnostic::parser_invalid_form_ref(std::string_view reason, const protospid::lexer::token& tok)
{
	return { code::parser_invalid_form_ref, severity::error,
		std::format("Invalid form reference: {}", reason),
		tok.loc };
}

diagnostic diagnostic::parser_invalid_ref(std::string_view reason, const protospid::lexer::token& tok)
{
	return { code::parser_invalid_ref, severity::error,
		std::format("Invalid reference: {}", reason),
		tok.loc };
}

diagnostic diagnostic::parser_invalid_ref(std::string_view reason, const protospid::parser::token& tok)
{
	return { code::parser_invalid_ref, severity::error,
		std::format("Invalid reference: {}", reason),
		tok.loc() };
}

namespace
{
	std::string_view closer_of(const protospid::lexer::token& opener)
	{
		using type = protospid::lexer::token;
		return opener.type_ == type::l_paren ? ")"sv : opener.type_ == type::l_brace ? "}"sv :
		                                                                               "]"sv;
	}

	std::string_view opener_of(const protospid::lexer::token& closer)
	{
		using type = protospid::lexer::token;
		return closer.type_ == type::r_paren ? "("sv : closer.type_ == type::r_brace ? "{"sv :
		                                                                               "["sv;
	}
}

diagnostic diagnostic::parser_unclosed_bracket(const protospid::lexer::token& opener)
{
	return { code::parser_unclosed_bracket, severity::error,
		std::format("Expected '{}' to close this '{}'", closer_of(opener), opener.value),
		opener.loc };
}

diagnostic diagnostic::parser_stray_bracket(const protospid::lexer::token& closer)
{
	return { code::parser_stray_bracket, severity::error,
		std::format("'{}' has no matching '{}'", closer.value, opener_of(closer)),
		closer.loc };
}

diagnostic diagnostic::parser_mismatched_bracket(const protospid::lexer::token& opener, const protospid::lexer::token& closer)
{
	return { code::parser_mismatched_bracket, severity::error,
		std::format("'{}' is closed by '{}' (line {}): expected '{}'", opener.value, closer.value, closer.loc.line(), closer_of(opener)),
		opener.loc };
}

diagnostic diagnostic::parser_extra_equal(const protospid::lexer::token& equal)
{
	return { code::parser_extra_equal, severity::error,
		"A declaration has a single '='; put it in quotes to use it as text",
		equal.loc };
}

diagnostic diagnostic::parser_declaration_start(const protospid::lexer::token& tok)
{
	return { code::parser_declaration_start, severity::error,
		std::format("A declaration must start on its own line: '{}' follows the closing bracket of the one before it", tok.value),
		tok.loc };
}

diagnostic diagnostic::parser_unexpected_content(const protospid::lexer::token& tok)
{
	return { code::parser_unexpected_content, severity::error,
		std::format("Unexpected '{}': every entry is written as 'X = Y'", tok.value),
		tok.loc };
}

diagnostic diagnostic::parser_misplaced_annotation(const protospid::lexer::token& opener)
{
	return { code::parser_misplaced_annotation, severity::error,
		"'[...]' is an annotation, it can't be inside a declaration or another annotation; an expansion is written '{...}'",
		opener.loc };
}

diagnostic diagnostic::loader_file_unreadable(std::string_view id, std::string_view reason)
{
	return { code::loader_file_unreadable, severity::error,
		std::format("Could not read '{}': {}", id, reason), lexer::location{ 0, 0, 0 } };
}

diagnostic diagnostic::loader_folder_unreadable(std::string_view path, std::string_view reason)
{
	return { code::loader_folder_unreadable, severity::error,
		std::format("Could not read folder '{}': {}", path, reason), lexer::location{ 0, 0, 0 } };
}

diagnostic diagnostic::pipeline_stage_failed(std::string_view reason)
{
	return { code::pipeline_stage_failed, severity::error,
		std::format("An all-files stage failed: {}", reason), lexer::location{ 0, 0, 0 } };
}

diagnostic diagnostic::syntax_unknown_declaration(std::string_view name, const protospid::lexer::location& at)
{
	return { code::syntax_unknown_declaration, severity::error,
		std::format("Unknown key '{}'", name), at };
}

diagnostic diagnostic::syntax_wrong_header(std::string_view name, std::string_view expected, const protospid::lexer::location& at)
{
	return { code::syntax_wrong_header, severity::error,
		std::format("'{}' {}", name, expected), at };
}

diagnostic diagnostic::syntax_unexpected(std::string_view text, const protospid::lexer::location& at)
{
	return { code::syntax_unexpected, severity::error,
		std::format("Unexpected '{}'", text), at };
}

diagnostic diagnostic::syntax_missing_operand(const protospid::lexer::location& at)
{
	return { code::syntax_missing_operand, severity::error,
		"Expected a value here", at };
}

diagnostic diagnostic::syntax_empty_item(const protospid::lexer::location& at)
{
	return { code::syntax_empty_item, severity::error,
		"Empty item in a list", at };
}

diagnostic diagnostic::syntax_unknown_function(std::string_view name, const protospid::lexer::location& at)
{
	return { code::syntax_unknown_function, severity::error,
		std::format("Unknown function '{}'", name), at };
}

diagnostic diagnostic::syntax_argument_count(std::string_view name, std::string_view expected, std::size_t got, const protospid::lexer::location& at)
{
	return { code::syntax_argument_count, severity::error,
		std::format("'{}' takes {} argument(s), got {}", name, expected, got), at };
}

diagnostic diagnostic::syntax_chained_comparison(const protospid::lexer::location& at)
{
	return { code::syntax_chained_comparison, severity::error,
		"Comparisons can't be chained; join two of them with '&'", at };
}

diagnostic diagnostic::syntax_not_comparable(std::string_view name, const protospid::lexer::location& at)
{
	return { code::syntax_not_comparable, severity::error,
		std::format("'{}' can't be compared or used in math", name), at };
}

diagnostic diagnostic::syntax_equality_only(std::string_view name, const protospid::lexer::location& at)
{
	return { code::syntax_not_comparable, severity::error,
		std::format("'{}' can only be compared with '=='", name), at };
}

diagnostic diagnostic::syntax_needs_comparison(std::string_view name, const protospid::lexer::location& at)
{
	return { code::syntax_needs_comparison, severity::error,
		std::format("'{}' needs a comparison, such as '{}(...) == 1'", name, name), at };
}

diagnostic diagnostic::syntax_unused_math(const protospid::lexer::location& at)
{
	return { code::syntax_unused_math, severity::error,
		"A number is not a condition; compare it with something", at };
}

diagnostic diagnostic::syntax_logic_in_math(const protospid::lexer::location& at)
{
	return { code::syntax_logic_in_math, severity::error,
		"A condition can't be compared or used in math", at };
}

diagnostic diagnostic::syntax_empty_expansion(const protospid::lexer::location& at)
{
	return { code::syntax_empty_expansion, severity::error,
		"Empty expansion", at };
}

diagnostic diagnostic::syntax_expansion_not_allowed(std::string_view reason, const protospid::lexer::location& at)
{
	return { code::syntax_expansion_not_allowed, severity::error,
		std::format("Nothing can be expanded here: {}", reason), at };
}

diagnostic diagnostic::syntax_expansion_content(std::string_view reason, const protospid::lexer::location& at)
{
	return { code::syntax_expansion_content, severity::error,
		std::format("Can't be in this expansion: {}", reason), at };
}

diagnostic diagnostic::syntax_expansion_nesting(const protospid::lexer::location& at)
{
	return { code::syntax_expansion_nesting, severity::error,
		"Only a name with its own '{...}' can be nested in an expansion", at };
}

diagnostic diagnostic::syntax_not_repeatable(std::string_view name, const protospid::lexer::location& at)
{
	return { code::syntax_not_repeatable, severity::error,
		std::format("'{}' can't be repeated, so it can't come from an expansion", name), at };
}

diagnostic diagnostic::syntax_bare_function(std::string_view name, const protospid::lexer::location& at)
{
	return { code::syntax_bare_function, severity::error,
		std::format("'{}' is a function: write its arguments in '()' right after the name", name), at };
}

diagnostic diagnostic::syntax_not_a_condition(std::string_view text, const protospid::lexer::location& at)
{
	return { code::syntax_not_a_condition, severity::error,
		std::format("'{}' is not a condition", text), at };
}

diagnostic diagnostic::syntax_ambiguous_term(std::string_view name, const protospid::lexer::location& at)
{
	return { code::syntax_ambiguous_term, severity::warning,
		std::format("'{}' is also a function; quote it to mean the name, or add '()' to call the function", name), at };
}

diagnostic diagnostic::syntax_unbracketed_not(const protospid::lexer::location& at)
{
	return { code::syntax_unbracketed_not, severity::warning,
		"'-' here is \"not\" of the whole comparison; write it as '-(...)' to make that clear", at };
}

diagnostic diagnostic::syntax_wrong_modifier(std::string_view reason, const protospid::lexer::location& at)
{
	return { code::syntax_wrong_modifier, severity::error, std::string{ reason }, at };
}

diagnostic diagnostic::record_expected_primary(const protospid::lexer::location& at)
{
	return { code::record_expected_primary, severity::error,
		"This line has no record: the line that starts one has to come first", at };
}

diagnostic diagnostic::record_duplicate_line(const protospid::lexer::location& at)
{
	return { code::record_duplicate_line, severity::error,
		"This is already set in this record", at };
}

diagnostic diagnostic::record_foreign_line(const protospid::lexer::location& at)
{
	return { code::record_foreign_line, severity::error,
		"This line doesn't belong to this record", at };
}

diagnostic diagnostic::record_exclusive_line(const protospid::lexer::location& at)
{
	return { code::record_exclusive_line, severity::error,
		"This can't be used together with a line before it", at };
}

diagnostic diagnostic::record_unknown_annotation(std::string_view text, const protospid::lexer::location& at)
{
	return { code::record_unknown_annotation, severity::error,
		std::format("Unknown annotation '{}'", text), at };
}

diagnostic diagnostic::record_missing_value(std::string message, const protospid::lexer::location& at)
{
	return { code::record_missing_value, severity::error,
		std::move(message), at };
}

diagnostic diagnostic::record_invalid_value(std::string message, const protospid::lexer::location& at)
{
	return { code::record_invalid_value, severity::error,
		std::move(message), at };
}

namespace protospid
{
	namespace
	{
		void render_into(std::vector<rendered_line>& out, const diagnostic& d, const source_lines& lines, std::string_view indent, std::string_view parent_source)
		{
			std::string_view source = parent_source;
			if (d.has_location()) {
				const auto it = lines.find(d.location.line());
				source = it != lines.end() ? std::string_view{ it->second } : std::string_view{};
			}

			if (source.empty()) {
				out.push_back({ d.severity_, std::format("{}{}", indent, d.message) });
			} else {
				const column_index column = d.location.col() > 0 ? d.location.col() - 1 : 0;

				assert(column <= source.size());

				std::string padding;
				for (column_index i = 0; i < column; ++i)
					padding += source[i] == '\t' ? '\t' : ' ';

				out.push_back({ d.severity_, std::format("{}{}", indent, source) });
				out.push_back({ d.severity_, std::format("{}{}^", indent, padding) });
				out.push_back({ d.severity_, std::format("{}{}{}", indent, padding, d.message) });
			}

			for (const auto& child : d.children)
				render_into(out, child, lines, indent, source);
		}
	}

	std::vector<rendered_line> render(const diagnostic& d, const source_lines& lines, std::string_view indent)
	{
		std::vector<rendered_line> rendered;
		render_into(rendered, d, lines, indent, {});
		return rendered;
	}
}
