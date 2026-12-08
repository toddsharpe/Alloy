using System;
using System.Collections.Generic;
using Alloy.Abi;
using Alloy.Graphics;
using Alloy.Sdk;
using Alloy.Sdk.UI;

namespace Alloy.Apps.Terminal
{
	// MetalOS's term.exe: a command shell in a window that runs programs with their output piped into its console and what is typed piped to them a line at a time
	internal static class Program
	{
		private const string PromptName = "alloy";
		private const string PromptMark = "> ";

		// Command lines go to the kernel in 255 bytes; the ".exe" suffix must still fit
		private const int MaxCommandLength = 100;
		private const int HistorySize = 16;

		// A line typed to a running program may be longer than a command, though it too stays on one line of the screen
		private const int MaxInputLength = 500;

		// Bounds one tick's draining, so a child that never stops writing can't starve the UI
		private const int MaxDrainPerTick = 4096;

		private static ConsoleView s_console;
		private static readonly char[] s_command = new char[MaxInputLength + 8];
		private static int s_commandLength;

		// How many of the typed characters are still the end of the line on screen: all of them, until a program writes in the middle of the typing
		private static int s_shown;
		private static readonly List<string> s_history = new List<string>();
		private static int s_historyIndex;
		private static bool s_ctrl;
		private static bool s_shift;
		private static string s_directory = "/";

		// The running child: the read ends of its stdout and stderr pipes, and its process handle
		private static long s_childOutput;
		private static long s_childErrors;
		private static long s_child;

		// Its stdin pipe: the write end, until the input is ended, and the read end too, which says how full the pipe is so that a write never waits on a program that is not reading
		private static long s_childInput;
		private static long s_childInputRead;
		private static readonly byte[] s_pending = new byte[Pipe.Capacity];
		private static int s_pendingLength;
		private static bool s_inputEnded;
		private static ProgramText s_outputText;
		private static ProgramText s_errorText;

		// Where one of a program's streams is in the text it sends, which comes in pieces: part way through a character of UTF-8 or an escape sequence, and in which color
		private sealed class ProgramText
		{
			public readonly ConsoleAttribute Plain;
			public ConsoleAttribute Attribute;
			public int State;
			public readonly int[] Parameters = new int[8];
			public int Count;
			public int Pending;
			public int Code;
			public int Color = -1;
			public bool Bright;
			public bool Dim;

			public ProgramText(ConsoleAttribute plain)
			{
				Plain = plain;
				Attribute = plain;
			}
		}

		private static int Main()
		{
			Gui gui = Gui.Create("Terminal", 160, 120, 1120, 620, WmProtocol.StyleResizable, Icons.Terminal);
			if (gui == null)
				return 1;
			gui.Background = Theme.IronDeep;
			gui.Animate = true;
			s_console = new ConsoleView(new TextBuffer(), new Rectangle(0, 0, gui.Width, gui.Height));
			gui.Add(s_console);
			Write("Alloy Terminal", ConsoleAttribute.Bright);
			Write("  type help for commands\n", ConsoleAttribute.Dim);
			ShowPrompt();
			gui.OnEvent = OnEvent;
			gui.OnTick = OnTick;
			gui.Run();
			return 0;
		}

		private static void Write(ReadOnlySpan<char> text, ConsoleAttribute attribute)
		{
			// A form feed from a program clears the screen, which is how top redraws in place
			int formFeed = text.LastIndexOf('\f');
			if (formFeed >= 0)
			{
				s_console.Text.Clear();
				s_console.Scroll = 0;
				text = text.Slice(formFeed + 1);
			}
			s_console.Text.SetAttribute(attribute);
			s_console.Text.Write(text);
			s_console.Text.SetAttribute(ConsoleAttribute.Normal);
		}

