using System;
using Alloy.Graphics;

namespace Alloy.Sdk.UI
{
	// What a run of console text is, which picks its color (MetalOS ConsoleAttribute); from Color on, the sixteen colors a program may ask a terminal for, in their usual order
	public enum ConsoleAttribute : byte
	{
		Normal,
		Prompt,
		Punctuation,
		Error,
		Dim,
		Bright,
		Color = 16,
	}

	// Scrollback of text lines: a fixed ring that wraps long lines and drops the oldest when full, so writes never fail (MetalOS TextBuffer). Text goes in at the cursor, which is the end of the newest line unless a program has moved it back along that line
	public sealed class TextBuffer
	{
		public const int MaxLines = 256;
		public const int MaxColumns = 160;
		private const int TabWidth = 8;

		private readonly char[] _lines = new char[MaxLines * MaxColumns];
		private readonly byte[] _attributes = new byte[MaxLines * MaxColumns];
		private readonly int[] _lengths = new int[MaxLines];
		private int _first;
		private int _last;
		private int _columns;
		private int _column;
		private byte _attribute;

		public int Columns => _columns == 0 ? MaxColumns : _columns;

		// Lines kept, including the current (last) one, so never zero
		public int LineCount => _last + 1;

		public int CurrentLength => _lengths[Slot(_last)];

		// Where on the current line the next character goes
		public int Column => _column;

		// Wrap width for text written from now on
		public void SetColumns(int columns) => _columns = columns <= 0 || columns > MaxColumns ? 0 : columns;

		public void SetAttribute(ConsoleAttribute attribute) => _attribute = (byte)attribute;

		public void Write(ReadOnlySpan<char> text)
		{
			foreach (char c in text)
				Write(c);
		}

		public void Write(char c)
		{
			if (c == '\n')
				NewLine();
			else if (c == '\r')
				_column = 0;
			else if (c == '\b')
				_column = Math.Max(_column - 1, 0);
			else if (c == '\t')
				MoveTo((_column / TabWidth + 1) * TabWidth);
			else if (c >= ' ' && c <= '~')
				Put(c);
		}

		// Removes the last character of the current line, which the cursor is then after; false if the line is empty
		public bool Backspace()
		{
			int slot = Slot(_last);
			if (_lengths[slot] == 0)
				return false;
			_column = --_lengths[slot];
			return true;
		}

		// Moves the cursor along the current line; past the end of what is written the gap fills with spaces
		public void MoveTo(int column)
		{
			int slot = Slot(_last);
			_column = Math.Clamp(column, 0, Columns - 1);
			while (_lengths[slot] < _column)
			{
				_attributes[slot * MaxColumns + _lengths[slot]] = _attribute;
				_lines[slot * MaxColumns + _lengths[slot]++] = ' ';
			}
		}

		// Drops what the current line holds from the cursor on
		public void EraseToEnd()
		{
			int slot = Slot(_last);
			_lengths[slot] = Math.Min(_lengths[slot], _column);
		}

		public void Clear()
		{
			_first = 0;
			_last = 0;
			_lengths[0] = 0;
			_column = 0;
		}

		// Index 0 is the oldest line kept
		public ReadOnlySpan<char> Line(int index) => new ReadOnlySpan<char>(_lines, Slot(index) * MaxColumns, _lengths[Slot(index)]);

		public ReadOnlySpan<byte> Attributes(int index) => new ReadOnlySpan<byte>(_attributes, Slot(index) * MaxColumns, _lengths[Slot(index)]);

		private int Slot(int index) => (_first + index) % MaxLines;

		private void Put(char c)
		{
			if (_column >= Columns)
				NewLine();
			int slot = Slot(_last);
			_attributes[slot * MaxColumns + _column] = _attribute;
			_lines[slot * MaxColumns + _column++] = c;
			_lengths[slot] = Math.Max(_lengths[slot], _column);
		}

		private void NewLine()
		{
			if (_last == MaxLines - 1)
				_first = (_first + 1) % MaxLines;
			else
				_last++;
			_lengths[Slot(_last)] = 0;
			_column = 0;
		}
	}

	// Terminal-style text area: the newest lines that fit (or older ones when scrolled back), a blinking cursor and a scrollbar (MetalOS UI/Console.h)
	public sealed class ConsoleView : Control
	{
		private const int PaddingX = 14;
		private const int PaddingY = 12;
		private const int ScrollbarSpace = 34;
		private const int LineHeight = 20;

		public readonly TextBuffer Text;
		public int Scroll;
		public bool ShowCursor = true;

		public ConsoleView(TextBuffer text, Rectangle bounds) : base(bounds)
		{
			Text = text;
			Background = Theme.IronDeep;
			Text.SetColumns(Cells(bounds.Width));
		}

