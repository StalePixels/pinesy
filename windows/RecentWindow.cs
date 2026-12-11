// license:BSD-3-Clause
// copyright-holders:D. Rimron-Soutter
//
// The recent configurations, shown at a launch with no document to
// open: newest first. Run opens the selected file and runs it, Run with
// Debugger runs it with the debugger, and Edit only opens it. Enter and
// a double click do the same as Run.

using System.Text.Json.Nodes;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Input;
using Microsoft.UI.Xaml.Media;
using Microsoft.UI.Xaml.Media.Imaging;
using Windows.System;

namespace Pinesy;

internal sealed class RecentWindow
{
	private enum Start { Edit, Run, Debug }

	private readonly App m_app;
	private readonly List<string> m_paths = [];
	private readonly ListView m_list;
	private readonly Button m_run;
	private readonly Button m_debug;
	private readonly Button m_edit;

	public Window Window { get; }

	public RecentWindow(App app, JsonArray entries)
	{
		m_app = app;
		Window = new Window { Title = "Recent Configurations – Pinesy", ExtendsContentIntoTitleBar = true };
		Window.AppWindow.SetIcon(Path.Combine(Core.ProgramFolder, "Assets", "Pinesy.ico"));
		double scale = Native.Win32.GetDpiForWindow(WinRT.Interop.WindowNative.GetWindowHandle(Window)) / 96.0;
		Window.AppWindow.Resize(new Windows.Graphics.SizeInt32((int)(600 * scale), (int)(460 * scale)));
		Window.SystemBackdrop = new MicaBackdrop();

		var titleBar = new TitleBar
		{
			Title = "Recent Configurations",
			IconSource = new ImageIconSource { ImageSource = new BitmapImage(new Uri(Path.Combine(Core.ProgramFolder, "Assets", "Pinesy.ico"))) },
		};

		m_list = new ListView { SelectionMode = ListViewSelectionMode.Single, Margin = new Thickness(12, 0, 12, 0) };
		var document = new Uri(Path.Combine(Core.ProgramFolder, "Assets", "PinesyDocument.ico"));
		foreach (var entry in entries)
		{
			string path = entry?["path"]?.GetValue<string>() ?? "";
			m_paths.Add(path);
			var row = new Grid { ColumnSpacing = 12, Padding = new Thickness(0, 8, 0, 8) };
			row.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
			row.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
			row.Children.Add(new Image { Source = new BitmapImage(document) { DecodePixelWidth = 32 }, Width = 32, Height = 32 });
			var texts = new StackPanel { VerticalAlignment = VerticalAlignment.Center };
			texts.Children.Add(new TextBlock { Text = entry?["name"]?.GetValue<string>() ?? "", TextTrimming = TextTrimming.CharacterEllipsis });
			texts.Children.Add(new TextBlock { Text = entry?["folder"]?.GetValue<string>() ?? "", Opacity = 0.7,
				TextTrimming = TextTrimming.CharacterEllipsis, Style = (Style)Application.Current.Resources["CaptionTextBlockStyle"] });
			Grid.SetColumn(texts, 1);
			row.Children.Add(texts);
			ToolTipService.SetToolTip(row, path);
			Microsoft.UI.Xaml.Automation.AutomationProperties.SetName(row, entry?["name"]?.GetValue<string>() ?? "");
			m_list.Items.Add(row);
		}
		m_list.SelectionChanged += (_, _) => UpdateButtons();
		m_list.DoubleTapped += (_, _) => OpenSelected(Start.Run);
		m_list.KeyDown += (_, e) =>
		{
			if (e.Key == VirtualKey.Enter)
			{
				e.Handled = true;
				OpenSelected(Start.Run);
			}
		};

		// Create a New Machine…, then Edit, Run with Debugger and Run
		var create = new Button { Content = "Create a New Machine…" };
		create.Click += (_, _) => m_app.NewConfiguration();
		m_edit = new Button { Content = "Edit" };
		m_edit.Click += (_, _) => OpenSelected(Start.Edit);
		m_debug = new Button { Content = "Run with Debugger" };
		m_debug.Click += (_, _) => OpenSelected(Start.Debug);
		m_run = new Button { Content = "Run", Style = (Style)Application.Current.Resources["AccentButtonStyle"] };
		m_run.Click += (_, _) => OpenSelected(Start.Run);
		var buttons = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8, HorizontalAlignment = HorizontalAlignment.Right };
		buttons.Children.Add(m_edit);
		buttons.Children.Add(m_debug);
		buttons.Children.Add(m_run);
		var bar = new Grid { Padding = new Thickness(24, 16, 24, 16),
			Background = (Brush)Application.Current.Resources["LayerFillColorDefaultBrush"] };
		bar.Children.Add(create);
		bar.Children.Add(buttons);

		var root = new Grid();
		root.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
		root.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
		root.RowDefinitions.Add(new RowDefinition { Height = new GridLength(1, GridUnitType.Star) });
		root.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
		root.Children.Add(titleBar);
		var updateBar = new UpdateBar(app.Updates, Window).Bar;
		Grid.SetRow(updateBar, 1);
		root.Children.Add(updateBar);
		Grid.SetRow(m_list, 2);
		root.Children.Add(m_list);
		Grid.SetRow(bar, 3);
		root.Children.Add(bar);
		Window.Content = root;
		Window.SetTitleBar(titleBar);

		if (m_paths.Count > 0)
			m_list.SelectedIndex = 0;
		UpdateButtons();
	}

	public void Activate()
	{
		Window.Activate();
		if (m_list.ContainerFromIndex(Math.Max(0, m_list.SelectedIndex)) is ListViewItem item)
			item.Focus(FocusState.Programmatic);
		else
			m_list.Focus(FocusState.Programmatic);
	}

	private void UpdateButtons()
	{
		bool selected = m_list.SelectedIndex >= 0;
		m_edit.IsEnabled = selected;
		m_run.IsEnabled = selected;
		m_debug.IsEnabled = selected;
	}

	private void OpenSelected(Start start)
	{
		int index = m_list.SelectedIndex;
		if (index < 0 || index >= m_paths.Count)
			return;
		// opening the file closes this window
		ConfigurationWindow? window = m_app.OpenFile(m_paths[index]);
		if (window != null && start != Start.Edit)
			window.Run(start == Start.Debug);
	}
}