		// The prompt names the shell and the current directory: alloy:/docs>
		private static void ShowPrompt()
		{
			s_directory = Directory.Current;
			Write(PromptName, ConsoleAttribute.Prompt);
			Write(":", ConsoleAttribute.Punctuation);
			Write(s_directory, ConsoleAttribute.Dim);
			Write(PromptMark, ConsoleAttribute.Punctuation);
		}

		// Prompt and command stay on one line, so Backspace never has to cross a wrapped line
		private static int CommandLimit
		{
			get
			{
				int fit = s_console.Text.Columns - PromptName.Length - 1 - s_directory.Length - PromptMark.Length - 1;
				return Math.Max(Math.Min(fit, MaxCommandLength), 0);
			}
		}

		private static ReadOnlySpan<char> Command => new ReadOnlySpan<char>(s_command, 0, s_commandLength);

		// Starts the command with its own stdout and stderr pipes, so its errors can show in red, and a stdin pipe for what is typed while it runs; the start data tells it its streams are a terminal's. False if it couldn't be started
		private static bool Launch(string commandLine)
		{
			if (!Pipe.Create(out long outRead, out long outWrite))
				return false;
			if (!Pipe.Create(out long errRead, out long errWrite))
			{
				Kernel.Close(outRead);
				Kernel.Close(outWrite);
				return false;
			}
			if (!Pipe.Create(out long inRead, out long inWrite))
			{
				Kernel.Close(outRead);
				Kernel.Close(outWrite);
				Kernel.Close(errRead);
				Kernel.Close(errWrite);
				return false;
			}
			StartInfo info = default;
			info.StdInput = (ulong)inRead;
			info.StdOutput = (ulong)outWrite;
			info.StdError = (ulong)errWrite;
			ConsoleStart console = default;
			console.Magic = ConsoleStart.Signature;
			console.Columns = (short)s_console.Text.Columns;
			console.Rows = (short)Math.Max(s_console.Rows, 1);
			console.CursorX = (short)s_console.Text.Column;
			console.CursorY = (short)Math.Min(s_console.Text.LineCount - 1, Math.Max(s_console.Rows, 1) - 1);
			long child = Kernel.CreateProcess(commandLine, info, console);

			// The child holds its own ends now, so its exit is what ends the pipes
			Kernel.Close(outWrite);
			Kernel.Close(errWrite);
			if (child < 0)
			{
				Kernel.Close(outRead);
				Kernel.Close(errRead);
				Kernel.Close(inRead);
				Kernel.Close(inWrite);
				return false;
			}
			s_childOutput = outRead;
			s_childErrors = errRead;
			s_childInput = inWrite;
			s_childInputRead = inRead;
			s_child = child;
			s_pendingLength = 0;
			s_inputEnded = false;
			s_outputText = new ProgramText(ConsoleAttribute.Normal);
			s_errorText = new ProgramText(ConsoleAttribute.Error);
			return true;
		}

		// A character the console's font has for one it has not: the lines of a drawn box, the curled quotes and the dashes have plain ones, and anything else shows as a question mark
		private static char Plain(int code)
		{
			if (code >= 0x2500 && code <= 0x257F)
			{
				if (code == 0x2550)
					return '=';
				if (code == 0x2551)
					return '|';
				return code > 0x250B ? '+' : (code & 3) < 2 ? '-' : '|';
			}
			switch (code)
			{
				case 0xA0:
					return ' ';
				case 0x2018:
				case 0x2019:
					return '\'';
				case 0x201C:
				case 0x201D:
					return '"';
				case 0x2013:
				case 0x2014:
					return '-';
				case 0x2026:
					return '.';
				case 0xB7:
				case 0x2022:
					return '*';
				default:
					return '?';
			}
		}

