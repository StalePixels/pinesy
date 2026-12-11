// license:BSD-3-Clause
// copyright-holders:D. Rimron-Soutter
//
// One of MAME's debug views in a WinUI control: the grid of characters
// the engine gives (pinesy_debug_view_data()), drawn with Win2D in a
// monospaced font, with scroll bars over the whole view. Keys and
// clicks go to the view, as in MAME's own debuggers. The colours follow
// the app's theme, light or dark.

using System.Runtime.InteropServices;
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
	// DirectWrite takes one family, and every Windows has Consolas
	private readonly CanvasTextFormat m_format = new() { FontFamily = "Consolas", FontSize = 13 };
	private GCHandle m_self;
	private nint m_view;
	private float m_cellWidth;
	private float m_cellHeight;
	private bool m_scrolling;

	public nint Handle => m_view;

	// Raised when what the view shows changes, before it is drawn again.
	public event Action? Changed;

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

		m_canvas.Draw += OnDraw;
		m_canvas.SizeChanged += (_, _) => UpdateSize();
		m_vertical.Scroll += (_, _) => Scrolled();
		m_horizontal.Scroll += (_, _) => Scrolled();
		m_canvas.PointerPressed += OnPointerPressed;
		m_canvas.PointerWheelChanged += OnPointerWheel;
		KeyDown += OnKeyDown;
		CharacterReceived += (_, e) =>
		{
			if (m_view != 0 && e.Character >= ' ' && e.Character < 0x7f)
			{
				Engine.DebugViewChar(m_view, e.Character);
				e.Handled = true;
			}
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
		int button = point.Properties.IsRightButtonPressed ? 1 : point.Properties.IsMiddleButtonPressed ? 2 : 0;
		Engine.DebugViewClick(m_view, button, (int)(point.Position.X / m_cellWidth), (int)(point.Position.Y / m_cellHeight));
		Refresh();
		e.Handled = true;
	}

	// a notch of the wheel scrolls three rows
	private void OnPointerWheel(object sender, PointerRoutedEventArgs e)
	{
		if (m_view == 0)
			return;
		int notches = e.GetCurrentPoint(m_canvas).Properties.MouseWheelDelta / 120;
		Engine.DebugViewLayout(m_view, out pinesy_debug_view_layout_t layout);
		int row = Math.Clamp(layout.row - notches * 3, 0, Math.Max(0, layout.total_rows - layout.rows));
		Engine.DebugViewSetPosition(m_view, layout.column, row);
		Refresh();
		e.Handled = true;
	}

	private void OnKeyDown(object sender, KeyRoutedEventArgs e)
	{
		if (m_view == 0)
			return;
		bool control = (Microsoft.UI.Input.InputKeyboardSource.GetKeyStateForCurrentThread(VirtualKey.Control)
			& Windows.UI.Core.CoreVirtualKeyStates.Down) != 0;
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
			_ => 0,
		};
		if (key == 0)
			return;
		Engine.DebugViewChar(m_view, key);
		Refresh();
		e.Handled = true;
	}
}
