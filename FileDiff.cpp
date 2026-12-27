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

// FileDiff.cpp : implementation file
//

#include "stdafx.h"
#include "FileDiff.h"

#include <algorithm>
#include <climits>
#include <cstring>
#include <unordered_map>

namespace FileDiff
{
	namespace
	{
		constexpr size_t LineDiffBudget = 100'000'000;  // the work spent to compare the lines of two files
		constexpr size_t WordDiffBudget = 40'000'000;   // the work spent to compare the words of all the changed lines
		constexpr size_t WordPairBudget = 200'000;      // the work spent to compare the words of two lines
		constexpr size_t MaxWordDiffLine = 4000;        // the longest line whose words are compared
		constexpr ptrdiff_t MaxHalfDistance = 1 << 16;  // bounds the memory used by the search for the shortest edit script
		constexpr size_t MaxSequenceLength = 1u << 28;
		constexpr size_t Utf16DetectionSize = 4096;
		constexpr wchar_t ReplacementCharacter = 0xFFFD;
		constexpr wchar_t FirstIdeograph = 0x2E80;      // the ideographs, kana and hangul syllables are compared one by one
		constexpr wchar_t FirstHighSurrogate = 0xD800;
		constexpr wchar_t FirstLowSurrogate = 0xDC00;
		constexpr wchar_t LastSurrogate = 0xDFFF;

		bool IsHighSurrogate(wchar_t value)
		{
			return (value >= FirstHighSurrogate) && (value < FirstLowSurrogate);
		}

		bool IsLowSurrogate(wchar_t value)
		{
			return (value >= FirstLowSurrogate) && (value <= LastSurrogate);
		}

		// The shortest edit script, found with the linear space refinement of the algorithm of Myers.
		class Differ
		{
		public:
			Differ(const std::vector<uint32_t>& left, const std::vector<uint32_t>& right, size_t budget)
				: _left{ left }
				, _right{ right }
				, _budget{ budget }
			{
			}

			std::vector<Hunk> Run()
			{
				if ((_left.size() > MaxSequenceLength) || (_right.size() > MaxSequenceLength))
				{
					_budget = 0;
				}
				Compare(0, _left.size(), 0, _right.size());
				return std::move(_hunks);
			}

			size_t Steps() const { return _steps; }
			bool Truncated() const { return _truncated; }

		private:
			void Compare(size_t leftLow, size_t leftHigh, size_t rightLow, size_t rightHigh)
			{
				while ((leftLow < leftHigh) && (rightLow < rightHigh) && (_left[leftLow] == _right[rightLow]))
				{
					++leftLow;
					++rightLow;
				}
				while ((leftLow < leftHigh) && (rightLow < rightHigh) && (_left[leftHigh - 1] == _right[rightHigh - 1]))
				{
					--leftHigh;
					--rightHigh;
				}

				if ((leftLow == leftHigh) || (rightLow == rightHigh))
				{
					Emit(leftLow, leftHigh, rightLow, rightHigh);
					return;
				}

				size_t splitLeft{ 0 };
				size_t splitRight{ 0 };
				if (!Bisect(leftLow, leftHigh, rightLow, rightHigh, splitLeft, splitRight))
				{
					Emit(leftLow, leftHigh, rightLow, rightHigh);
					return;
				}

				Compare(leftLow, splitLeft, rightLow, splitRight);
				Compare(splitLeft, leftHigh, splitRight, rightHigh);
			}