		// The colors a program asks for (the m sequence): the sixteen of a terminal, bright and dim, and back to the stream's own; a background is not drawn
		private static void SetColor(ProgramText text)
		{
			for (int i = 0; i <= text.Count; i++)
			{
				int value = text.Parameters[i];
				if (value == 0)
				{
					text.Color = -1;
					text.Bright = text.Dim = false;
				}
				else if (value == 1)
				{
					text.Bright = true;
				}
				else if (value == 2)
				{
					text.Dim = true;
				}
				else if (value == 22)
				{
					text.Bright = text.Dim = false;
				}
				else if (value >= 30 && value <= 37)
				{
					text.Color = value - 30;
				}
				else if (value == 39)
				{
					text.Color = -1;
				}
				else if (value >= 90 && value <= 97)
				{
					text.Color = value - 90 + 8;
				}
				else if (value == 38 || value == 48)
				{
					// A color by number or by its red, green and blue takes the values after it: one of the sixteen is used, the rest passed over
					int kind = i < text.Count ? text.Parameters[i + 1] : 0;
					if (kind == 5 && i + 2 <= text.Count && value == 38 && text.Parameters[i + 2] < 16)
						text.Color = text.Parameters[i + 2];
					i += kind == 5 ? 2 : kind == 2 ? 4 : 0;
				}
			}
			if (text.Color >= 0)
				text.Attribute = (ConsoleAttribute)((int)ConsoleAttribute.Color + (text.Bright && text.Color < 8 ? text.Color + 8 : text.Color));
			else
				text.Attribute = text.Bright ? ConsoleAttribute.Bright : text.Dim ? ConsoleAttribute.Dim : text.Plain;
			s_console.Text.SetAttribute(text.Attribute);
		}

		// An escape sequence a program sent, by its last character. The screen here is lines that scroll, so the cursor moves along the line it is on and no further: clearing the screen, erasing in the line, a column to go to and the colors are what is done, and the rest is passed over
		private static void Control(ProgramText text, char final)
		{
			TextBuffer screen = s_console.Text;
			int first = text.Parameters[0];
			switch (final)
			{
				case 'J':
					if (first == 2 || first == 3)
					{
						screen.Clear();
						s_console.Scroll = 0;
					}
					break;

				case 'K':
					if (first == 0)
					{
						screen.EraseToEnd();
					}
					else if (first == 2)
					{
						int column = screen.Column;
						screen.MoveTo(0);
						screen.EraseToEnd();
						screen.MoveTo(column);
					}
					break;

				case 'G':
					screen.MoveTo(Math.Max(first, 1) - 1);
					break;

				case 'C':
					screen.MoveTo(screen.Column + Math.Max(first, 1));
					break;

				case 'D':
					screen.MoveTo(screen.Column - Math.Max(first, 1));
					break;

				case 'm':
					SetColor(text);
					break;
			}
		}

		// What a program wrote, onto the screen: UTF-8, with a form feed clearing the screen (which is how top redraws in place) and the escape sequences of a terminal
		private static void WriteProgram(ProgramText text, ReadOnlySpan<byte> bytes)
		{
			TextBuffer screen = s_console.Text;
			screen.SetAttribute(text.Attribute);
			foreach (byte value in bytes)
			{
				if (text.State == 1)
				{
					// After the escape: a sequence with numbers, one that ends at a bell (a title), or a single character
					text.State = value == '[' ? 2 : value == ']' ? 3 : 0;
					text.Count = 0;
					text.Parameters[0] = 0;
				}
				else if (text.State == 2)
				{
					if (value >= '0' && value <= '9')
					{
						text.Parameters[text.Count] = Math.Min(text.Parameters[text.Count] * 10 + value - '0', 9999);
					}
					else if (value == ';')
					{
						text.Count = Math.Min(text.Count + 1, text.Parameters.Length - 1);
						text.Parameters[text.Count] = 0;
					}
					else if (value >= 0x40 && value <= 0x7E)
					{
						text.State = 0;
						Control(text, (char)value);
					}
				}
				else if (text.State == 3)
				{
					text.State = value == 7 ? 0 : value == 0x1B ? 4 : 3;
				}
				else if (text.State == 4)
				{
					text.State = value == '\\' ? 0 : 3;
				}
				else if (value == 0x1B)
				{
					text.State = 1;
				}
				else if (value == '\f')
				{
					screen.Clear();
					s_console.Scroll = 0;
				}
				else if (value < 0x80)
				{
					text.Pending = 0;
					screen.Write((char)value);
				}
				else if (value >= 0xC0)
				{
					text.Pending = value >= 0xF0 ? 3 : value >= 0xE0 ? 2 : 1;
					text.Code = value & (0x3F >> text.Pending);
				}
				else if (text.Pending > 0)
				{
					text.Code = (text.Code << 6) | (value & 0x3F);
					if (--text.Pending == 0)
						screen.Write(Plain(text.Code));
				}
			}
			screen.SetAttribute(ConsoleAttribute.Normal);
		}

