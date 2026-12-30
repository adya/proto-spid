#pragma once
#include "protospid/lexer.h"

namespace protospid
{
	class file_context;

	/// Turns the lexer's tokens into declarations (`header = body`) and annotations (`[...]`).
	struct parser
	{
		struct options
		{
			/// Compared case-insensitively.
			std::vector<std::string> plugin_extensions{ ".esp", ".esm", ".esl" };

			/// A failed plugin after a valid hex ID is not an error: the `form_ref` has no owner and the `~` and the tokens after it pass through.
			bool lenient_plugins{ false };

			std::string extensions() const
			{
				std::string joined;
				for (const auto& extension : plugin_extensions) {
					if (!joined.empty())
						joined += ", ";
					joined += extension;
				}
				return joined;
			}
		};

		struct token
		{
			struct word
			{
				/// Unescaped.
				std::string text;

				bool quoted;

				/// Passed through from the lexer.
				bool special_chars;

				/// Set when the text of a bare word is all hex digits and fits 32 bits.
				std::optional<std::uint32_t> hex_value;
			};

			struct number
			{
				/// An `int64` for integers, a `double` for decimals.
				std::variant<std::int64_t, double> value;

				bool is_integer() const noexcept
				{
					return std::holds_alternative<std::int64_t>(value);
				}
			};

			struct plugin
			{
				/// Full name with the extension, quoted pieces unescaped and joined.
				std::string name;

				/// Any piece of the name was quoted.
				bool quoted;

				/// Where the name starts.
				location loc{};

				std::string_view extension() const noexcept
				{
					const auto dot = name.rfind('.');
					return dot == std::string::npos ? std::string_view{} : std::string_view{ name }.substr(dot);
				}
			};

			struct form_ref
			{
				std::uint32_t id;

				/// Empty for a bare `0x…`, or for the lenient marker (`options::lenient_plugins`).
				std::optional<plugin> owner;
			};

			/// `$name`, optionally `$name@scope`.
			struct ref
			{
				word                name;
				std::optional<word> scope;
			};

			/// `name(args)`. The name is a word, number, form_ref or an expansion that builds one.
			struct function
			{
				std::shared_ptr<const token> name;
				std::vector<token>           args;
			};

			/// `(contents)` with no name touching it.
			struct group
			{
				std::vector<token> contents;
			};

			/// `{contents}`: each of these in turn.
			struct expansion
			{
				std::vector<token> contents;
			};

			/// Touching tokens with an expansion among them: `Arms{20,40}man`.
			struct expanding_name
			{
				std::vector<token> pieces;
			};

			/// `{0x800,0x801}~My.esp`: FormIDs from one plugin.
			struct expanding_form_ref
			{
				expansion ids;
				plugin    owner;
			};

			/// Any other single lexer token: its `start` says which.
			struct symbol
			{};

			using value_type = std::variant<word, number, plugin, form_ref, ref, function, group, expansion, expanding_name, expanding_form_ref, symbol>;

			value_type value{};

			/// The lexer token this token begins at.
			lexer::token start{};

			/// Whitespace or a line break came right before the token. Never set on the first token of a declaration.
			bool space_before{};

			/// The exact source span, a view into the loader's buffer.
			std::string_view text{};

			const location& loc() const noexcept
			{
				return start.loc;
			}

			template <class T>
			bool is() const noexcept
			{
				return std::holds_alternative<T>(value);
			}

			template <class T>
			const T* as() const noexcept
			{
				return std::get_if<T>(&value);
			}

			bool is_function_name() const noexcept
			{
				return is<word>() || is<number>() || is<form_ref>() || is<expansion>() || is<expanding_name>();
			}

			bool expands() const noexcept
			{
				return is<expansion>() || is<expanding_name>() || is<expanding_form_ref>();
			}

			bool is_symbol(lexer::token::type type) const noexcept
			{
				return is<symbol>() && start.type_ == type;
			}
		};

		struct item
		{
			enum class kind
			{
				/// Never produced by the parser: an item that still has it was not built.
				unknown,
				/// A top-level `[contents]`.
				annotation,
				/// `X = Y`.
				declaration
			};

			kind kind_{ kind::unknown };

			/// Something in it is wrong: it is reported and `contents` is empty.
			bool malformed{ false };

			std::vector<token> contents{};

			/// The lexer token this item begins at.
			lexer::token start{};

			/// The exact source span, a view into the loader's buffer.
			std::string_view text{};

			const location& loc() const noexcept
			{
				return start.loc;
			}

			bool is_annotation() const noexcept
			{
				return kind_ == kind::annotation;
			}

			bool is_declaration() const noexcept
			{
				return kind_ == kind::declaration;
			}
		};

		struct output
		{
			std::vector<item>             items{};
			std::vector<std::string_view> lines{};
		};

		options settings{};

		output operator()(lexer::output lexed, file_context& context) const;
	};
}
