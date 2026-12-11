// license:BSD-3-Clause
// copyright-holders:D. Rimron-Soutter
//
// One of MAME's debug views in a WinUI control: the grid of characters
// the engine gives (pinesy_debug_view_data()), drawn with Win2D in
// MAME's debugger font (-debugger_font, -debugger_font_size), with scroll
// bars over the whole view. Keys and clicks go to the view, as in MAME's
// own debuggers. A right click, the Menu key or Shift+F10 opens the
// view's context menu. The colours follow the app's theme, light or dark.

using System.Runtime.InteropServices;
using System.Text;
using System.Xml.Linq;
using Microsoft.Graphics.Canvas.Text;
using Microsoft.Graphics.Canvas.UI.Xaml;
using Microsoft.UI;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Controls.Primitives;
using Microsoft.UI.Xaml.Input;
using Pinesy.Native;
using Windows.System;
using Windows.UI;

namespace Pinesy;

internal sealed unsafe class DebugView : Grid, IDisposable
{
	private readonly CanvasControl m_canvas = new();
	private readonly ScrollBar m_vertical = new() { Orientation = Orientation.Vertical, IndicatorMode = ScrollingIndicatorMode.MouseIndicator };
	private readonly ScrollBar m_horizontal = new() { Orientation = Orientation.Horizontal, IndicatorMode = ScrollingIndicatorMode.MouseIndicator };
	private readonly CanvasTextFormat m_format;
	private GCHandle m_self;
	private nint m_view;
	private float m_cellWidth;
	private float m_cellHeight;
	private bool m_scrolling;

	public nint Handle => m_view;

	// Raised when what the view shows changes, before it is drawn again.
	public event Action? Changed;

	// Raised after the view is brought up to date and drawn again.
	public event Action? Updated;

	// Items a window adds to the view's context menu, after Copy Visible
	// and Paste.
	public Action<MenuFlyout>? ContextItems { get; set; }

	public DebugView(int type)
	{
		RowDefinitions.Add(new RowDefinition { Height = new GridLength(1, GridUnitType.Star) });
		RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
		ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
		ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
		Children.Add(m_canvas);
		SetColumn(m_vertical, 1);
		Children.Add(m_vertical);
		SetRow(m_horizontal, 1);
		Children.Add(m_horizontal);
		IsTabStop = true;
		UseSystemFocusVisuals = true;

		m_self = GCHandle.Alloc(this);
		m_view = (nint)Engine.DebugViewCreate(type, &OnChanged, (void*)GCHandle.ToIntPtr(m_self));
		m_format = Font();

		m_canvas.Draw += OnDraw;
		m_canvas.SizeChanged += (_, _) => UpdateSize();
		m_vertical.Scroll += (_, _) => Scrolled();
		m_horizontal.Scroll += (_, _) => Scrolled();
		m_canvas.PointerPressed += OnPointerPressed;
		m_canvas.PointerWheelChanged += OnPointerWheel;
		KeyDown += OnKeyDown;
		ContextRequested += (_, e) =>
		{
			// the Menu key and Shift+F10: the menu at the middle of the view;
			// a right click has opened it already
			if (!e.TryGetPosition(m_canvas, out Windows.Foundation.Point _))
				ContextMenu(new Windows.Foundation.Point(m_canvas.ActualWidth / 2, m_canvas.ActualHeight / 2));
			e.Handled = true;
		};
		ActualThemeChanged += (_, _) => m_canvas.Invalidate();
	}

	public void Dispose()
	{
		if (m_view != 0)
			Engine.DebugViewDestroy(m_view);
		m_view = 0;
		if (m_self.IsAllocated)
			m_self.Free();
		m_canvas.RemoveFromVisualTree();
	}

	// MAME's debugger font, with the Qt debugger's default: "auto", and a
	// font that Windows does not have, give Courier New, and no size gives
	// 11 points. DirectWrite takes one family, which Windows must have.
	private static CanvasTextFormat Font()
	{
		double points = 0;
		string family = Engine.Text(context => points = Engine.DebugFont(&Engine.ReceiveText, (void*)context));
		if (family.Length == 0 || family == "auto" || !CanvasTextFormat.GetSystemFontFamilies().Contains(family, StringComparer.OrdinalIgnoreCase))
			family = "Courier New";
		return new CanvasTextFormat { FontFamily = family, FontSize = (float)((points > 0 ? points : 11) * 96 / 72) };
	}

	// The view's machine has gone: nothing more is asked of it.
	public void Detach()
	{
		m_view = 0;
	}