		// Moves what one of the child's pipes holds into the console without blocking; true once that pipe is finished
		private static bool Drain(long pipe, ProgramText text, ref int budget)
		{
			Span<byte> buffer = stackalloc byte[256];
			while (budget > 0)
			{
				long available = Pipe.Available(pipe);
				if (available <= 0)
					return available < 0;
				long read = Pipe.Read(pipe, buffer.Slice(0, (int)Math.Min(Math.Min(available, budget), 256)));
				if (read <= 0)
					return true;

				// What was typed before this is no longer the end of the line, so Backspace leaves the screen alone for it
				s_shown = 0;
				WriteProgram(text, buffer.Slice(0, (int)read));
				budget -= (int)read;
			}
			return false;
		}

		// Sends the program as much of what was typed as its pipe has room for, so the terminal never waits on a program that is not reading; once the input is ended and all of it sent, the pipe is closed, which is the end of the file to the program
		private static void SendInput()
		{
			if (s_childInput == 0)
				return;
			if (s_pendingLength != 0)
			{
				long waiting = Pipe.Available(s_childInputRead);
				int sent = waiting < 0 ? 0 : Math.Min(Pipe.Capacity - (int)waiting, s_pendingLength);
				if (sent > 0)
				{
					Pipe.Write(s_childInput, new ReadOnlySpan<byte>(s_pending, 0, sent));
					Array.Copy(s_pending, sent, s_pending, 0, s_pendingLength - sent);
					s_pendingLength -= sent;
				}
			}
			if (s_inputEnded && s_pendingLength == 0)
			{
				Kernel.Close(s_childInput);
				s_childInput = 0;
			}
		}

		// The line typed to the running program goes to it with the line end Windows programs and Alloy's own both read; more than the terminal can hold for a program that is not reading is dropped
		private static void SendLine(bool ended)
		{
			if (s_childInput == 0 || s_inputEnded)
				return;
			string typed = new string(Command);
			if (typed.Length != 0 && !ended && typed.IndexOf('\x1A') < 0)
				Remember(typed);
			byte[] bytes = System.Text.Encoding.UTF8.GetBytes(ended ? typed : typed + "\r\n");
			if (bytes.Length <= s_pending.Length - s_pendingLength)
			{
				Array.Copy(bytes, 0, s_pending, s_pendingLength, bytes.Length);
				s_pendingLength += bytes.Length;
			}
			s_commandLength = 0;
			s_shown = 0;
			s_historyIndex = s_history.Count;
			s_inputEnded = ended;
			s_console.Text.Write('\n');
			SendInput();
		}

		private static void FinishCommand()
		{
			Kernel.Close(s_childOutput);
			Kernel.Close(s_childErrors);
			Kernel.Close(s_child);
			if (s_childInput != 0)
				Kernel.Close(s_childInput);
			Kernel.Close(s_childInputRead);
			s_childOutput = s_childErrors = s_child = s_childInput = s_childInputRead = 0;
			s_commandLength = 0;
			s_shown = 0;
			s_pendingLength = 0;
			if (s_console.Text.CurrentLength != 0)
				s_console.Text.Write('\n');
			ShowPrompt();
		}

