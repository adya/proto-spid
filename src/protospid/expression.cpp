#include "protospid/expression.h"

#include "protospid/utils.h"

namespace protospid::detail
{
	namespace
	{
		using token = parser::token;
		using lex = lexer::token;
		using op = expression_op;

		location advanced(const location& from, std::size_t offset)
		{
			const auto length = static_cast<source_offset>(offset);
			return { from.pos() + length, from.line(), static_cast<column_number>(from.col() + length) };
		}

		/// The `)` that closes a function or group token.
		location closing(const token& t)
		{
			return advanced(t.loc(), t.text.size() - 1);
		}

		bool is_term(const token& t)
		{
			return t.is<token::word>() || t.is<token::number>() || t.is<token::plugin>() || t.is<token::form_ref>() || t.is<token::ref>();
		}

		std::optional<op> comparison_of(const token& t)
		{
			if (t.is_symbol(lex::equals))
				return op::equals;
			if (t.is_symbol(lex::less))
				return op::less;
			if (t.is_symbol(lex::greater))
				return op::greater;
			if (t.is_symbol(lex::less_equal))
				return op::less_equal;
			if (t.is_symbol(lex::greater_equal))
				return op::greater_equal;
			return std::nullopt;
		}

		bool is_operator(const token& t)
		{
			return comparison_of(t) || t.is_symbol(lex::comma) || t.is_symbol(lex::and_) || t.is_symbol(lex::plus) || t.is_symbol(lex::hyphen);
		}

		/// A modifier token that was read, before what it goes on is known.
		struct applied
		{
			std::size_t      index{};
			side             side_{};
			location         loc{};
			std::string_view text{};
		};

		on kind_of(const term::value_type& value)
		{
			if (std::holds_alternative<token::word>(value))
				return on::word;
			if (std::holds_alternative<token::number>(value))
				return on::number;
			if (std::holds_alternative<token::form_ref>(value))
				return on::form_ref;
			if (std::holds_alternative<token::plugin>(value))
				return on::plugin;
			return on::ref;
		}

		bool allows(std::uint8_t set, std::uint8_t one)
		{
			return (set & one) != 0;
		}

		/// Puts the modifiers `read` on something of `kind`.
		void apply(marks& to, on kind, std::span<const applied> read, std::span<const modifier_info> modifiers)
		{
			for (const auto& m : read) {
				if (!allows(static_cast<std::uint8_t>(modifiers[m.index].kinds), static_cast<std::uint8_t>(kind)))
					throw diagnostic::syntax_wrong_modifier(std::format("'{}' doesn't go on this kind of value", m.text), m.loc);

				auto&      set = m.side_ == side::before ? to.before : to.after;
				const auto bit = std::uint32_t{ 1 } << m.index;
				if (set & bit)
					throw diagnostic::syntax_wrong_modifier(std::format("'{}' is written twice", m.text), m.loc);
				set |= bit;
			}
		}

		struct cursor
		{
			std::span<const token>         tokens;
			location                       end;
			std::span<const modifier_info> modifiers;
			std::size_t                    pos{ 0 };

			/// The declared modifier the token at `offset` is.
			std::optional<std::size_t> modifier_at(std::size_t offset = 0) const
			{
				if (const auto* t = peek(offset)) {
					for (std::size_t i = 0; i < modifiers.size(); ++i) {
						if (t->is_symbol(modifiers[i].token))
							return i;
					}
				}
				return std::nullopt;
			}

			/// How many modifiers are next, each touching what follows it.
			std::size_t prefixes() const
			{
				std::size_t n = 0;
				while (modifier_at(n) && peek(n + 1) && !peek(n + 1)->space_before)
					++n;
				return n;
			}

			applied take_modifier(side at)
			{
				const auto   index = *modifier_at();
				const token& t = advance();
				if (!allows(static_cast<std::uint8_t>(modifiers[index].side_), static_cast<std::uint8_t>(at)))
					throw diagnostic::syntax_wrong_modifier(
						std::format("'{}' is written {} what it goes on", t.text, at == side::before ? "after" : "before"), t.loc());
				return { index, at, t.loc(), t.text };
			}

