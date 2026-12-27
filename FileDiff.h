/* Copyright (C) 2022-2027 Stefan-Mihai MOGA
This file is part of IntelliFile application developed by Stefan-Mihai MOGA.
IntelliFile is an alternative Windows version to the famous Total Commander!

IntelliFile is free software: you can redistribute it and/or modify it
under the terms of the GNU General Public License as published by the Open
Source Initiative, either version 3 of the License, or any later version.

IntelliFile is distributed in the hope that it will be useful, but
WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY
or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.

You should have received a copy of the GNU General Public License along with
IntelliFile. If not, see <http://www.opensource.org/licenses/gpl-3.0.html>*/

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// Content comparison of two text files: decoding, line based diff (Myers) and word based diff of the changed lines.
// The engine does not depend on MFC, so it can be tested on its own.

namespace FileDiff
{
	constexpr size_t NoLine = static_cast<size_t>(-1);

	enum class Encoding
	{
		Ansi,
		Utf8,
		Utf8Bom,
		Utf16LE,
		Utf16BE
	};

	struct DecodedText
	{
		std::wstring text;
		Encoding encoding{ Encoding::Utf8 };
		bool binary{ false };
	};

	struct Range
	{
		size_t start;
		size_t length;
	};

	// The left lines [leftStart, leftStart + leftCount) are replaced by the right lines [rightStart, rightStart + rightCount).
	struct Hunk
	{
		size_t leftStart;
		size_t leftCount;
		size_t rightStart;
		size_t rightCount;
	};

	enum class RowKind
	{
		Equal,
		Changed,
		LeftOnly,
		RightOnly
	};

	// A row of the side by side view; a missing line (NoLine) is shown as a filler.
	struct Row
	{
		size_t left;
		size_t right;
		RowKind kind;
	};

	// A run of consecutive rows that differ.
	struct Block
	{
		size_t firstRow;
		size_t rowCount;
	};

	// The part of a changed line that differs from the paired line; the range is measured in UTF-16 units.
	struct Highlight
	{
		size_t row;
		bool rightSide;
		Range range;
	};

	struct TextComparison
	{
		std::wstring leftText;
		std::wstring rightText;
		std::vector<Range> leftLines;
		std::vector<Range> rightLines;
		std::vector<Row> rows;
		std::vector<Block> blocks;
		std::vector<Highlight> highlights;
		size_t changedRows{ 0 };
		size_t leftOnlyRows{ 0 };
		size_t rightOnlyRows{ 0 };
		bool truncated{ false }; // the files are too different to be compared in detail

		std::wstring_view LeftLine(size_t index) const { return std::wstring_view{ leftText }.substr(leftLines[index].start, leftLines[index].length); }
		std::wstring_view RightLine(size_t index) const { return std::wstring_view{ rightText }.substr(rightLines[index].start, rightLines[index].length); }
	};

	// The text of one pane, ready to be loaded in the editor: one line per row, separated by '\n'.
	struct PaneText
	{
		std::string utf8;
		std::vector<size_t> lineStarts;   // the byte offset of each row
		std::vector<Range> highlights;    // the byte ranges of the changed words
	};

	// The bytes must not exceed INT_MAX; a file that is not text comes back flagged as binary.
	DecodedText DecodeText(std::string_view bytes);
	const wchar_t* EncodingName(Encoding encoding);

	// The lines are separated by CR, LF or CRLF; the text that follows the last separator is a line only if it is not empty.
	std::vector<Range> SplitLines(std::wstring_view text);

	// The shortest edit script between two sequences. When the budget (amount of work) is exhausted,
	// the regions that are not compared in detail come back as single hunks and *pTruncated is set.
	std::vector<Hunk> DiffSequences(const std::vector<uint32_t>& left, const std::vector<uint32_t>& right, size_t budget, bool* pTruncated = nullptr);

	TextComparison CompareTexts(std::wstring leftText, std::wstring rightText);

	PaneText BuildPaneText(const TextComparison& comparison, bool rightSide);
	size_t Utf8Length(std::wstring_view text);
}