		private static void Remember(string line)
		{
			if (s_history.Count == HistorySize)
				s_history.RemoveAt(0);
			s_history.Add(line);
			s_historyIndex = s_history.Count;
		}

		// How long the line being typed may get: a command's limit at the prompt, and for a running program what is left of the line the cursor is on
		private static int TypingLimit => s_childOutput == 0 ? CommandLimit : Math.Min(s_commandLength + Math.Max(s_console.Text.Columns - 1 - s_console.Text.Column, 0), MaxInputLength);

		private static void Type(char c)
		{
			if (s_commandLength >= TypingLimit)
				return;
			s_command[s_commandLength++] = c;
			s_console.Text.Write(c);
			s_shown++;
		}

		// Takes back the last character typed, on screen too while it is still the end of the line there
		private static void Untype()
		{
			if (s_commandLength == 0)
				return;
			s_commandLength--;
			if (s_shown != 0)
			{
				s_shown--;
				s_console.Text.Backspace();
			}
		}

		// Swaps the line being typed for another (from the history), on screen too
		private static void ReplaceCommand(ReadOnlySpan<char> text)
		{
			while (s_commandLength != 0)
				Untype();
			foreach (char c in text)
				Type(c);
		}

		private static void ShowHelp()
		{
			Write("Run: ", ConsoleAttribute.Dim);
			Write("hello ps top time calc fire doom dhcp ping nettest ipctest crash\n", ConsoleAttribute.Normal);
			Write("Built in: ", ConsoleAttribute.Dim);
			Write("help clear cd pwd ls cat write append mkdir rm mv\n", ConsoleAttribute.Normal);
			Write("Keys: ", ConsoleAttribute.Dim);
			Write("Up/Down history, PgUp/PgDn scroll, Ctrl+L clear, Ctrl+V paste\n", ConsoleAttribute.Normal);
			Write("To a running program: ", ConsoleAttribute.Dim);
			Write("a line at Enter, Ctrl+Z ends its input as Windows programs take it, Ctrl+D closes it\n", ConsoleAttribute.Normal);
		}

		private static void ClearScreen()
		{
			s_console.Text.Clear();
			s_console.Scroll = 0;
			ShowPrompt();
			s_console.Text.Write(Command);
			s_shown = s_commandLength;
		}

		private static void RunCommand()
		{
			s_console.Text.Write('\n');
			if (s_commandLength == 0)
			{
				ShowPrompt();
				return;
			}
			string typed = new string(Command);
			Remember(typed);
			s_commandLength = 0;
			s_shown = 0;
			if (typed == "help")
			{
				ShowHelp();
				ShowPrompt();
				return;
			}
			if (typed == "clear")
			{
				ClearScreen();
				return;
			}
			if (RunFileCommand(typed))
			{
				if (s_console.Text.CurrentLength != 0)
					s_console.Text.Write('\n');
				ShowPrompt();
				return;
			}

			// The program name gets .exe when it has no extension, so "ps" runs ps.exe
			int space = typed.IndexOf(' ');
			string name = space < 0 ? typed : typed.Substring(0, space);
			string line = name.Contains('.') ? typed : name + ".exe" + (space < 0 ? "" : typed.Substring(space));
			if (!Launch(line))
			{
				Write(line, ConsoleAttribute.Error);
				Write(": could not run\n", ConsoleAttribute.Error);
				ShowPrompt();
			}
		}