		public int Rows => Bounds.Height > 2 * PaddingY ? (Bounds.Height - 2 * PaddingY) / LineHeight : 0;

		// New text wraps at the new width; lines already written keep theirs
		public void SetBounds(Rectangle bounds)
		{
			Bounds = bounds;
			Text.SetColumns(Cells(bounds.Width));
		}

		// Moves the view back (positive) or toward the newest lines (negative)
		public void ScrollBy(int lines)
		{
			Scroll = Math.Max(Scroll + lines, 0);
			ClampScroll();
		}

		public override void Draw(in Surface surface)
		{
			surface.FillRectangle(Bounds.X, Bounds.Y, Bounds.Width, Bounds.Height, Background);
			ClampScroll();
			int rows = Rows;
			int count = Text.LineCount;
			int end = count - Scroll;
			int first = end > rows ? end - rows : 0;
			int y = Bounds.Y + PaddingY;
			for (int i = first; i < end; i++)
			{
				DrawLine(surface, Bounds.X + PaddingX, y, i);
				y += LineHeight;
			}

			// A blinking block where the next character goes on the newest line, when it's in view
			if (ShowCursor && Scroll == 0 && Kernel.TickCount / 530 % 2 == 0 && end > first)
				surface.FillRectangle(Bounds.X + PaddingX + Text.Column * Theme.Glyph, y - LineHeight, Theme.Glyph, Theme.Glyph, Theme.Ember);
			DrawScrollbar(surface, rows, count);
		}

		// Character cells across a width, inside the padding and clear of the scrollbar
		private static int Cells(int pixels) => pixels > PaddingX + ScrollbarSpace ? (pixels - PaddingX - ScrollbarSpace) / Theme.Glyph : 1;

		// The sixteen colors, dark ones first, picked to read on the console's background, where black would not show
		private static readonly uint[] s_colors = { 0x5C6068, 0xD9534F, 0x7FB069, 0xE0B050, 0x5B9BD5, 0xB07CC6, 0x4FB8B0, 0xC8CCD4, 0x8A8F98, 0xFF6B66, 0x9BD67F, 0xFFD166, 0x7DB8F2, 0xD19AE8, 0x6FE0D6, 0xFFFFFF };

		private static uint AttributeColor(byte attribute) => attribute >= (byte)ConsoleAttribute.Color && attribute < (byte)ConsoleAttribute.Color + 16 ? s_colors[attribute - (byte)ConsoleAttribute.Color] : (ConsoleAttribute)attribute switch
		{
			ConsoleAttribute.Prompt => Theme.EmberText,
			ConsoleAttribute.Punctuation => Theme.Steel,
			ConsoleAttribute.Error => Theme.ErrorText,
			ConsoleAttribute.Dim => Theme.Muted,
			ConsoleAttribute.Bright => Theme.Bone,
			_ => Theme.Text,
		};

		private void ClampScroll()
		{
			int most = Math.Max(Text.LineCount - Rows, 0);
			if (Scroll > most)
				Scroll = most;
		}

		// One line, as runs of characters that share an attribute
		private void DrawLine(in Surface surface, int x, int y, int index)
		{
			ReadOnlySpan<char> line = Text.Line(index);
			ReadOnlySpan<byte> attributes = Text.Attributes(index);
			int start = 0;
			while (start < line.Length)
			{
				int end = start + 1;
				while (end < line.Length && attributes[end] == attributes[start])
					end++;
				surface.DrawText(x + start * Theme.Glyph, y, line.Slice(start, end - start), AttributeColor(attributes[start]), Theme.TextScale);
				start = end;
			}
		}

		// A thin track down the right edge, with a thumb for the part in view
		private void DrawScrollbar(in Surface surface, int rows, int count)
		{
			if (Bounds.Height <= 2 * PaddingY)
				return;
			int trackX = Bounds.X + Bounds.Width - 16, trackY = Bounds.Y + PaddingY, trackHeight = Bounds.Height - 2 * PaddingY;
			surface.FillRectangle(trackX, trackY, 8, trackHeight, 0x16171A);
			int thumbHeight = trackHeight;
			int thumbY = trackY;
			if (count > rows && rows != 0)
			{
				int most = count - rows;
				thumbHeight = Math.Max((int)((long)trackHeight * rows / count), 24);
				thumbY = trackY + (int)((long)(trackHeight - thumbHeight) * (most - Scroll) / most);
			}
			surface.FillRectangle(trackX, thumbY, 8, thumbHeight, 0x3A3D44);
			surface.DrawBevel(trackX, thumbY, 8, thumbHeight, 0x50545C, 0x3A3D44);
		}
	}
}
