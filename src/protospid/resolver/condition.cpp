#include "protospid/resolver/condition.h"

namespace protospid::detail
{
	namespace
	{
		using token = parser::token;

		/// The choices of one `each` around the condition being bound, and how a call argument reads them.
		struct open_slot
		{
			argument    around{};
			std::size_t position{};
			binder      bind{};
		};

		class condition_binder
		{
		public:
			condition_binder(std::span<const std::span<const binder>> functions, file_context& context, bool& ok) :
				functions(functions), context(context), ok(ok) {}

			condition bind(const syntax_tree& tree)
			{
				condition result{ tree.kind, {}, std::nullopt, tree.loc };

				if (tree.kind == expression_op::each) {
					// The body says how the choices are read, so it goes first.
					const auto depth = slots.size();
					slots.emplace_back();
					auto body = bind(tree.children[1]);
					auto choices = bind_choices(tree.children[0], slots[depth]);
					slots.resize(depth);
					result.children.push_back(std::move(choices));
					result.children.push_back(std::move(body));
					return result;
				}

				for (const auto& child : tree.children)
					result.children.push_back(bind(child));

				if (!tree.value)
					return result;

				if (const auto* number = tree.as<double>())
					result.value = *number;
				else if (const auto* value = tree.as<term>())
					result.value = *value;
				else
					result.value = bind_call(*tree.as<call_node>());
				return result;
			}

		private:
			std::span<const std::span<const binder>> functions;
			file_context&                            context;
			bool&                                    ok;
			std::vector<open_slot>                   slots{};

			void fail(std::string message, location at)
			{
				context.report(diagnostic::record_invalid_value(std::move(message), at));
				ok = false;
			}

			bound_call bind_call(const call_node& call)
			{
				bound_call result{ call.function, call.result_, {}, call.loc, call.marked };
				const auto parameters = functions[call.function];

				for (std::size_t i = 0; i < call.arguments.size(); ++i) {
					const auto& value = call.arguments[i];

					std::optional<std::size_t> hole;
					std::size_t                holes = 0;
					for (std::size_t j = 0; j < value.size(); ++j) {
						if (value[j].as<slot>()) {
							hole = j;
							++holes;
						}
					}

					if (holes > 1) {
						fail("Only one side of ':' can have '{...}'", value.front().loc);
						result.arguments.emplace_back();
					} else if (hole) {
						const auto index = value[*hole].as<slot>()->index;
						slots[index] = { value, *hole, parameters[i] };
						result.arguments.emplace_back(slot{ index });
					} else {
						auto read = parameters[i](value);
						if (!read) {
							fail(std::move(read.error()), value.front().loc);
							result.arguments.emplace_back();
						} else {
							result.arguments.push_back(std::move(*read));
						}
					}
				}
				return result;
			}

			condition bind_choices(const syntax_tree& tree, const open_slot& open)
			{
				const auto* value = tree.as<term>();
				if (!open.bind || (tree.kind == expression_op::leaf && !value))
					return bind(tree);

				condition result{ tree.kind, {}, std::nullopt, tree.loc };
				if (tree.kind != expression_op::leaf) {
					for (const auto& child : tree.children)
						result.children.push_back(bind_choices(child, open));
					return result;
				}

				argument built = open.around;
				built[open.position] = *value;
				auto read = open.bind(built);
				if (!read)
					fail(std::move(read.error()), value->loc);
				else
					result.value = std::move(*read);
				return result;
			}
		};
	}

	condition bind_condition(const syntax_tree& tree, std::span<const std::span<const binder>> functions, file_context& context, bool& ok)
	{
		return condition_binder{ functions, context, ok }.bind(tree);
	}
}
