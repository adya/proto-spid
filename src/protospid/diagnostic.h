#pragma once
#include "protospid/lexer.h"
#include "protospid/parser.h"

namespace protospid
{
	/// A pipeline diagnostic.
	///
	/// Emit a diagnostic by calling the relevant builder; never construct one with a raw message string.
	struct diagnostic
	{
		enum class severity : std::uint8_t
		{
			error,
			warning
		};

		enum class code : std::uint16_t
		{
			preprocessor_unknown_directive,
			preprocessor_unexpected_endif,
			preprocessor_unexpected_else,
			preprocessor_unterminated_if,
			preprocessor_expected_condition,
			preprocessor_unknown_function,
			preprocessor_expected_argument,
			preprocessor_unclosed_function,
			preprocessor_unbalanced_paren,
			preprocessor_absolute_path_not_allowed,
			preprocessor_path_traversal_not_allowed,
			preprocessor_path_not_allowed,
			preprocessor_invalid_active_argument,
			preprocessor_ambiguous_config,         // warning
			preprocessor_plugins_txt_unavailable,  // warning
			preprocessor_function_error,
			preprocessor_trailing_text,  // warning

			parser_unknown_character,
			parser_invalid_number,
			parser_invalid_form_ref,
			parser_invalid_ref,
			parser_unclosed_bracket,
			parser_stray_bracket,
			parser_mismatched_bracket,
			parser_extra_equal,
			parser_declaration_start,
			parser_unexpected_content,
			parser_misplaced_annotation,

			loader_file_unreadable,
			loader_folder_unreadable,

			pipeline_stage_failed,

			syntax_unknown_declaration,
			syntax_wrong_header,
			syntax_unexpected,
			syntax_missing_operand,
			syntax_empty_item,
			syntax_unknown_function,
			syntax_argument_count,
			syntax_chained_comparison,
			syntax_not_comparable,
			syntax_needs_comparison,
			syntax_unused_math,
			syntax_logic_in_math,
			syntax_empty_expansion,
			syntax_expansion_not_allowed,
			syntax_expansion_content,
			syntax_expansion_nesting,
			syntax_not_repeatable,
			syntax_wrong_modifier,
			syntax_bare_function,
			syntax_not_a_condition,
			syntax_ambiguous_term,  // warning
			syntax_unbracketed_not,  // warning

			record_expected_primary,
			record_duplicate_line,
			record_foreign_line,
			record_exclusive_line,
			record_unknown_annotation,
			record_missing_value,
			record_invalid_value,

			/// Codes of a mod start here, see `mod_code`.
			first_mod_code = 1000,
		};

		/// The code of a mod's own diagnostic, from the mod's enum of codes.
		template <class E>
			requires std::is_enum_v<E>
		static constexpr code mod_code(E e) noexcept
		{
			return static_cast<code>(static_cast<std::uint16_t>(code::first_mod_code) + static_cast<std::uint16_t>(e));
		}

		code                    code_{};
		severity                severity_{ severity::error };
		std::string             message{};
		lexer::location         location{};
		std::vector<diagnostic> children{};

		/// Line 0 is no location: the diagnostic is about a file or a folder, not about a place in it.
		bool has_location() const noexcept { return location.line() != 0; }

		/// The reverse of `mod_code`: the mod's code, or `nullopt` for one of the pipeline's own diagnostics.
		template <class E>
			requires std::is_enum_v<E>
		std::optional<E> mod_code_as() const noexcept
		{
			if (code_ < code::first_mod_code)
				return std::nullopt;
			return static_cast<E>(static_cast<std::uint16_t>(code_) - static_cast<std::uint16_t>(code::first_mod_code));
		}

		static diagnostic preprocessor_unknown_directive(const lexer::token& tok);
		static diagnostic preprocessor_unexpected_endif(const lexer::token& tok);
		static diagnostic preprocessor_unexpected_else(const lexer::token& tok);
		static diagnostic preprocessor_unterminated_if(const lexer::token& tok);
		static diagnostic preprocessor_expected_condition(const lexer::token& tok);
		static diagnostic preprocessor_unknown_function(std::string_view expected, const lexer::token& tok);
		static diagnostic preprocessor_expected_argument(std::string_view function, const lexer::token& tok);
		static diagnostic preprocessor_unclosed_function(std::string_view function, const lexer::token& tok);
		static diagnostic preprocessor_unbalanced_paren(const lexer::token& tok);
		static diagnostic preprocessor_absolute_path_not_allowed(std::string_view arg, const lexer::token& tok);
		static diagnostic preprocessor_path_traversal_not_allowed(std::string_view arg, const lexer::token& tok);
		static diagnostic preprocessor_path_not_allowed(std::string_view arg, const lexer::token& tok);
		static diagnostic preprocessor_invalid_active_argument(std::string_view arg, std::string_view expected, const lexer::token& tok);
		static diagnostic preprocessor_function_error(std::string_view function, std::string_view message, const lexer::token& tok);