			std::vector<applied> take_prefixes()
			{
				std::vector<applied> read;
				for (auto n = prefixes(); n > 0; --n)
					read.push_back(take_modifier(side::before));
				return read;
			}

			/// The modifiers touching what was just read, added to `read`.
			void take_suffixes(std::vector<applied>& read)
			{
				while (!at_end() && !peek()->space_before && modifier_at())
					read.push_back(take_modifier(side::after));
			}

			bool at_end() const { return pos >= tokens.size(); }

			const token* peek(std::size_t offset = 0) const { return pos + offset < tokens.size() ? &tokens[pos + offset] : nullptr; }

			bool next_is(lex::type symbol) const { return !at_end() && peek()->is_symbol(symbol); }

			const token& advance() { return tokens[pos++]; }

			location here() const { return at_end() ? end : tokens[pos].loc(); }

			/// Whether a term, with or without modifiers before it, is next.
			bool at_term() const
			{
				const auto* named = peek(prefixes());
				return named && is_term(*named);
			}

			/// Reads the term `at_term` found, and puts the modifiers of `outer` on it too.
			term read_term(std::span<const applied> outer = {})
			{
				term result;
				result.loc = here();
				auto read = take_prefixes();

				const token& t = advance();
				if (const auto* word = t.as<token::word>())
					result.value = *word;
				else if (const auto* number = t.as<token::number>())
					result.value = *number;
				else if (const auto* plugin = t.as<token::plugin>())
					result.value = *plugin;
				else if (const auto* form = t.as<token::form_ref>())
					result.value = *form;
				else
					result.value = *t.as<token::ref>();
				result.text = t.text;

				take_suffixes(read);
				apply(result.marked, kind_of(result.value), read, modifiers);
				apply(result.marked, kind_of(result.value), outer, modifiers);
				return result;
			}

			/// What can't start here: an expansion, an operator, or anything else.
			diagnostic unexpected() const
			{
				const token& t = *peek();
				if (t.expands())
					return diagnostic::syntax_expansion_not_allowed("a single value is expected", t.loc());
				return diagnostic::syntax_unexpected(t.text, t.loc());
			}
		};

		class expression_reader
		{
		public:
			expression_reader(std::span<const function_info> functions, std::span<const modifier_info> modifiers, std::vector<diagnostic>& warnings) :
				functions(functions), modifiers(modifiers), warnings(warnings) {}

			/// How the values of an expansion are read.
			enum class reading : std::uint8_t
			{
				/// Sides of a comparison and whole conditions: numbers, calls and terms.
				operand,
				/// Arguments, list items and headers: terms.
				argument,
				/// Parts of a name: words and numbers.
				fragment
			};

			/// All of `tokens` as one expression, its kinds not checked yet.
			expression read(std::span<const token> tokens, location end)
			{
				cursor c{ tokens, end, modifiers };
				auto   result = read_any(c);
				if (!c.at_end())
					throw c.unexpected();
				return result;
			}

			enum class use : std::uint8_t
			{
				condition,
				equality,
				ordering,
				math
			};

			/// Checks that `node` fits its use and picks the version of each function. Returns whether it is a `list` call.
			bool check(expression& node, use as, terms plain_terms)
			{
				switch (node.kind) {
				case op::any:
				case op::all:
				case op::negate:
					if (as != use::condition)
						throw diagnostic::syntax_logic_in_math(node.loc);
					for (auto& child : node.children)
						check(child, use::condition, plain_terms);
					return false;
				case op::add:
				case op::subtract:
					if (as == use::condition)
						throw diagnostic::syntax_unused_math(node.loc);
					for (auto& child : node.children)
						check(child, use::math, plain_terms);
					return false;
				case op::leaf:
					return check_leaf(node, as, plain_terms);
				default:
					{
						if (as != use::condition)
							throw diagnostic::syntax_logic_in_math(node.loc);
						const auto side = node.kind == op::equals ? use::equality : use::ordering;
						const bool left = check(node.children[0], side, plain_terms);
						const bool right = check(node.children[1], side, plain_terms);
						if (left && right) {
							const auto& matched = std::get<call>(*node.children[1].value);
							throw diagnostic::syntax_not_comparable(functions[matched.function].name, matched.loc);
						}
						return false;
					}
				}
			}

