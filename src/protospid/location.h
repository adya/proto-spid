#pragma once

namespace protospid
{
	/// 1-based line of the source; 0 means "no location".
	using line_number = std::uint32_t;

	/// 1-based column within a line.
	using column_number = std::uint16_t;

	/// 0-based column within a line.
	using column_index = std::uint16_t;

	/// 0-based offset in bytes from the start of the source.
	using source_offset = std::uint32_t;

	/// Token location in the source file.
	struct location
	{
		constexpr location(source_offset pos = 0, line_number line = 1, column_number col = 1)
		{
			pos_ = pos;
			line_ = line & 0xFFFFF;
			col_ = col > 0xFFF ? 0xFFF : col;
		}

		constexpr source_offset pos() const { return static_cast<source_offset>(pos_); }
		constexpr line_number   line() const { return static_cast<line_number>(line_); }
		constexpr column_number col() const { return static_cast<column_number>(col_); }

	private:
		/// Absolute position in the source string.
		/// Max value: 4,294,967,295
		std::uint64_t pos_: 32 { 0 };

		/// Line number (1-based) of where the token appears in the source.
		/// Max value: 1,048,575 lines
		std::uint64_t line_: 20 { 1 };

		/// Column number (1-based) of where the token appears in the source.
		/// Max value: 4,095 columns
		std::uint64_t col_: 12 { 1 };
	};
	static_assert(sizeof(location) == 8, "location should be compact and fit in 8 bytes to avoid bloating token size");
}