		static diagnostic preprocessor_trailing_text(std::string_view directive, const lexer::token& tok);
		static diagnostic preprocessor_ambiguous_config(std::string_view picked, const std::vector<std::string>& candidates, std::string_view silencer, const lexer::token& tok);
		static diagnostic preprocessor_plugins_txt_unavailable(const lexer::token& tok);

		static diagnostic parser_unknown_character(const lexer::token& tok);
		static diagnostic parser_invalid_number(std::string_view reason, const lexer::token& tok);
		static diagnostic parser_invalid_form_ref(std::string_view reason, const lexer::token& tok);
		static diagnostic parser_invalid_ref(std::string_view reason, const lexer::token& tok);
		static diagnostic parser_invalid_ref(std::string_view reason, const parser::token& tok);
		static diagnostic parser_unclosed_bracket(const lexer::token& opener);
		static diagnostic parser_stray_bracket(const lexer::token& closer);
		static diagnostic parser_mismatched_bracket(const lexer::token& opener, const lexer::token& closer);
		static diagnostic parser_extra_equal(const lexer::token& equal);
		static diagnostic parser_declaration_start(const lexer::token& tok);
		static diagnostic parser_unexpected_content(const lexer::token& tok);
		static diagnostic parser_misplaced_annotation(const lexer::token& opener);

		static diagnostic loader_file_unreadable(std::string_view id, std::string_view reason);
		static diagnostic loader_folder_unreadable(std::string_view path, std::string_view reason);

		static diagnostic pipeline_stage_failed(std::string_view reason);

		static diagnostic syntax_unknown_declaration(std::string_view name, const lexer::location& at);
		static diagnostic syntax_wrong_header(std::string_view name, std::string_view expected, const lexer::location& at);
		static diagnostic syntax_unexpected(std::string_view text, const lexer::location& at);
		static diagnostic syntax_missing_operand(const lexer::location& at);
		static diagnostic syntax_empty_item(const lexer::location& at);
		static diagnostic syntax_unknown_function(std::string_view name, const lexer::location& at);
		static diagnostic syntax_argument_count(std::string_view name, std::string_view expected, std::size_t got, const lexer::location& at);
		static diagnostic syntax_chained_comparison(const lexer::location& at);
		static diagnostic syntax_not_comparable(std::string_view name, const lexer::location& at);
		static diagnostic syntax_equality_only(std::string_view name, const lexer::location& at);
		static diagnostic syntax_needs_comparison(std::string_view name, const lexer::location& at);
		static diagnostic syntax_unused_math(const lexer::location& at);
		static diagnostic syntax_logic_in_math(const lexer::location& at);
		static diagnostic syntax_empty_expansion(const lexer::location& at);
		static diagnostic syntax_expansion_not_allowed(std::string_view reason, const lexer::location& at);
		static diagnostic syntax_expansion_content(std::string_view reason, const lexer::location& at);
		static diagnostic syntax_expansion_nesting(const lexer::location& at);
		static diagnostic syntax_not_repeatable(std::string_view name, const lexer::location& at);
		static diagnostic syntax_wrong_modifier(std::string_view reason, const lexer::location& at);
		static diagnostic syntax_bare_function(std::string_view name, const lexer::location& at);
		static diagnostic syntax_not_a_condition(std::string_view text, const lexer::location& at);
		static diagnostic syntax_ambiguous_term(std::string_view name, const lexer::location& at);
		static diagnostic syntax_unbracketed_not(const lexer::location& at);

		static diagnostic record_expected_primary(const lexer::location& at);
		static diagnostic record_duplicate_line(const lexer::location& at);
		static diagnostic record_foreign_line(const lexer::location& at);
		static diagnostic record_exclusive_line(const lexer::location& at);
		static diagnostic record_unknown_annotation(std::string_view text, const lexer::location& at);
		static diagnostic record_missing_value(std::string message, const lexer::location& at);
		static diagnostic record_invalid_value(std::string message, const lexer::location& at);
	};

	/// One line of a rendered diagnostic, to be logged at the level of `severity`.
	struct rendered_line
	{
		diagnostic::severity severity;
		std::string          text;
	};

	/// The source lines of a file that diagnostics point at, by line number.
	using source_lines = std::map<line_number, std::string>;

	/// Renders a diagnostic as the lines to log:
	///
	///     <source line>
	///        ^
	///        <message>
	///
	/// The `^` and the message sit under the diagnostic's column. A diagnostic without a source line is a single line with the message.
	/// Every line starts with `indent`. The space before the `^` copies the tabs of the source line, so the column lines up whatever the tab width.
	/// Children follow, rendered the same way (a child without a location uses its parent's line).
	std::vector<rendered_line> render(const diagnostic&, const source_lines&, std::string_view indent = {});
}