			/// Puts an `each` around every condition that has slots.
			void repeat(expression& node)
			{
				if (node.kind == op::any || node.kind == op::all || node.kind == op::negate) {
					for (auto& child : node.children)
						repeat(child);
					return;
				}

				std::vector<term*> slots;
				collect_slots(node, slots);

				std::vector<expression> choices;
				choices.reserve(slots.size());
				for (std::size_t i = 0; i < slots.size(); ++i) {
					auto& index = std::get<slot>(slots[i]->value).index;
					choices.push_back(std::move(expansions[index]));
					index = i;
				}
				for (std::size_t i = choices.size(); i-- > 0;) {
					const auto loc = node.loc;
					node = make_node(op::each, loc, { std::move(choices[i]), std::move(node) });
				}
			}

			/// A list item: one term, or those of an expansion.
			void read_item(cursor& c, std::vector<term>& items)
			{
				if (at_expansion(c)) {
					write_out(expand_next(c, reading::argument), items);
					return;
				}
				if (!c.at_term())
					throw c.unexpected();
				items.push_back(c.read_term());
			}

			/// The arguments of a function token. An expansion leaves a slot.
			std::vector<argument> read_call_arguments(const token& function)
			{
				cursor                c{ function.as<token::function>()->args, closing(function), modifiers };
				std::vector<argument> arguments;
				if (c.at_end())
					return arguments;

				for (;;) {
					if (c.at_end() || c.next_is(lex::comma))
						throw diagnostic::syntax_empty_item(c.here());
					if (!at_value(c))
						throw c.unexpected();

					argument value{ read_argument_term(c) };
					if (c.next_is(lex::colon)) {
						c.advance();
						if (!at_value(c))
							throw diagnostic::syntax_missing_operand(c.here());
						value.push_back(read_argument_term(c));
					}
					arguments.push_back(std::move(value));

					if (c.at_end())
						return arguments;
					if (!c.next_is(lex::comma))
						throw c.unexpected();
					c.advance();
				}
			}

			/// The values of an expansion token. The modifiers of `outer` go on each of them.
			expression expand(const token& t, reading as, std::span<const applied> outer = {})
			{
				if (const auto* block = t.as<token::expansion>())
					return read_expansion(block->contents, closing(t), t.loc(), as, outer);
				if (const auto* shared = t.as<token::expanding_form_ref>()) {
					if (as == reading::fragment)
						throw diagnostic::syntax_expansion_content("a name is built from words and numbers", t.loc());
					auto values = read_expansion(shared->ids.contents, closing(t), t.loc(), reading::argument, {});
					own(values, shared->owner, outer);
					return values;
				}
				return read_name(t.as<token::expanding_name>()->pieces, 0, {}, t.loc(), as, outer);
			}

			/// The values of the slot `index`, in the order written. Only `,` may separate them.
			static void write_out(const expression& values, std::vector<term>& to)
			{
				if (values.kind == op::leaf) {
					to.push_back(*values.template as<term>());
					return;
				}
				if (values.kind != op::any)
					throw diagnostic::syntax_expansion_content("only ',' can separate items here", values.loc);
				for (const auto& child : values.children)
					write_out(child, to);
			}

			const expression& values_of(std::size_t index) const { return expansions[index]; }

		private:
			std::span<const function_info> functions;
			std::span<const modifier_info> modifiers;
			std::vector<diagnostic>&       warnings;

			/// What each slot stands for, by its index until `repeat` renumbers them.
			std::vector<expression> expansions{};

			/// Inside an expansion, so the calls read can't have one of their own.
			bool expanding{ false };

			/// Whether an expansion, with or without modifiers before it, is next.
			static bool at_expansion(const cursor& c)
			{
				const auto* next = c.peek(c.prefixes());
				return next && next->expands();
			}

			static bool at_value(const cursor& c)
			{
				return at_expansion(c) || c.at_term();
			}