		// The built-in file commands, through the SDK as a program would use it; false if the line isn't one
		private static bool RunFileCommand(string typed)
		{
			string[] words = typed.Split(' ', StringSplitOptions.RemoveEmptyEntries);
			string verb = words[0];
			bool isWrite = verb == "write" || verb == "append";
			if (!(verb == "cd" || verb == "pwd" || verb == "ls" || verb == "cat" || isWrite || verb == "mkdir" || verb == "rm" || verb == "mv"))
				return false;

			// Paths are relative to the current directory, which cd moves (to the root with no argument) and the prompt shows
			string first = words.Length > 1 ? words[1] : null;
			if (verb == "cd")
			{
				if (!Directory.SetCurrent(first ?? "/"))
					Fail("cd", "enter", first ?? "/");
				return true;
			}
			if (verb == "pwd")
			{
				Write(Directory.Current + "\n", ConsoleAttribute.Normal);
				return true;
			}
			if (verb == "ls")
			{
				ListFiles(first ?? ".");
				return true;
			}

			string second = words.Length > 2 ? words[2] : null;
			if (first == null || (verb == "mv" && second == null))
			{
				Write("usage: cd [dir], pwd, ls [dir], cat file, write file text, append file text, mkdir dir, rm path, mv from to\n", ConsoleAttribute.Error);
				return true;
			}

			if (verb == "cat")
				ShowFile(first);
			else if (isWrite)
				WriteText(first, RestOfLine(typed, first), verb == "append");
			else if (verb == "mkdir" && !Directory.Create(first))
				Fail("mkdir", "make", first);
			else if (verb == "rm" && !File.Delete(first))
				Fail("rm", "delete", first);
			else if (verb == "mv" && !File.Move(first, second))
				Fail("mv", "move", first);
			return true;
		}

		// write and append take the rest of the line after the file name as their text
		private static string RestOfLine(string typed, string first)
		{
			int at = typed.IndexOf(first, StringComparison.Ordinal) + first.Length;
			return typed.Substring(at).TrimStart(' ');
		}

		private static void Fail(string verb, string what, string path)
		{
			Write(verb + ": can't " + what + " " + path + "\n", ConsoleAttribute.Error);
		}

		// A directory's names a page of entries at a time, directories marked and files with their size
		private static void ListFiles(string path)
		{
			DirectoryEntry[] entries = new DirectoryEntry[16];
			ulong index = 0;
			while (true)
			{
				int listed = Directory.List(path, entries, ref index);
				if (listed < 0)
				{
					Fail("ls", "list", path);
					return;
				}

				for (int i = 0; i < listed; i++)
				{
					bool directory = entries[i].Directory != 0;
					Write((directory ? "<dir>" : entries[i].Size.ToString()).PadLeft(10) + "  ", ConsoleAttribute.Dim);
					Write(File.Name(in entries[i]), directory ? ConsoleAttribute.Prompt : ConsoleAttribute.Normal);
					s_console.Text.Write('\n');
				}
				if (listed < entries.Length)
					return;
			}
		}

		// A file's text, up to a limit so a large one doesn't stall the terminal
		private static void ShowFile(string path)
		{
			const int MaxShown = 64 * 1024;
			long handle = File.Open(path);
			if (handle <= 0)
			{
				Fail("cat", "open", path);
				return;
			}

			Span<byte> buffer = stackalloc byte[256];
			Span<char> text = stackalloc char[256];
			int shown = 0;
			long read;
			while (shown < MaxShown && (read = File.Read(handle, buffer)) > 0)
			{
				for (int i = 0; i < read; i++)
					text[i] = buffer[i] == '\r' ? ' ' : (char)buffer[i];
				Write(text.Slice(0, (int)read), ConsoleAttribute.Normal);
				shown += (int)read;
			}
			if (shown >= MaxShown && File.Read(handle, buffer.Slice(0, 1)) == 1)
				Write("\n(only the first 64 KB)", ConsoleAttribute.Dim);
			File.Close(handle);
		}