	[UnmanagedCallersOnly]
	private static void OnChanged(void* context)
	{
		var self = (DebugView)GCHandle.FromIntPtr((nint)context).Target!;
		self.Changed?.Invoke();
		self.Refresh();
	}

	// Draws the view again and brings the scroll bars up to date.
	public void Refresh()
	{
		if (m_view == 0)
			return;
		Engine.DebugViewLayout(m_view, out pinesy_debug_view_layout_t layout);
		m_scrolling = true;
		SetBar(m_vertical, layout.total_rows, layout.rows, layout.row);
		SetBar(m_horizontal, layout.total_columns, layout.columns, layout.column);
		m_scrolling = false;
		m_canvas.Invalidate();
		Updated?.Invoke();
	}

	// The cursor of a view that has one, in the layout, with MAME's names:
	// <selection visible start_x start_y>, as MAME's own debuggers keep it.
	public void SaveSelection(XElement element)
	{
		if (m_view == 0)
			return;
		Engine.DebugViewLayout(m_view, out pinesy_debug_view_layout_t layout);
		if (layout.cursor_supported == 0)
			return;
		element.Add(new XElement("selection",
			new XAttribute("visible", layout.cursor_visible),
			new XAttribute("start_x", layout.cursor_column),
			new XAttribute("start_y", layout.cursor_row)));
	}

	public void RestoreSelection(XElement element)
	{
		if (m_view == 0 || element.Element("selection") is not XElement selection)
			return;
		Engine.DebugViewLayout(m_view, out pinesy_debug_view_layout_t layout);
		if (layout.cursor_supported == 0)
			return;
		static int Read(XElement e, string name, int value) => int.TryParse((string?)e.Attribute(name), out int read) ? read : value;
		Engine.DebugViewSetCursor(m_view, Read(selection, "visible", layout.cursor_visible),
			Read(selection, "start_x", layout.cursor_column), Read(selection, "start_y", layout.cursor_row));
		Refresh();
	}

	private static void SetBar(ScrollBar bar, int total, int shown, int position)
	{
		int maximum = Math.Max(0, total - shown);
		bar.Visibility = maximum > 0 ? Visibility.Visible : Visibility.Collapsed;
		bar.Minimum = 0;
		bar.Maximum = maximum;
		bar.ViewportSize = Math.Max(1, shown);
		bar.LargeChange = Math.Max(1, shown - 1);
		bar.SmallChange = 1;
		bar.Value = Math.Clamp(position, 0, maximum);
	}

	private void Scrolled()
	{
		if (m_scrolling || m_view == 0)
			return;
		Engine.DebugViewSetPosition(m_view, (int)m_horizontal.Value, (int)m_vertical.Value);
		Refresh();
	}

	private void Measure()
	{
		if (m_cellWidth > 0)
			return;
		using var layout = new CanvasTextLayout(Microsoft.Graphics.Canvas.CanvasDevice.GetSharedDevice(), "MMMMMMMMMM", m_format, 1000, 100);
		m_cellWidth = (float)layout.LayoutBounds.Width / 10;
		m_cellHeight = (float)layout.LayoutBounds.Height;
	}

	private void UpdateSize()
	{
		if (m_view == 0 || m_canvas.ActualWidth <= 0)
			return;
		Measure();
		int columns = Math.Max(1, (int)(m_canvas.ActualWidth / m_cellWidth));
		int rows = Math.Max(1, (int)(m_canvas.ActualHeight / m_cellHeight));
		Engine.DebugViewSetSize(m_view, columns, rows);
		Refresh();
	}

	private bool Dark => ActualTheme == ElementTheme.Dark;

	// MAME's attributes, in the app's colours
	private Color CellBackground(byte attributes)
	{
		bool dark = Dark;
		if ((attributes & Engine.DebugSelected) != 0)
			return dark ? Color.FromArgb(255, 0x70, 0x30, 0x30) : Color.FromArgb(255, 0xff, 0xc0, 0xc0);
		if ((attributes & Engine.DebugCurrent) != 0)
			return dark ? Color.FromArgb(255, 0x60, 0x58, 0x10) : Color.FromArgb(255, 0xff, 0xf0, 0x80);
		if ((attributes & Engine.DebugVisited) != 0)
			return dark ? Color.FromArgb(255, 0x20, 0x38, 0x58) : Color.FromArgb(255, 0xc8, 0xe0, 0xff);
		if ((attributes & Engine.DebugAncillary) != 0)
			return dark ? Color.FromArgb(255, 0x30, 0x30, 0x30) : Color.FromArgb(255, 0xe4, 0xe4, 0xe4);
		return dark ? Color.FromArgb(255, 0x1e, 0x1e, 0x1e) : Colors.White;
	}

