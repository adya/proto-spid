#pragma once
#include "protospid/location.h"

namespace protospid
{
	class file_context;

	/// Splits text into tokens. An instance is the pipeline's first stage.
	struct lexer
	{
		using location = protospid::location;

		struct token
		{
			enum type : uint8_t
			{
				unknown,

				word,    // Spell, ActorTypeNPC, 3rdPerson, etc.
				number,  // 12, 33.3, 0x1234

				pipe,           // |
				comma,          // ,
				dot,            // .
				tilde,          // ~
				hyphen,         // -
				plus,           // +
				assign,         // =
				asterisk,       // *
				percent,        // %
				dollar,         // $
				is_at,          // @
				exclamation,    // !
				slash,          // /
				backslash,      // '\'
				sharp,          // #
				less,           // <
				greater,        // >
				colon,          // :
				and_,           // &
				equals,         // ==
				less_equal,     // <=
				greater_equal,  // >=

				l_paren,    // (
				r_paren,    // )
				l_bracket,  // [
				r_bracket,  // ]
				l_brace,    // {
				r_brace,    // }

				quote,  // ' or " emitted when not grouping into a quoted Word, or when a quoted scan failed to find a closing quote on the same line.

				space,    // whitespace and tabs. Grouped together.
				newline,  // \n

				directive,  // "#if", "#endif", "#wat"). Only emitted when '#' is the first non-space char on the line and is immediately followed by a Word.
				comment,    // ';' (or a '#' that does not open a directive) through the end of the line. Consumes the entire line.
			};

			/// Extra bits of information about the token.
			/// Note that flags are compacted and meaning of bits depends on the token type, hence some flags have the same bit shift.
			enum class flags : uint8_t
			{
				none = 0,

				/// number token is a decimal number.
				decimal = 1 << 0,

				/// number token is a hex number.
				hex = 1 << 1,

				/// word token is a quoted string captured as-is.
				quoted = 1 << 0,

				/// token lies inside an inactive preprocessor branch (or is part of a
				/// preprocessor directive line). Cross-cutting: independent of token type,
				/// like `special_chars`. The processor/parser skip disabled tokens.
				disabled = 1 << 6,

				/// token contains non-printable characters.
				special_chars = 1 << 7
			};

			/// The textual representation of the token.
			/// Points into the original source string, so it remains valid only as long as the source does.
			std::string_view value{};

			/// Location of the token in the source.
			location loc{};

			type type_{};

			/// bits of additional information about the token.
			flags flags_{ flags::none };

			constexpr token() = default;
			constexpr token(type type, std::string_view value, flags flags, location loc) :
				value(value), loc(loc), type_(type), flags_(flags) {}

			constexpr bool is(flags f) const noexcept { return (static_cast<uint8_t>(flags_) & static_cast<uint8_t>(f)) != 0; }

			/// number token is a decimal literal.
			constexpr bool decimal() const noexcept
			{
				assert(type_ == token::number);
				return is(flags::decimal);
			}

			/// number token is a hex literal.
			constexpr bool hex() const noexcept
			{
				assert(type_ == token::number);
				return is(flags::hex);
			}

			/// number token is a plain integer literal.
			constexpr bool integer() const noexcept
			{
				assert(type_ == token::number);
				return !decimal() && !hex();
			}

			/// word token is a quoted string captured as-is.
			constexpr bool quoted() const noexcept
			{
				assert(type_ == token::word);
				return is(flags::quoted);
			}

			/// The logical text of a quoted Word, with escape backslashes resolved.
			///
			/// A quoted Word's `value` is captured verbatim (the lexer keeps tokens as zero-copy
			/// views into the source), so it still contains the escape backslashes for the only
			/// sequences the lexer recognizes inside quotes: `\"`, `\'`, and `\\`. This returns the
			/// un-escaped string (`\"` -> `"`, `\'` -> `'`, `\\` -> `\`); any other backslash is a
			/// literal character and is preserved. Allocates, so call it only when the logical value
			/// is actually needed (e.g. resolving a path/name argument), not for comparisons.
			std::string unescaped_value() const
			{
				assert(quoted());  // only meaningful for a quoted Word; bare tokens are already literal

				std::string out;
				out.reserve(value.size());
				for (std::size_t i = 0; i < value.size(); ++i) {
					if (value[i] == '\\' && i + 1 < value.size()) {
						const char next = value[i + 1];
						if (next == '"' || next == '\'' || next == '\\') {
							out.push_back(next);
							++i;  // skip the escaped character
							continue;
						}
					}
					out.push_back(value[i]);
				}
				return out;
			}