			/// Reads the expansion `at_expansion` found, with its modifiers.
			expression expand_next(cursor& c, reading as)
			{
				auto         read = c.take_prefixes();
				const token& t = c.advance();
				c.take_suffixes(read);
				return expand(t, as, read);
			}

			/// Reads the expansion that is next into a slot.
			term read_slot(cursor& c, reading as)
			{
				const token& t = *c.peek(c.prefixes());
				if (expanding)
					throw diagnostic::syntax_expansion_nesting(t.loc());
				expansions.push_back(expand_next(c, as));
				return make_slot(t);
			}

			term make_slot(const token& t) const
			{
				term result;
				result.value = slot{ expansions.size() - 1 };
				result.text = t.text;
				result.loc = t.loc();
				return result;
			}

			term read_argument_term(cursor& c)
			{
				return at_expansion(c) ? read_slot(c, reading::argument) : c.read_term();
			}

			static void collect_slots(expression& node, std::vector<term*>& slots)
			{
				if (node.value) {
					if (auto* value = std::get_if<term>(&*node.value)) {
						if (std::holds_alternative<slot>(value->value))
							slots.push_back(value);
					} else if (auto* c = std::get_if<call>(&*node.value)) {
						for (auto& argument : c->arguments) {
							for (auto& part : argument) {
								if (std::holds_alternative<slot>(part.value))
									slots.push_back(&part);
							}
						}
					}
				}
				for (auto& child : node.children)
					collect_slots(child, slots);
			}

			expression read_expansion(std::span<const token> tokens, location end, location at, reading as, std::span<const applied> outer)
			{
				if (tokens.empty())
					throw diagnostic::syntax_empty_expansion(at);

				const bool nested = std::exchange(expanding, true);
				cursor     c{ tokens, end, modifiers };
				auto       result = read_choices(c, as, outer);
				if (!c.at_end())
					throw diagnostic::syntax_expansion_content("values are separated by ',' or '&' and negated by '-'", c.here());
				expanding = nested;
				return result;
			}

			expression read_choices(cursor& c, reading as, std::span<const applied> outer)
			{
				return read_choice_chain(c, as, outer, op::any, lex::comma, &expression_reader::read_joined);
			}

			expression read_joined(cursor& c, reading as, std::span<const applied> outer)
			{
				return read_choice_chain(c, as, outer, op::all, lex::and_, &expression_reader::read_choice);
			}

			using choice_reader = expression (expression_reader::*)(cursor&, reading, std::span<const applied>);

			expression read_choice_chain(cursor& c, reading as, std::span<const applied> outer, op kind, lex::type separator, choice_reader part)
			{
				auto first = (this->*part)(c, as, outer);
				if (!c.next_is(separator))
					return first;

				const auto              loc = first.loc;
				std::vector<expression> parts;
				parts.push_back(std::move(first));
				while (c.next_is(separator)) {
					c.advance();
					parts.push_back((this->*part)(c, as, outer));
				}
				return make_node(kind, loc, std::move(parts));
			}

			expression read_choice(cursor& c, reading as, std::span<const applied> outer)
			{
				if (c.at_end() || c.next_is(lex::comma) || c.next_is(lex::and_))
					throw diagnostic::syntax_empty_item(c.here());

				if (c.next_is(lex::hyphen)) {
					const auto loc = c.advance().loc();
					return make_node(op::negate, loc, { read_choice(c, as, outer) });
				}

				const token& t = *c.peek(c.prefixes());
				const auto   loc = c.here();

				if (t.is<token::expanding_name>() && as != reading::fragment) {
					auto read = c.take_prefixes();
					c.advance();
					c.take_suffixes(read);
					read.insert(read.end(), outer.begin(), outer.end());
					return expand(t, as, read);
				}
				if (t.expands())
					throw diagnostic::syntax_expansion_nesting(t.loc());

				if (const auto* group = t.as<token::group>(); group && !c.prefixes()) {
					c.advance();
					return read_expansion(group->contents, closing(t), loc, as, outer);
				}

				if (t.is<token::function>()) {
					if (as != reading::operand)
						throw diagnostic::syntax_expansion_content("a call can't be used as a name or an argument", t.loc());
					return read_marked_call(c, outer);
				}

				// A number with a modifier is a term.
				if (as == reading::operand && t.is<token::number>() && !c.prefixes() && outer.empty() && !suffixed(c))
					return leaf(value_of(c.advance()), loc);

				if (!c.at_term())
					throw diagnostic::syntax_expansion_content(std::format("'{}' is not a value", t.text), loc);
				auto value = c.read_term(outer);
				return leaf(std::move(value), loc);
			}

