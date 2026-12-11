// license:BSD-3-Clause
// copyright-holders:D. Rimron-Soutter
//
// The Error Viewer: everything the app has written to stderr since it
// started (pinesy_stderr_capture() in pinesy.h). The text is read-only
// and monospaced, can be selected and copied, and new text shows as it
// comes, with the view at the end.

using System.Runtime.InteropServices;
using System.Text;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;
using Microsoft.UI.Xaml.Media.Imaging;
using Pinesy.Native;

namespace Pinesy;

internal sealed unsafe class ErrorViewer
{
	private static ErrorViewer? s_open;

	private readonly Window m_window;
	private readonly TextBox m_text;
	private readonly StringBuilder m_pending = new();
	private ulong m_total;
	private GCHandle m_self;
	private bool m_queued;

	public static void Show(App app)
	{
		if (s_open == null)
		{
			s_open = new ErrorViewer();
			app.Track(s_open.m_window);
		}
		s_open.m_window.Activate();
	}

	private ErrorViewer()
	{
		m_window = new Window { Title = "Error Viewer – Pinesy", ExtendsContentIntoTitleBar = true };
		m_window.AppWindow.SetIcon(Path.Combine(Core.ProgramFolder, "Assets", "Pinesy.ico"));
		double scale = Win32.GetDpiForWindow(WinRT.Interop.WindowNative.GetWindowHandle(m_window)) / 96.0;
		m_window.AppWindow.Resize(new Windows.Graphics.SizeInt32((int)(760 * scale), (int)(480 * scale)));
		var titleBar = new TitleBar
		{
			Title = "Error Viewer",
			IconSource = new ImageIconSource { ImageSource = new BitmapImage(new Uri(Path.Combine(Core.ProgramFolder, "Assets", "Pinesy.ico"))) },
		};
		m_text = new TextBox
		{
			IsReadOnly = true,
			AcceptsReturn = true,
			TextWrapping = TextWrapping.NoWrap,
			FontFamily = new FontFamily("Cascadia Mono, Consolas"),
			BorderThickness = new Thickness(0),
		};
		ScrollViewer.SetHorizontalScrollBarVisibility(m_text, ScrollBarVisibility.Auto);
		ScrollViewer.SetVerticalScrollBarVisibility(m_text, ScrollBarVisibility.Auto);
		m_text.Loaded += (_, _) => ScrollToEnd();

		var root = new Grid();
		root.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
		root.RowDefinitions.Add(new RowDefinition { Height = new GridLength(1, GridUnitType.Star) });
		root.Children.Add(titleBar);
		Grid.SetRow(m_text, 1);
		root.Children.Add(m_text);
		m_window.Content = root;
		m_window.SetTitleBar(titleBar);

		// the text so far, then each new piece past it
		m_self = GCHandle.Alloc(this);
		m_total = Engine.StderrText(&OnText, (void*)GCHandle.ToIntPtr(m_self));
		Engine.StderrListen(&OnNewText, (void*)GCHandle.ToIntPtr(m_self));
		m_window.Closed += (_, _) =>
		{
			Engine.StderrListen(null, null);
			s_open = null;
			// a call already under way can still come; the handle stays
			// valid until the process ends
		};
	}

	[UnmanagedCallersOnly]
	private static void OnText(void* context, byte* text)
	{
		var self = (ErrorViewer)GCHandle.FromIntPtr((nint)context).Target!;
		self.m_text.Text = Marshal.PtrToStringUTF8((nint)text) ?? "";
	}

	// On the capture's thread: the piece goes to the window on its own
	// thread, without the part the window already has.
	[UnmanagedCallersOnly]
	private static void OnNewText(void* context, byte* text, int length, ulong total)
	{
		var self = (ErrorViewer)GCHandle.FromIntPtr((nint)context).Target!;
		lock (self.m_pending)
		{
			ulong start = total - (ulong)length;
			if (total <= self.m_total)
				return;
			int skip = start < self.m_total ? (int)(self.m_total - start) : 0;
			self.m_pending.Append(Encoding.UTF8.GetString(text + skip, length - skip));
			self.m_total = total;
			if (self.m_queued)
				return;
			self.m_queued = true;
		}
		self.m_window.DispatcherQueue.TryEnqueue(self.Flush);
	}

	private void Flush()
	{
		string text;
		lock (m_pending)
		{
			text = m_pending.ToString();
			m_pending.Clear();
			m_queued = false;
		}
		if (s_open != this || text.Length == 0)
			return;
		m_text.Text += text;
		ScrollToEnd();
	}

	private void ScrollToEnd()
	{
		m_text.Select(m_text.Text.Length, 0);
	}
}