			/// token lies inside an inactive preprocessor branch (cross-cutting, any type).
			constexpr bool disabled() const noexcept { return is(flags::disabled); }

			/// Mark this token as disabled (skipped by the processor/parser).
			constexpr void set_disabled() noexcept
			{
				flags_ = static_cast<flags>(static_cast<std::uint8_t>(flags_) | static_cast<std::uint8_t>(flags::disabled));
			}

			operator type() const noexcept { return type_; }

			constexpr static std::string_view name(type a_type) noexcept
			{
				constexpr std::string_view names[] = {
					"Unknown",

					"Word",
					"Number",

					"Pipe",
					"Comma",
					"Dot",
					"Tilde",
					"Hyphen",
					"Plus",
					"Assign",
					"Asterisk",
					"Percent",
					"Dollar",
					"At",
					"Exclamation",
					"Slash",
					"Backslash",
					"Sharp",
					"Less",
					"Greater",
					"Colon",
					"And",
					"Equals",
					"LessEqual",
					"GreaterEqual",

					"LParen",
					"RParen",
					"LBracket",
					"RBracket",
					"LBrace",
					"RBrace",

					"Quote",

					"Space",
					"Newline",

					"Directive",
					"Comment",
				};
				const auto idx = static_cast<std::size_t>(a_type);
				return idx < std::size(names) ? names[idx] : "?";
			}
			constexpr std::string_view name() const noexcept { return name(type_); }
		};
		static_assert(sizeof(token) == 32, "token should be compact to avoid bloating the output");

		struct output
		{
			/// A list of recognized tokens in the order they appear in the source.
			std::vector<token> tokens;

			/// Preprocessed source split into individual lines.
			/// Use this when you need to reference the original content of a line (e.g. for diagnostics).
			/// The views point into the original source string, so they remain valid only as long as the source does.
			std::vector<std::string_view> lines;
		};

		/// Bitmask controlling how the lexer interprets "complex" tokens.
		enum options : std::uint8_t
		{
			none = 0,

			/// When set, a `'` or `"` at the start of a fresh token opens a quoted Word that
			/// spans until the matching unescaped quote on the same line (escapes: `\\`, `\'`, `\"`).
			/// Otherwise a quote character emits a single-character `Token::Quote` and tokenizing continues.
			///
			/// Even when set, a quote that fails to find a closing pair on the same line rolls back
			/// to its opening position and emits a `Token::Quote`, leaving the parser to interpret it.
			recognize_quoted_words = 1 << 0,

			/// When set, lexer will recognize preprocessor directives (e.g. #if, #endif, etc)
			recognize_directives = 1 << 1,

			/// Default for config files
			default_ = recognize_quoted_words | recognize_directives
		};

		/// Tokenizes a source string.
		/// Resulting output contains the tokens and lines where each points.
		/// It is important that the original string, which the source points to, remains in scope for as long as the output is being used.
		static output tokenize(std::string_view source, options options = default_);

		// The pipeline stage: text -> tokens.

		output operator()(std::string_view text, file_context& context) const;
	};
}

template <>
struct std::formatter<protospid::lexer::token>
{
	constexpr auto parse(std::format_parse_context& ctx) { return ctx.begin(); }

	auto format(const protospid::lexer::token& token, std::format_context& ctx) const
	{
		const std::string_view name = token.name();
		if (!token.value.empty() && token != protospid::lexer::token::newline)
			return std::format_to(ctx.out(), "{}(\"{}\")", name, token.value);
		return std::format_to(ctx.out(), "{}", name);
	}
};

namespace protospid
{
	/// The lexer's bitmask enums.
	template <class T>
	concept lexer_flags = std::same_as<T, lexer::options> || std::same_as<T, lexer::token::flags>;

	template <lexer_flags T>
	constexpr T operator|(T lhs, T rhs) noexcept
	{
		return static_cast<T>(static_cast<std::uint8_t>(lhs) | static_cast<std::uint8_t>(rhs));
	}

	template <lexer_flags T>
	constexpr T operator&(T lhs, T rhs) noexcept
	{
		return static_cast<T>(static_cast<std::uint8_t>(lhs) & static_cast<std::uint8_t>(rhs));
	}

	template <lexer_flags T>
	constexpr T& operator|=(T& a, T b) noexcept
	{
		return a = a | b;
	}

	template <lexer_flags T>
	constexpr T& operator&=(T& a, T b) noexcept
	{
		return a = a & b;
	}

	template <lexer_flags T>
	constexpr bool has(T o, T flag) noexcept
	{
		return (static_cast<std::uint8_t>(o) & static_cast<std::uint8_t>(flag)) != 0;
	}
}