			/// Whether a modifier touches the token that is next.
			static bool suffixed(const cursor& c)
			{
				return c.modifier_at(1) && !c.peek(1)->space_before;
			}

			/// A call and the modifiers after its `)`, and those of `outer`.
			expression read_marked_call(cursor& c, std::span<const applied> outer = {})
			{
				if (c.prefixes())
					throw diagnostic::syntax_wrong_modifier("A call takes modifiers only after its ')'", c.here());

				auto                 result = read_call(c.advance());
				std::vector<applied> read;
				c.take_suffixes(read);

				auto& marked = std::get<call>(*result.value).marked;
				apply(marked, on::call, read, modifiers);
				apply(marked, on::call, outer, modifiers);
				return result;
			}

			/// A name built from `pieces`, one value for every combination of their expansions, the leftmost outermost.
			expression read_name(std::span<const token> pieces, std::size_t index, const std::string& prefix, location at, reading as, std::span<const applied> outer)
			{
				if (index == pieces.size()) {
					term built;
					built.value = token::word{ prefix, true, false, std::nullopt };
					built.text = prefix;
					built.loc = at;
					apply(built.marked, on::word, outer, modifiers);
					return leaf(std::move(built), at);
				}

				const token& piece = pieces[index];
				if (const auto* word = piece.as<token::word>())
					return read_name(pieces, index + 1, prefix + word->text, at, as, outer);
				if (piece.is<token::number>())
					return read_name(pieces, index + 1, prefix + std::string{ piece.text }, at, as, outer);
				if (const auto* block = piece.as<token::expansion>()) {
					const auto parts = read_expansion(block->contents, closing(piece), piece.loc(), reading::fragment, {});
					return build_names(parts, pieces, index, prefix, at, as, outer);
				}
				throw diagnostic::syntax_expansion_content("a name is built from words and numbers", piece.loc());
			}

			/// `parts` with each of them completed to a name.
			expression build_names(const expression& parts, std::span<const token> pieces, std::size_t index, const std::string& prefix, location at, reading as,
				std::span<const applied> outer)
			{
				if (parts.kind == op::leaf) {
					const auto& part = *parts.template as<term>();
					const auto* word = part.as<token::word>();
					if (part.marked.any() || (!word && !part.as<token::number>()))
						throw diagnostic::syntax_expansion_content("a name is built from words and numbers", part.loc);
					return read_name(pieces, index + 1, prefix + (word ? word->text : part.text), at, as, outer);
				}

				std::vector<expression> children;
				for (const auto& child : parts.children)
					children.push_back(build_names(child, pieces, index, prefix, at, as, outer));
				return make_node(parts.kind, at, std::move(children));
			}

			/// Gives every value of a shared-plugin expansion its owner.
			void own(expression& values, const token::plugin& owner, std::span<const applied> outer)
			{
				if (values.kind != op::leaf) {
					for (auto& child : values.children)
						own(child, owner, outer);
					return;
				}

				auto&                        value = std::get<term>(*values.value);
				std::optional<std::uint32_t> id;
				if (const auto* form = value.as<token::form_ref>()) {
					if (!form->owner)
						id = form->id;
				} else if (const auto* word = value.as<token::word>()) {
					id = word->quoted ? std::nullopt : word->hex_value;
				} else if (value.as<token::number>()) {
					std::uint32_t parsed{};
					const auto*   end = value.text.data() + value.text.size();
					const auto [ptr, ec] = std::from_chars(value.text.data(), end, parsed, 16);
					if (ptr == end && ec == std::errc{})
						id = parsed;
				}

				if (!id || value.marked.any())
					throw diagnostic::syntax_expansion_content(std::format("'{}' is not a FormID of the plugin after '~'", value.text), value.loc);
				value.value = token::form_ref{ *id, owner };
				apply(value.marked, on::form_ref, outer, modifiers);
			}