	private Color CellForeground(byte attributes)
	{
		bool dark = Dark;
		Color colour = dark ? Color.FromArgb(255, 0xe0, 0xe0, 0xe0) : Colors.Black;
		if ((attributes & Engine.DebugChanged) != 0)
			colour = dark ? Color.FromArgb(255, 0xff, 0x70, 0x70) : Color.FromArgb(255, 0xc0, 0x00, 0x00);
		else if ((attributes & Engine.DebugInvalid) != 0)
			colour = dark ? Color.FromArgb(255, 0x80, 0xa0, 0xff) : Color.FromArgb(255, 0x00, 0x00, 0xa0);
		else if ((attributes & Engine.DebugComment) != 0)
			colour = dark ? Color.FromArgb(255, 0x70, 0xd0, 0x70) : Color.FromArgb(255, 0x00, 0x80, 0x00);
		if ((attributes & Engine.DebugDisabled) != 0)
			colour = Color.FromArgb(255, (byte)(colour.R / 2 + 0x40), (byte)(colour.G / 2 + 0x40), (byte)(colour.B / 2 + 0x40));
		return colour;
	}

	private void OnDraw(CanvasControl sender, CanvasDrawEventArgs args)
	{
		var session = args.DrawingSession;
		session.Clear(CellBackground(0));
		if (m_view == 0)
			return;
		Measure();
		Engine.DebugViewLayout(m_view, out pinesy_debug_view_layout_t layout);
		byte* data = Engine.DebugViewData(m_view);
		if (data == null)
			return;
		var text = new char[1];
		for (int row = 0; row < layout.rows; row++)
		{
			byte* line = data + row * layout.columns * 2;
			float y = row * m_cellHeight;
			for (int column = 0; column < layout.columns; column++)
			{
				byte ch = line[column * 2];
				byte attributes = line[column * 2 + 1];
				float x = column * m_cellWidth;
				if (attributes != 0)
					session.FillRectangle(x, y, m_cellWidth + 0.5f, m_cellHeight + 0.5f, CellBackground(attributes));
				if (ch > ' ')
				{
					text[0] = (char)ch;   // the view's text is Latin-1
					session.DrawText(new string(text), x, y, CellForeground(attributes), m_format);
				}
			}
		}
		if (layout.cursor_visible != 0 && FocusState != FocusState.Unfocused)
		{
			int column = layout.cursor_column - layout.column;
			int row = layout.cursor_row - layout.row;
			if (column >= 0 && row >= 0 && column < layout.columns && row < layout.rows)
				session.DrawRectangle(column * m_cellWidth, row * m_cellHeight, m_cellWidth, m_cellHeight, CellForeground(0));
		}
	}

	private void OnPointerPressed(object sender, PointerRoutedEventArgs e)
	{
		Focus(FocusState.Pointer);
		if (m_view == 0)
			return;
		Measure();
		var point = e.GetCurrentPoint(m_canvas);
		Engine.DebugViewLayout(m_view, out pinesy_debug_view_layout_t layout);
		int column = Math.Min((int)(point.Position.X / m_cellWidth), layout.columns - 1);
		int row = Math.Min((int)(point.Position.Y / m_cellHeight), layout.rows - 1);
		if (point.Properties.IsRightButtonPressed)
		{
			// the cursor goes to the click, then the menu opens there
			if (layout.cursor_supported != 0)
				Engine.DebugViewSetCursor(m_view, 1, layout.column + column, layout.row + row);
			Refresh();
			ContextMenu(point.Position);
		}
		else
		{
			Engine.DebugViewClick(m_view, point.Properties.IsMiddleButtonPressed ? 2 : 0, column, row);
			Refresh();
		}
		e.Handled = true;
	}

	private void ContextMenu(Windows.Foundation.Point at)
	{
		if (m_view == 0)
			return;
		var menu = new MenuFlyout();
		var copy = new MenuFlyoutItem { Text = "Copy Visible" };
		copy.Click += (_, _) => CopyVisible();
		menu.Items.Add(copy);
		var paste = new MenuFlyoutItem { Text = "Paste", IsEnabled = Shell.HasText() };
		paste.Click += (_, _) => Shell.PasteText(Type);
		menu.Items.Add(paste);
		ContextItems?.Invoke(menu);
		menu.ShowAt(m_canvas, new Microsoft.UI.Xaml.Controls.Primitives.FlyoutShowOptions { Position = at });
	}