			// Walks the paths that start at both ends of the region until they meet; the meeting point splits the region in two.
			bool Bisect(size_t leftLow, size_t leftHigh, size_t rightLow, size_t rightHigh, size_t& splitLeft, size_t& splitRight)
			{
				const ptrdiff_t leftLength = static_cast<ptrdiff_t>(leftHigh - leftLow);
				const ptrdiff_t rightLength = static_cast<ptrdiff_t>(rightHigh - rightLow);
				const ptrdiff_t fullDistance = (leftLength + rightLength + 1) / 2;
				const ptrdiff_t maxDistance = (std::min)(fullDistance, MaxHalfDistance);
				const ptrdiff_t offset = maxDistance;
				const ptrdiff_t size = (2 * maxDistance) + 2;
				if (_forward.size() < static_cast<size_t>(size))
				{
					_forward.resize(static_cast<size_t>(size));
					_reverse.resize(static_cast<size_t>(size));
				}
				int32_t* const forward = _forward.data();
				int32_t* const reverse = _reverse.data();
				const uint32_t* const left = _left.data() + leftLow;
				const uint32_t* const right = _right.data() + rightLow;
				std::fill_n(forward, size, -1);
				std::fill_n(reverse, size, -1);
				forward[offset + 1] = 0;
				reverse[offset + 1] = 0;

				const ptrdiff_t delta = leftLength - rightLength;
				// when the total length is odd, the forward path collides with the reverse path
				const bool front = ((delta % 2) != 0);
				ptrdiff_t forwardStart{ 0 };
				ptrdiff_t forwardEnd{ 0 };
				ptrdiff_t reverseStart{ 0 };
				ptrdiff_t reverseEnd{ 0 };

				const auto accept = [&](ptrdiff_t x, ptrdiff_t y)
				{
					if ((x < 0) || (y < 0) || (x > leftLength) || (y > rightLength))
					{
						return false;
					}
					if (((x == 0) && (y == 0)) || ((x == leftLength) && (y == rightLength)))
					{
						return false; // no progress
					}
					splitLeft = leftLow + static_cast<size_t>(x);
					splitRight = rightLow + static_cast<size_t>(y);
					return true;
				};

				for (ptrdiff_t distance = 0; distance < maxDistance; ++distance)
				{
					for (ptrdiff_t k = -distance + forwardStart; k <= distance - forwardEnd; k += 2)
					{
						if (_steps >= _budget)
						{
							_truncated = true;
							return false;
						}

						const ptrdiff_t index = offset + k;
						ptrdiff_t x{ 0 };
						if ((k == -distance) || ((k != distance) && (forward[index - 1] < forward[index + 1])))
						{
							x = forward[index + 1];
						}
						else
						{
							x = static_cast<ptrdiff_t>(forward[index - 1]) + 1;
						}
						ptrdiff_t y = x - k;
						const ptrdiff_t first = x;
						while ((x < leftLength) && (y < rightLength) && (left[x] == right[y]))
						{
							++x;
							++y;
						}
						_steps += static_cast<size_t>(x - first) + 1;
						forward[index] = static_cast<int32_t>(x);

						if (x > leftLength)
						{
							forwardEnd += 2; // off the right of the graph
						}
						else if (y > rightLength)
						{
							forwardStart += 2; // off the bottom of the graph
						}
						else if (front)
						{
							const ptrdiff_t reverseIndex = offset + delta - k;
							if ((reverseIndex >= 0) && (reverseIndex < size) && (reverse[reverseIndex] != -1))
							{
								const ptrdiff_t mirrored = leftLength - reverse[reverseIndex];
								if ((x >= mirrored) && accept(x, y))
								{
									return true;
								}
							}
						}
					}

					for (ptrdiff_t k = -distance + reverseStart; k <= distance - reverseEnd; k += 2)
					{
						if (_steps >= _budget)
						{
							_truncated = true;
							return false;
						}

						const ptrdiff_t index = offset + k;
						ptrdiff_t x{ 0 };
						if ((k == -distance) || ((k != distance) && (reverse[index - 1] < reverse[index + 1])))
						{
							x = reverse[index + 1];
						}
						else
						{
							x = static_cast<ptrdiff_t>(reverse[index - 1]) + 1;
						}
						ptrdiff_t y = x - k;
						const ptrdiff_t first = x;
						while ((x < leftLength) && (y < rightLength) && (left[leftLength - x - 1] == right[rightLength - y - 1]))
						{
							++x;
							++y;
						}
						_steps += static_cast<size_t>(x - first) + 1;
						reverse[index] = static_cast<int32_t>(x);

						if (x > leftLength)
						{
							reverseEnd += 2; // off the left of the graph
						}
						else if (y > rightLength)
						{
							reverseStart += 2; // off the top of the graph
						}
						else if (!front)
						{
							const ptrdiff_t forwardIndex = offset + delta - k;
							if ((forwardIndex >= 0) && (forwardIndex < size) && (forward[forwardIndex] != -1))
							{
								const ptrdiff_t forwardX = forward[forwardIndex];
								const ptrdiff_t forwardY = offset + forwardX - forwardIndex;
								const ptrdiff_t mirrored = leftLength - x;
								if ((forwardX >= mirrored) && accept(forwardX, forwardY))
								{
									return true;
								}
							}
						}
					}
				}

				// no meeting point: either nothing is common, or the search was limited
				if (maxDistance < fullDistance)
				{
					_truncated = true;
				}
				return false;
			}

