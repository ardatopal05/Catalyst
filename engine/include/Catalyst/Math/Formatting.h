#pragma once

#include <format>
#include <initializer_list>

namespace Catalyst::Detail {
	// Matematik tiplerinin std::format / Debug::log desteği: "(x, y, z)". Biçim belirteci her bileşene uygulanır:
	// Debug::log("{:.2f}", position) -> "(1.00, 2.50, -3.00)".
	template<typename FloatFormatter, typename FormatContext>
	auto formatComponents(const FloatFormatter& formatter, FormatContext& context, std::initializer_list<float> values) {
		auto out = context.out();
		*out++ = '(';
		bool first = true;
		for (float value : values) {
			if (!first) {
				*out++ = ',';
				*out++ = ' ';
			}
			first = false;
			context.advance_to(out);
			out = formatter.format(value, context);
		}
		*out++ = ')';
		return out;
	}
}