			static expression make_node(op kind, location loc, std::vector<expression> children)
			{
				return { kind, std::move(children), std::nullopt, loc };
			}

			template <class T>
			static expression leaf(T value, location loc)
			{
				return { op::leaf, {}, std::move(value), loc };
			}

			expression read_any(cursor& c)
			{
				return read_chain(c, op::any, lex::comma, &expression_reader::read_all);
			}

			expression read_all(cursor& c)
			{
				return read_chain(c, op::all, lex::and_, &expression_reader::read_negation);
			}

			expression read_chain(cursor& c, op kind, lex::type separator, expression (expression_reader::*part)(cursor&))
			{
				auto first = (this->*part)(c);
				if (!c.next_is(separator))
					return first;

				const auto              loc = first.loc;
				std::vector<expression> parts;
				parts.push_back(std::move(first));
				while (c.next_is(separator)) {
					c.advance();
					parts.push_back((this->*part)(c));
				}
				return make_node(kind, loc, std::move(parts));
			}

			expression read_negation(cursor& c)
			{
				if (!c.next_is(lex::hyphen))
					return read_comparison(c);

				const auto loc = c.advance().loc();
				return make_node(op::negate, loc, { read_comparison(c) });
			}

			expression read_comparison(cursor& c)
			{
				auto       left = read_sum(c, false);
				const auto kind = c.at_end() ? std::nullopt : comparison_of(*c.peek());
				if (!kind)
					return left;

				const auto loc = c.advance().loc();
				auto       right = read_sum(c, true);
				if (!c.at_end() && comparison_of(*c.peek()))
					throw diagnostic::syntax_chained_comparison(c.here());
				return make_node(*kind, loc, { std::move(left), std::move(right) });
			}

			expression read_sum(cursor& c, bool after_operator)
			{
				auto result = read_operand(c, after_operator);
				while (c.next_is(lex::plus) || c.next_is(lex::hyphen)) {
					const token& sign = c.advance();
					const auto   kind = sign.is_symbol(lex::plus) ? op::add : op::subtract;
					auto         right = read_operand(c, true);
					result = make_node(kind, sign.loc(), { std::move(result), std::move(right) });
				}
				return result;
			}

			expression read_operand(cursor& c, bool after_operator)
			{
				if (c.at_end())
					throw diagnostic::syntax_missing_operand(c.end);

				if (at_expansion(c)) {
					const auto loc = c.here();
					auto       value = read_slot(c, reading::operand);
					return leaf(std::move(value), loc);
				}

				const token& t = *c.peek();
				const auto   loc = t.loc();

				if (const auto* called = c.peek(c.prefixes()); called && called->is<token::function>())
					return read_marked_call(c);

				// After an operator `-` makes a negative number.
				if (after_operator && t.is_symbol(lex::hyphen) && c.peek(1) && c.peek(1)->is<token::number>()) {
					c.advance();
					return leaf(-value_of(c.advance()), loc);
				}

				if (t.is<token::number>() && !suffixed(c))
					return leaf(value_of(c.advance()), loc);

				if (const auto* group = t.as<token::group>()) {
					c.advance();
					return read(group->contents, closing(t));
				}

				if (c.at_term()) {
					auto value = c.read_term();
					return leaf(std::move(value), loc);
				}

				if (is_operator(t))
					throw diagnostic::syntax_missing_operand(loc);
				throw c.unexpected();
			}

			static double value_of(const token& t)
			{
				return std::visit([](auto value) { return static_cast<double>(value); }, t.as<token::number>()->value);
			}