			void Emit(size_t leftLow, size_t leftHigh, size_t rightLow, size_t rightHigh)
			{
				if ((leftLow == leftHigh) && (rightLow == rightHigh))
				{
					return;
				}
				if (!_hunks.empty())
				{
					Hunk& last = _hunks.back();
					if (((last.leftStart + last.leftCount) == leftLow) && ((last.rightStart + last.rightCount) == rightLow))
					{
						last.leftCount += leftHigh - leftLow;
						last.rightCount += rightHigh - rightLow;
						return;
					}
				}
				_hunks.push_back(Hunk{ leftLow, leftHigh - leftLow, rightLow, rightHigh - rightLow });
			}

			const std::vector<uint32_t>& _left;
			const std::vector<uint32_t>& _right;
			std::vector<int32_t> _forward;
			std::vector<int32_t> _reverse;
			std::vector<Hunk> _hunks;
			size_t _budget;
			size_t _steps{ 0 };
			bool _truncated{ false };
		};

		std::wstring DecodeMultiByte(UINT codePage, DWORD flags, std::string_view bytes, bool& success)
		{
			success = true;
			if (bytes.empty())
			{
				return std::wstring{};
			}
			const int length = MultiByteToWideChar(codePage, flags, bytes.data(), static_cast<int>(bytes.size()), nullptr, 0);
			if (length <= 0)
			{
				success = false;
				return std::wstring{};
			}
			std::wstring text(static_cast<size_t>(length), L'\0');
			MultiByteToWideChar(codePage, flags, bytes.data(), static_cast<int>(bytes.size()), text.data(), length);
			return text;
		}

		// The surrogates that are not paired are replaced, so that every text can be converted to UTF-8.
		std::wstring DecodeUtf16(const unsigned char* data, size_t size, bool bigEndian)
		{
			const size_t count = size / 2;
			std::wstring text(count, L'\0');
			for (size_t index = 0; index < count; ++index)
			{
				const unsigned int first = data[2 * index];
				const unsigned int second = data[(2 * index) + 1];
				text[index] = static_cast<wchar_t>(bigEndian ? ((first << 8) | second) : ((second << 8) | first));
			}
			for (size_t index = 0; index < count; ++index)
			{
				if (IsHighSurrogate(text[index]))
				{
					if (((index + 1) < count) && IsLowSurrogate(text[index + 1]))
					{
						++index;
					}
					else
					{
						text[index] = ReplacementCharacter;
					}
				}
				else if (IsLowSurrogate(text[index]))
				{
					text[index] = ReplacementCharacter;
				}
			}
			return text;
		}

		enum class CharClass
		{
			Word,
			Space,
			Other
		};

		CharClass Classify(wchar_t value, WORD type)
		{
			if (value == L'_')
			{
				return CharClass::Word;
			}
			if ((value >= FirstIdeograph) && (value <= LastSurrogate))
			{
				return CharClass::Other;
			}
			if ((type & (C1_ALPHA | C1_DIGIT)) != 0)
			{
				return CharClass::Word;
			}
			if ((type & C1_SPACE) != 0)
			{
				return CharClass::Space;
			}
			return CharClass::Other;
		}

		// The words, the white spaces and the punctuation marks of a line.
		void Tokenize(std::wstring_view line, std::vector<WORD>& types, std::vector<Range>& tokens)
		{
			tokens.clear();
			if (line.empty())
			{
				return;
			}
			types.assign(line.size(), 0);
			GetStringTypeW(CT_CTYPE1, line.data(), static_cast<int>(line.size()), types.data());

			size_t index = 0;
			while (index < line.size())
			{
				size_t end = index + 1;
				if (IsHighSurrogate(line[index]))
				{
					if ((end < line.size()) && IsLowSurrogate(line[end]))
					{
						++end;
					}
				}
				else
				{
					const CharClass charClass = Classify(line[index], types[index]);
					if (charClass != CharClass::Other)
					{
						while ((end < line.size()) && (Classify(line[end], types[end]) == charClass))
						{
							++end;
						}
					}
				}
				tokens.push_back(Range{ index, end - index });
				index = end;
			}
		}

		struct WordContext
		{
			std::unordered_map<std::wstring_view, uint32_t> ids;
			std::vector<WORD> types;
			std::vector<Range> leftTokens;
			std::vector<Range> rightTokens;
			std::vector<uint32_t> leftIds;
			std::vector<uint32_t> rightIds;
			std::vector<Range> leftRanges;
			std::vector<Range> rightRanges;
		};