		// The text and a newline as the file's contents, or after them
		private static void WriteText(string path, string text, bool append)
		{
			string verb = append ? "append" : "write";
			long handle = File.Open(path, append ? FileAccess.Append : FileAccess.Write, append ? FileCreate.OpenAlways : FileCreate.CreateAlways);
			if (handle <= 0)
			{
				Fail(verb, "open", path);
				return;
			}

			byte[] bytes = System.Text.Encoding.ASCII.GetBytes(text + "\n");
			if (File.Write(handle, bytes) != bytes.Length)
				Fail(verb, "write", path);
			File.Close(handle);
		}

		private static void OnKey(ushort key, bool pressed)
		{
			if (key == VirtualKey.Control)
			{
				s_ctrl = pressed;
				return;
			}
			if (key == VirtualKey.Shift || key == VirtualKey.LeftShift || key == VirtualKey.RightShift)
			{
				s_shift = pressed;
				return;
			}
			if (!pressed)
				return;

			// Scrolling back works while a command runs too
			if (key == VirtualKey.Prior || key == VirtualKey.Next)
			{
				int page = Math.Max(s_console.Rows - 1, 1);
				s_console.ScrollBy(key == VirtualKey.Prior ? page : -page);
				return;
			}

			// While a command runs what is typed is a line for it, edited here and sent at Enter; once its input is ended there is nobody to type to
			bool running = s_childOutput != 0;
			if (running && (s_childInput == 0 || s_inputEnded))
				return;
			s_console.Scroll = 0;
			if (s_ctrl && key == 'L' && !running)
			{
				ClearScreen();
				return;
			}
			if (s_ctrl && key == 'V')
			{
				// The clipboard's first line joins what is being typed, up to its limit
				foreach (char c in Clipboard.GetText())
				{
					if (c == '\n' || c == '\r')
						break;
					if (c >= ' ' && c <= '~')
						Type(c);
				}
				return;
			}
			if (s_ctrl && running && (key == 'Z' || key == 'D'))
			{
				// Ctrl+Z goes to the program at the end of the line, where a Windows program takes it for the end of its input; Ctrl+D sends what was typed and closes the pipe, which is the end to any program
				s_console.Text.Write(key == 'Z' ? "^Z" : "^D");
				if (key == 'Z')
					s_command[s_commandLength++] = '\x1A';
				SendLine(key == 'D');
				return;
			}
			switch (key)
			{
				case VirtualKey.Return:
					if (running)
						SendLine(false);
					else
						RunCommand();
					break;

				case VirtualKey.Back:
					Untype();
					break;

				case VirtualKey.Up:
					if (s_historyIndex > 0)
						ReplaceCommand(s_history[--s_historyIndex]);
					break;

				case VirtualKey.Down:
					if (s_historyIndex < s_history.Count)
					{
						s_historyIndex++;
						ReplaceCommand(s_historyIndex == s_history.Count ? "" : s_history[s_historyIndex]);
					}
					break;

				default:
					char typed = KeyMap.ToChar(key, s_shift);
					if (typed != '\0')
						Type(typed);
					break;
			}
		}

		private static bool OnEvent(Gui gui, in IpcMessage message)
		{
			if (message.Type == WmProtocol.KeyDown || message.Type == WmProtocol.KeyUp)
			{
				OnKey((ushort)message.Data[1], message.Type == WmProtocol.KeyDown);
				return true;
			}
			if (message.Type == WmProtocol.Resize)
				s_console.SetBounds(new Rectangle(0, 0, gui.Width, gui.Height));
			return false;
		}

		// Every tick collects a running command's output, which is also when its end is noticed (MetalOS does this on each paint), and sends it what was typed that its pipe had no room for
		private static bool OnTick(Gui gui)
		{
			if (s_childOutput == 0)
				return false;
			SendInput();
			int budget = MaxDrainPerTick;
			bool outputDone = Drain(s_childOutput, s_outputText, ref budget);
			bool errorsDone = Drain(s_childErrors, s_errorText, ref budget);
			if (outputDone && errorsDone)
				FinishCommand();
			return true;
		}
	}
}