			expression read_call(const token& t)
			{
				const auto& function = *t.as<token::function>();
				if (function.name->expands())
					throw diagnostic::syntax_expansion_not_allowed("a function is named as it is", function.name->loc());
				const auto* name = function.name->as<token::word>();
				if (!name || name->quoted)
					throw diagnostic::syntax_unexpected(function.name->text, function.name->loc());

				auto arguments = read_call_arguments(t);

				std::string expected;
				std::size_t found = functions.size();
				bool        known = false;
				for (std::size_t i = 0; i < functions.size(); ++i) {
					if (!utils::iequals(functions[i].name, name->text))
						continue;
					known = true;
					if (functions[i].parameters == arguments.size()) {
						found = i;
						break;
					}
					const auto count = std::to_string(functions[i].parameters);
					if (expected.find(count) == std::string::npos)
						expected += expected.empty() ? count : " or " + count;
				}

				if (!known)
					throw diagnostic::syntax_unknown_function(name->text, t.loc());
				if (found == functions.size())
					throw diagnostic::syntax_argument_count(name->text, expected, arguments.size(), t.loc());

				return leaf(call{ found, functions[found].result_, std::move(arguments), t.loc() }, t.loc());
			}

			std::optional<std::size_t> version_of(const call& c, result wanted) const
			{
				const auto& named = functions[c.function];
				for (std::size_t i = 0; i < functions.size(); ++i) {
					const auto& f = functions[i];
					if (f.result_ == wanted && f.parameters == named.parameters && utils::iequals(f.name, named.name))
						return i;
				}
				return std::nullopt;
			}

			bool check_leaf(expression& node, use as, terms plain_terms)
			{
				if (std::holds_alternative<double>(*node.value)) {
					if (as == use::condition)
						throw diagnostic::syntax_unused_math(node.loc);
					return false;
				}

				if (const auto* value = std::get_if<term>(&*node.value)) {
					if (const auto* hole = std::get_if<slot>(&value->value))
						return check_choices(expansions[hole->index], as, plain_terms);
					check_term(*value, as, plain_terms);
					return false;
				}

				auto&      c = std::get<call>(*node.value);
				const auto name = functions[c.function].name;
				const auto pick = [&](result wanted) {
					const auto version = version_of(c, wanted);
					if (version) {
						if (c.marked.any() && !functions[*version].takes_marks)
							throw diagnostic::syntax_wrong_modifier(std::format("'{}' takes no modifiers", name), c.loc);
						c.function = *version;
						c.result_ = wanted;
					}
					return version.has_value();
				};

				if (as == use::condition) {
					if (!pick(result::yes_no))
						throw diagnostic::syntax_needs_comparison(name, c.loc);
					return false;
				}
				if (pick(result::number))
					return false;
				if (version_of(c, result::list)) {
					if (as != use::equality)
						throw diagnostic::syntax_equality_only(name, c.loc);
					pick(result::list);
					return true;
				}
				throw diagnostic::syntax_not_comparable(name, c.loc);
			}

			/// Checks every value of an expansion that is a whole condition or a side of a comparison.
			bool check_choices(expression& values, use as, terms plain_terms)
			{
				if (values.kind != op::leaf) {
					bool list = false;
					for (auto& child : values.children)
						list |= check_choices(child, as, plain_terms);
					return list;
				}

				if (as == use::condition && (plain_terms == terms::forbidden || !values.template as<term>()))
					throw diagnostic::syntax_expansion_not_allowed("there is no condition around it to repeat; group conditions with '()'", values.loc);
				return check_leaf(values, as, plain_terms);
			}

			void check_term(const term& value, use as, terms plain_terms)
			{
				const auto* word = value.as<token::word>();
				const bool  names_function = word && !word->quoted && !value.marked.any() &&
				                             std::ranges::any_of(functions, [&](const function_info& f) { return utils::iequals(f.name, word->text); });

				if (names_function && plain_terms == terms::forbidden)
					throw diagnostic::syntax_bare_function(word->text, value.loc);
				if (as != use::condition)
					throw diagnostic::syntax_not_comparable(value.text, value.loc);
				if (plain_terms == terms::forbidden)
					throw diagnostic::syntax_not_a_condition(value.text, value.loc);
				if (names_function)
					warnings.push_back(diagnostic::syntax_ambiguous_term(word->text, value.loc));
			}
		};
	}

	location after(const parser::token& t)
	{
		return advanced(t.loc(), t.text.size());
	}