		void AssignTokenIds(WordContext& context, std::wstring_view line, const std::vector<Range>& tokens, std::vector<uint32_t>& sequence)
		{
			sequence.clear();
			for (const Range& token : tokens)
			{
				const auto inserted = context.ids.try_emplace(line.substr(token.start, token.length), static_cast<uint32_t>(context.ids.size()));
				sequence.push_back(inserted.first->second);
			}
		}

		Range TokensRange(const std::vector<Range>& tokens, size_t first, size_t count)
		{
			const Range& head = tokens[first];
			const Range& tail = tokens[first + count - 1];
			return Range{ head.start, tail.start + tail.length - head.start };
		}

		// The words of the two lines that are not common.
		void DiffWords(WordContext& context, std::wstring_view left, std::wstring_view right, size_t& remainingWork)
		{
			context.leftRanges.clear();
			context.rightRanges.clear();
			Tokenize(left, context.types, context.leftTokens);
			Tokenize(right, context.types, context.rightTokens);
			context.ids.clear();
			AssignTokenIds(context, left, context.leftTokens, context.leftIds);
			AssignTokenIds(context, right, context.rightTokens, context.rightIds);

			Differ differ{ context.leftIds, context.rightIds, (std::min)(remainingWork, WordPairBudget) };
			const std::vector<Hunk> hunks = differ.Run();
			const size_t work = differ.Steps() + context.leftTokens.size() + context.rightTokens.size();
			remainingWork -= (std::min)(remainingWork, work);

			for (const Hunk& hunk : hunks)
			{
				if (hunk.leftCount > 0)
				{
					context.leftRanges.push_back(TokensRange(context.leftTokens, hunk.leftStart, hunk.leftCount));
				}
				if (hunk.rightCount > 0)
				{
					context.rightRanges.push_back(TokensRange(context.rightTokens, hunk.rightStart, hunk.rightCount));
				}
			}
		}

		std::vector<uint32_t> AssignLineIds(std::unordered_map<std::wstring_view, uint32_t>& ids, const std::wstring& text, const std::vector<Range>& lines)
		{
			std::vector<uint32_t> sequence;
			sequence.reserve(lines.size());
			for (const Range& line : lines)
			{
				const std::wstring_view view{ text.data() + line.start, line.length };
				const auto inserted = ids.try_emplace(view, static_cast<uint32_t>(ids.size()));
				sequence.push_back(inserted.first->second);
			}
			return sequence;
		}

		// The lines of a hunk are paired one by one, the surplus lines are matched with fillers.
		void BuildRows(TextComparison& comparison, const std::vector<Hunk>& hunks)
		{
			size_t left = 0;
			size_t right = 0;
			comparison.rows.reserve(comparison.leftLines.size() + comparison.rightLines.size());

			const auto addEqualRows = [&](size_t count)
			{
				for (size_t index = 0; index < count; ++index)
				{
					comparison.rows.push_back(Row{ left, right, RowKind::Equal });
					++left;
					++right;
				}
			};

			for (const Hunk& hunk : hunks)
			{
				addEqualRows(hunk.leftStart - left);
				const size_t firstRow = comparison.rows.size();
				const size_t paired = (std::min)(hunk.leftCount, hunk.rightCount);
				for (size_t index = 0; index < paired; ++index)
				{
					comparison.rows.push_back(Row{ left + index, right + index, RowKind::Changed });
				}
				for (size_t index = paired; index < hunk.leftCount; ++index)
				{
					comparison.rows.push_back(Row{ left + index, NoLine, RowKind::LeftOnly });
				}
				for (size_t index = paired; index < hunk.rightCount; ++index)
				{
					comparison.rows.push_back(Row{ NoLine, right + index, RowKind::RightOnly });
				}
				comparison.changedRows += paired;
				comparison.leftOnlyRows += hunk.leftCount - paired;
				comparison.rightOnlyRows += hunk.rightCount - paired;
				left += hunk.leftCount;
				right += hunk.rightCount;
				comparison.blocks.push_back(Block{ firstRow, comparison.rows.size() - firstRow });
			}
			addEqualRows(comparison.leftLines.size() - left);
		}