	// Pasted text: its printable ASCII characters, as typed keys.
	private void Type(string text)
	{
		if (m_view == 0)
			return;
		foreach (Rune rune in text.EnumerateRunes())
		{
			if (rune.Value >= 32 && rune.Value <= 127)
				Engine.DebugViewChar(m_view, rune.Value);
		}
		Refresh();
	}

	// The characters shown, row by row, without the spaces at the end of a
	// row, on the clipboard.
	private void CopyVisible()
	{
		if (m_view == 0)
			return;
		Engine.DebugViewLayout(m_view, out pinesy_debug_view_layout_t layout);
		byte* data = Engine.DebugViewData(m_view);
		if (data == null)
			return;
		var text = new StringBuilder();
		for (int row = 0; row < layout.rows; row++)
		{
			var line = new StringBuilder();
			for (int column = 0; column < layout.columns; column++)
				line.Append((char)data[(row * layout.columns + column) * 2]);   // Latin-1
			text.Append(line.ToString().TrimEnd('\t', '\n', '\v', '\r', ' ')).Append('\n');
		}
		Shell.CopyText(text.ToString());
	}

	// a notch of the wheel scrolls three rows, or three columns with a
	// horizontal wheel
	private void OnPointerWheel(object sender, PointerRoutedEventArgs e)
	{
		if (m_view == 0)
			return;
		var properties = e.GetCurrentPoint(m_canvas).Properties;
		int notches = properties.MouseWheelDelta / 120;
		Engine.DebugViewLayout(m_view, out pinesy_debug_view_layout_t layout);
		int column = layout.column, row = layout.row;
		if (properties.IsHorizontalMouseWheel)
			column = Math.Clamp(column + notches * 3, 0, Math.Max(0, layout.total_columns - layout.columns));
		else
			row = Math.Clamp(row - notches * 3, 0, Math.Max(0, layout.total_rows - layout.rows));
		Engine.DebugViewSetPosition(m_view, column, row);
		Refresh();
		e.Handled = true;
	}

	private static bool Down(VirtualKey key) => (Microsoft.UI.Input.InputKeyboardSource.GetKeyStateForCurrentThread(key)
		& Windows.UI.Core.CoreVirtualKeyStates.Down) != 0;

	// The keys MAME's own debuggers give a view: the arrows, Page Up, Page
	// Down, Home and End, and hex digits, which edit memory. Each shows the
	// cursor.
	private void OnKeyDown(object sender, KeyRoutedEventArgs e)
	{
		if (m_view == 0)
			return;
		bool control = Down(VirtualKey.Control);
		bool typed = !control && !Down(VirtualKey.Menu);
		bool digit = typed && !Down(VirtualKey.Shift);   // Shift with a digit types a symbol
		int key = e.Key switch
		{
			VirtualKey.Up => Engine.DebugKeyUp,
			VirtualKey.Down => Engine.DebugKeyDown,
			VirtualKey.Left => control ? Engine.DebugKeyCtrlLeft : Engine.DebugKeyLeft,
			VirtualKey.Right => control ? Engine.DebugKeyCtrlRight : Engine.DebugKeyRight,
			VirtualKey.PageUp => Engine.DebugKeyPageUp,
			VirtualKey.PageDown => Engine.DebugKeyPageDown,
			VirtualKey.Home => control ? Engine.DebugKeyCtrlHome : Engine.DebugKeyHome,
			VirtualKey.End => control ? Engine.DebugKeyCtrlEnd : Engine.DebugKeyEnd,
			>= VirtualKey.Number0 and <= VirtualKey.Number9 when digit => '0' + (e.Key - VirtualKey.Number0),
			>= VirtualKey.NumberPad0 and <= VirtualKey.NumberPad9 when typed => '0' + (e.Key - VirtualKey.NumberPad0),
			>= VirtualKey.A and <= VirtualKey.F when typed => 'a' + (e.Key - VirtualKey.A),
			_ => 0,
		};
		if (key == 0)
			return;
		Engine.DebugViewLayout(m_view, out pinesy_debug_view_layout_t layout);
		if (layout.cursor_supported != 0)
			Engine.DebugViewSetCursor(m_view, 1, layout.cursor_column, layout.cursor_row);
		Engine.DebugViewChar(m_view, key);
		Refresh();
		e.Handled = true;
	}
}