	expression read_expression(std::span<const parser::token> tokens, location end, std::span<const function_info> functions, std::span<const modifier_info> modifiers,
		terms plain_terms, std::vector<diagnostic>& warnings)
	{
		expression_reader reader{ functions, modifiers, warnings };
		auto              result = reader.read(tokens, end);
		reader.check(result, expression_reader::use::condition, plain_terms);
		reader.repeat(result);
		return result;
	}

	term read_value(std::span<const parser::token> tokens, location end, std::span<const modifier_info> modifiers)
	{
		cursor c{ tokens, end, modifiers };
		if (c.at_end())
			throw diagnostic::syntax_missing_operand(end);
		if (!c.at_term())
			throw c.unexpected();

		auto result = c.read_term();
		if (!c.at_end())
			throw c.unexpected();
		return result;
	}

	std::vector<term> read_list(std::span<const parser::token> tokens, location end, std::span<const modifier_info> modifiers)
	{
		std::vector<diagnostic> warnings;
		expression_reader       reader{ {}, modifiers, warnings };
		cursor                  c{ tokens, end, modifiers };
		std::vector<term>       items;
		for (;;) {
			if (c.at_end() || c.next_is(lex::comma))
				throw diagnostic::syntax_empty_item(c.here());

			reader.read_item(c, items);

			if (c.at_end())
				return items;
			if (!c.next_is(lex::comma))
				throw c.unexpected();
			c.advance();
		}
	}

	std::vector<argument> read_arguments(const parser::token& function, std::span<const modifier_info> modifiers)
	{
		std::vector<diagnostic> warnings;
		expression_reader       reader{ {}, modifiers, warnings };
		return reader.read_call_arguments(function);
	}

	std::optional<std::vector<header_choice>> expand_header(std::span<const parser::token> header, std::span<const modifier_info> modifiers)
	{
		if (header.size() != 1)
			return std::nullopt;

		const token& written = header.front();
		const auto*  function = written.as<token::function>();
		const token& name = function ? *function->name : written;
		if (!name.expands() && !(function && std::ranges::any_of(function->args, &token::expands)))
			return std::nullopt;

		std::vector<diagnostic> warnings;
		expression_reader       reader{ {}, modifiers, warnings };

		std::vector<term> names;
		if (name.expands()) {
			// A header's name takes no modifiers, even inside its expansion.
			expression_reader named{ {}, {}, warnings };
			expression_reader::write_out(named.expand(name, expression_reader::reading::argument), names);
		} else {
			const auto* word = name.as<token::word>();
			if (!word)
				return std::nullopt;
			term single;
			single.value = *word;
			single.loc = name.loc();
			names.push_back(std::move(single));
		}

		// Every list of arguments the written one stands for, the leftmost expansion outermost.
		std::vector<std::vector<argument>> calls;
		if (function) {
			calls.push_back(reader.read_call_arguments(written));
			for (std::size_t i = 0; i < calls.front().size(); ++i) {
				for (std::size_t j = 0; j < calls.front()[i].size(); ++j) {
					const auto* hole = calls.front()[i][j].as<slot>();
					if (!hole)
						continue;

					std::vector<term> values;
					expression_reader::write_out(reader.values_of(hole->index), values);
					std::vector<std::vector<argument>> filled;
					for (const auto& call : calls) {
						for (const auto& value : values) {
							filled.push_back(call);
							filled.back()[i][j] = value;
						}
					}
					calls = std::move(filled);
				}
			}
		}

		std::vector<header_choice> choices;
		for (const auto& built : names) {
			token word = name;
			word.value = built.as<token::word>() ? *built.as<token::word>() : token::word{ built.text, false, false, std::nullopt };
			// A built name is a keyword unless a part of it was quoted.
			if (name.expands())
				std::get<token::word>(word.value).quoted = name.text.find_first_of("\"'") != std::string_view::npos;

			if (!function) {
				choices.push_back({ std::move(word), std::nullopt });
				continue;
			}
			token called = written;
			called.value = token::function{ std::make_shared<const token>(std::move(word)), {} };
			for (const auto& arguments : calls)
				choices.push_back({ called, arguments });
		}
		return choices;
	}
}