		void AddHighlights(TextComparison& comparison)
		{
			WordContext context;
			size_t remainingWork = WordDiffBudget;
			for (size_t rowIndex = 0; (rowIndex < comparison.rows.size()) && (remainingWork > 0); ++rowIndex)
			{
				const Row& row = comparison.rows[rowIndex];
				if (row.kind != RowKind::Changed)
				{
					continue;
				}
				const std::wstring_view left = comparison.LeftLine(row.left);
				const std::wstring_view right = comparison.RightLine(row.right);
				if ((left.size() > MaxWordDiffLine) || (right.size() > MaxWordDiffLine))
				{
					continue;
				}
				DiffWords(context, left, right, remainingWork);
				for (const Range& range : context.leftRanges)
				{
					comparison.highlights.push_back(Highlight{ rowIndex, false, range });
				}
				for (const Range& range : context.rightRanges)
				{
					comparison.highlights.push_back(Highlight{ rowIndex, true, range });
				}
			}
		}

		void AppendUtf8(std::string& utf8, std::wstring_view text)
		{
			for (size_t index = 0; index < text.size(); ++index)
			{
				uint32_t codePoint = text[index];
				if (IsHighSurrogate(text[index]) && ((index + 1) < text.size()) && IsLowSurrogate(text[index + 1]))
				{
					codePoint = 0x10000 + ((codePoint - FirstHighSurrogate) << 10) + (static_cast<uint32_t>(text[index + 1]) - FirstLowSurrogate);
					++index;
				}

				if (codePoint < 0x80)
				{
					utf8.push_back(static_cast<char>(codePoint));
				}
				else if (codePoint < 0x800)
				{
					utf8.push_back(static_cast<char>(0xC0 | (codePoint >> 6)));
					utf8.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
				}
				else if (codePoint < 0x10000)
				{
					utf8.push_back(static_cast<char>(0xE0 | (codePoint >> 12)));
					utf8.push_back(static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F)));
					utf8.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
				}
				else
				{
					utf8.push_back(static_cast<char>(0xF0 | (codePoint >> 18)));
					utf8.push_back(static_cast<char>(0x80 | ((codePoint >> 12) & 0x3F)));
					utf8.push_back(static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F)));
					utf8.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
				}
			}
		}
	}

	DecodedText DecodeText(std::string_view bytes)
	{
		DecodedText decoded;
		if (bytes.empty())
		{
			return decoded;
		}
		if (bytes.size() > static_cast<size_t>(INT_MAX))
		{
			decoded.binary = true;
			return decoded;
		}

		const unsigned char* data = reinterpret_cast<const unsigned char*>(bytes.data());
		const size_t size = bytes.size();
		bool success = true;

		if ((size >= 3) && (data[0] == 0xEF) && (data[1] == 0xBB) && (data[2] == 0xBF))
		{
			decoded.encoding = Encoding::Utf8Bom;
			decoded.text = DecodeMultiByte(CP_UTF8, 0, bytes.substr(3), success);
			decoded.binary = !success;
			return decoded;
		}
		if ((size >= 2) && (data[0] == 0xFF) && (data[1] == 0xFE))
		{
			decoded.encoding = Encoding::Utf16LE;
			decoded.text = DecodeUtf16(data + 2, size - 2, false);
			return decoded;
		}
		if ((size >= 2) && (data[0] == 0xFE) && (data[1] == 0xFF))
		{
			decoded.encoding = Encoding::Utf16BE;
			decoded.text = DecodeUtf16(data + 2, size - 2, true);
			return decoded;
		}

		if (std::memchr(data, 0, size) != nullptr)
		{
			// the same detection of UTF-16 without BOM as the text viewer
			int test = IS_TEXT_UNICODE_STATISTICS;
			if (((size % 2) == 0) && (data[0] != 0) && (data[1] == 0) && IsTextUnicode(data, static_cast<int>((std::min)(size, Utf16DetectionSize)), &test))
			{
				decoded.encoding = Encoding::Utf16LE;
				decoded.text = DecodeUtf16(data, size, false);
				return decoded;
			}
			decoded.binary = true;
			return decoded;
		}

		decoded.text = DecodeMultiByte(CP_UTF8, MB_ERR_INVALID_CHARS, bytes, success);
		if (success)
		{
			decoded.encoding = Encoding::Utf8;
			return decoded;
		}
		decoded.encoding = Encoding::Ansi;
		decoded.text = DecodeMultiByte(CP_ACP, 0, bytes, success);
		decoded.binary = !success;
		return decoded;
	}

	const wchar_t* EncodingName(Encoding encoding)
	{
		switch (encoding)
		{
			case Encoding::Ansi:
				return L"ANSI";
			case Encoding::Utf8:
				return L"UTF-8";
			case Encoding::Utf8Bom:
				return L"UTF-8 with BOM";
			case Encoding::Utf16LE:
				return L"UTF-16 LE";
			case Encoding::Utf16BE:
				return L"UTF-16 BE";
		}
		return L"";
	}

	std::vector<Range> SplitLines(std::wstring_view text)
	{
		std::vector<Range> lines;
		size_t start = 0;
		size_t index = 0;
		while (index < text.size())
		{
			const wchar_t value = text[index];
			if ((value == L'\n') || (value == L'\r'))
			{
				lines.push_back(Range{ start, index - start });
				if ((value == L'\r') && ((index + 1) < text.size()) && (text[index + 1] == L'\n'))
				{
					++index;
				}
				++index;
				start = index;
			}
			else
			{
				++index;
			}
		}
		if (start < text.size())
		{
			lines.push_back(Range{ start, text.size() - start });
		}
		return lines;
	}

	std::vector<Hunk> DiffSequences(const std::vector<uint32_t>& left, const std::vector<uint32_t>& right, size_t budget, bool* pTruncated)
	{
		Differ differ{ left, right, budget };
		std::vector<Hunk> hunks = differ.Run();
		if (pTruncated != nullptr)
		{
			*pTruncated = differ.Truncated();
		}
		return hunks;
	}

	TextComparison CompareTexts(std::wstring leftText, std::wstring rightText)
	{
		TextComparison comparison;
		comparison.leftText = std::move(leftText);
		comparison.rightText = std::move(rightText);
		comparison.leftLines = SplitLines(comparison.leftText);
		comparison.rightLines = SplitLines(comparison.rightText);

		std::unordered_map<std::wstring_view, uint32_t> ids;
		const std::vector<uint32_t> leftIds = AssignLineIds(ids, comparison.leftText, comparison.leftLines);
		const std::vector<uint32_t> rightIds = AssignLineIds(ids, comparison.rightText, comparison.rightLines);

		const std::vector<Hunk> hunks = DiffSequences(leftIds, rightIds, LineDiffBudget, &comparison.truncated);
		BuildRows(comparison, hunks);
		AddHighlights(comparison);
		return comparison;
	}

	size_t Utf8Length(std::wstring_view text)
	{
		size_t length = 0;
		for (const wchar_t value : text)
		{
			if (value < 0x80)
			{
				length += 1;
			}
			else if (value < 0x800)
			{
				length += 2;
			}
			else if ((value >= FirstHighSurrogate) && (value <= LastSurrogate))
			{
				length += 2; // each half of a surrogate pair takes half of the four bytes
			}
			else
			{
				length += 3;
			}
		}
		return length;
	}

	PaneText BuildPaneText(const TextComparison& comparison, bool rightSide)
	{
		PaneText pane;
		const std::wstring& text = rightSide ? comparison.rightText : comparison.leftText;
		pane.utf8.reserve(text.size() + comparison.rows.size());
		pane.lineStarts.reserve(comparison.rows.size());

		for (size_t rowIndex = 0; rowIndex < comparison.rows.size(); ++rowIndex)
		{
			const Row& row = comparison.rows[rowIndex];
			if (rowIndex > 0)
			{
				pane.utf8.push_back('\n');
			}
			pane.lineStarts.push_back(pane.utf8.size());
			if (rightSide)
			{
				if (row.right != NoLine)
				{
					AppendUtf8(pane.utf8, comparison.RightLine(row.right));
				}
			}
			else if (row.left != NoLine)
			{
				AppendUtf8(pane.utf8, comparison.LeftLine(row.left));
			}
		}

		for (const Highlight& highlight : comparison.highlights)
		{
			if (highlight.rightSide != rightSide)
			{
				continue;
			}
			const Row& row = comparison.rows[highlight.row];
			const std::wstring_view line = rightSide ? comparison.RightLine(row.right) : comparison.LeftLine(row.left);
			const size_t start = pane.lineStarts[highlight.row] + Utf8Length(line.substr(0, highlight.range.start));
			pane.highlights.push_back(Range{ start, Utf8Length(line.substr(highlight.range.start, highlight.range.length)) });
		}
		return pane;
	}
}
