// license:BSD-3-Clause
// copyright-holders:D. Rimron-Soutter
//
// The machine picker: makers at the left, their machines at the right,
// and a search over every machine's name, maker, model and ROM variant
// name (the core's catalogue and search). A double click or Enter on a
// machine chooses it.

using System.Text.Json.Nodes;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;

namespace Pinesy;

internal static class MachinePicker
{
	private const string RunningTip = "A machine is running. Choose when it stops.";

	// The chosen machine, or null when the picker was cancelled.
	public static async Task<JsonObject?> Choose(App app, Window owner)
	{
		JsonArray sections = app.Core.Catalogue;
		var shown = new List<JsonObject>();
		JsonObject? chosen = null;

		var search = new AutoSuggestBox
		{
			PlaceholderText = "Search machines",
			QueryIcon = new SymbolIcon(Symbol.Find),
			Margin = new Thickness(0, 0, 0, 12),
		};
		var makers = new ListView { SelectionMode = ListViewSelectionMode.Single, Width = 220 };
		foreach (var maker in sections)
			makers.Items.Add(maker?["name"]?.GetValue<string>() ?? "");
		var machines = new ListView { SelectionMode = ListViewSelectionMode.Single, IsItemClickEnabled = false };
		var empty = new TextBlock { HorizontalAlignment = HorizontalAlignment.Center, VerticalAlignment = VerticalAlignment.Center,
			TextAlignment = TextAlignment.Center, Opacity = 0.7, Visibility = Visibility.Collapsed };
		var right = new Grid();
		right.Children.Add(machines);
		right.Children.Add(empty);

		var body = new Grid { ColumnSpacing = 12 };
		body.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
		body.RowDefinitions.Add(new RowDefinition { Height = new GridLength(1, GridUnitType.Star) });
		body.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
		body.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
		Grid.SetColumnSpan(search, 2);
		body.Children.Add(search);
		Grid.SetRow(makers, 1);
		body.Children.Add(makers);
		Grid.SetRow(right, 1);
		Grid.SetColumn(right, 1);
		body.Children.Add(right);
		body.Width = 760;
		body.Height = 460;

		var dialog = new ContentDialog
		{
			Title = "Choose a Machine",
			Content = body,
			PrimaryButtonText = "Choose",
			CloseButtonText = "Cancel",
			DefaultButton = ContentDialogButton.Primary,
			XamlRoot = owner.Content.XamlRoot,
		};
		dialog.Resources["ContentDialogMaxWidth"] = 900.0;
		dialog.Resources["ContentDialogMaxHeight"] = 760.0;

		bool searching = false;
		int section = 0;

		void UpdateChoose()
		{
			bool running = app.Runner.Running;
			dialog.IsPrimaryButtonEnabled = machines.SelectedIndex >= 0 && !running;
			ToolTipService.SetToolTip(dialog, running ? RunningTip : null);
		}

		void ShowMachines()
		{
			machines.Items.Clear();
			shown.Clear();
			bool showsMaker = true;
			if (searching)
			{
				foreach (var machine in app.Core.Search(search.Text))
					if (machine is JsonObject item)
						shown.Add(item);
			}
			else if (section >= 0 && section < sections.Count)
			{
				foreach (var machine in sections[section]?["machines"] as JsonArray ?? [])
					if (machine is JsonObject item)
						shown.Add(item);
				showsMaker = sections[section]?["showsMaker"]?.GetValue<bool>() == true;
			}
			foreach (var machine in shown)
				machines.Items.Add(Row(machine, showsMaker));
			if (shown.Count == 0)
				empty.Text = searching ? "No results found\nTry a different search." : "No machines\nThe emulator reported no machines.";
			empty.Visibility = shown.Count == 0 ? Visibility.Visible : Visibility.Collapsed;
			UpdateChoose();
		}

		makers.SelectionChanged += (_, _) =>
		{
			if (searching || makers.SelectedIndex < 0)
				return;
			section = makers.SelectedIndex;
			ShowMachines();
		};
		search.TextChanged += (_, _) =>
		{
			// while searching, the results come from every maker
			searching = search.Text.Trim(' ', '\t').Length > 0;
			makers.IsEnabled = !searching;
			if (searching)
				makers.SelectedIndex = -1;
			else if (section < sections.Count)
				makers.SelectedIndex = section;
			ShowMachines();
		};
		machines.SelectionChanged += (_, _) => UpdateChoose();
		machines.DoubleTapped += (_, _) =>
		{
			if (machines.SelectedIndex >= 0 && !app.Runner.Running)
			{
				chosen = shown[machines.SelectedIndex];
				dialog.Hide();
			}
		};
		dialog.PrimaryButtonClick += (_, _) =>
		{
			if (machines.SelectedIndex >= 0)
				chosen = shown[machines.SelectedIndex];
		};
		app.Runner.Changed += UpdateChoose;

		if (sections.Count > 0)
			makers.SelectedIndex = 0;
		else
			ShowMachines();

		try
		{
			await Shell.ShowDialog(dialog);
		}
		finally
		{
			app.Runner.Changed -= UpdateChoose;
		}
		return chosen != null && !app.Runner.Running ? chosen : null;
	}

	private static Grid Row(JsonObject machine, bool showsMaker)
	{
		var row = new Grid { ColumnSpacing = 12, Padding = new Thickness(0, 6, 0, 6) };
		Microsoft.UI.Xaml.Automation.AutomationProperties.SetName(row, machine["name"]?.GetValue<string>() ?? "");
		row.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
		row.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
		row.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
		var texts = new StackPanel();
		texts.Children.Add(new TextBlock { Text = machine["name"]?.GetValue<string>() ?? "", TextWrapping = TextWrapping.Wrap });
		string manufacturer = machine["manufacturer"]?.GetValue<string>() ?? "";
		if (showsMaker && manufacturer.Length > 0 && !manufacturer.StartsWith('<'))
			texts.Children.Add(new TextBlock { Text = manufacturer, Opacity = 0.7,
				Style = (Style)Application.Current.Resources["CaptionTextBlockStyle"] });
		row.Children.Add(texts);
		if (machine["preliminary"]?.GetValue<bool>() == true)
		{
			var partly = new TextBlock
			{
				Text = "Partly working",
				Foreground = (Brush)Application.Current.Resources["SystemFillColorCautionBrush"],
				Style = (Style)Application.Current.Resources["CaptionTextBlockStyle"],
				VerticalAlignment = VerticalAlignment.Center,
			};
			ToolTipService.SetToolTip(partly, "The emulation of this machine is not complete. Some software will not run correctly.");
			Grid.SetColumn(partly, 1);
			row.Children.Add(partly);
		}
		string year = machine["year"]?.GetValue<string>() ?? "";
		var yearText = new TextBlock { Text = year.Contains('?') ? "" : year, Opacity = 0.7, VerticalAlignment = VerticalAlignment.Center };
		Grid.SetColumn(yearText, 2);
		row.Children.Add(yearText);
		return row;
	}
}
