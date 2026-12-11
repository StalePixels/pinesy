// license:BSD-3-Clause
// copyright-holders:D. Rimron-Soutter
//
// The update bar at the top of a window: the out-of-date notice, with the
// core's texts, Update, Never Remind for This Version and Never Remind
// Again; then the download, with its progress and Cancel; the signature
// check; the wait for a running machine to stop; or why the update
// failed. Closing the notice chooses nothing; the next start looks again.
// Every window with a bar shows the same, and a choice in one closes them
// all.

using System.Text.Json.Nodes;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Pinesy.Native;

namespace Pinesy;

internal sealed class UpdateBar
{
	private readonly Updates m_updates;
	private readonly ProgressBar m_progress = new() { Minimum = 0, Maximum = 1 };
	private readonly TextBlock m_progressText = new() { Style = (Style)Application.Current.Resources["CaptionTextBlockStyle"] };

	public InfoBar Bar { get; } = new()
	{
		Severity = InfoBarSeverity.Informational,
		IsOpen = false,
		Margin = new Thickness(12, 4, 12, 4),
	};

	public UpdateBar(Updates updates, Window window)
	{
		m_updates = updates;
		Bar.CloseButtonClick += (_, _) =>
		{
			if (m_updates.State is UpdateState.Notice)
				m_updates.Choose(-1);
			else
				m_updates.Dismiss();
		};
		m_updates.StateChanged += Update;
		m_updates.ProgressChanged += UpdateProgress;
		window.Closed += (_, _) =>
		{
			m_updates.StateChanged -= Update;
			m_updates.ProgressChanged -= UpdateProgress;
		};
		Update();
	}

	private void Update()
	{
		switch (m_updates.State)
		{
		case UpdateState.Notice notice:
			ShowNotice(notice.Texts);
			break;
		case UpdateState.Downloading downloading:
			var cancel = new Button { Content = "Cancel" };
			cancel.Click += (_, _) => m_updates.Cancel();
			m_progress.IsIndeterminate = false;
			UpdateProgress();
			Show(InfoBarSeverity.Informational, $"Downloading Pi/Ne-Sy {downloading.Version}", "", false,
				Column(m_progress, m_progressText, cancel));
			break;
		case UpdateState.Checking checking:
			m_progress.IsIndeterminate = true;
			Show(InfoBarSeverity.Informational, $"Checking Pi/Ne-Sy {checking.Version}",
				"Pi/Ne-Sy checks the download's signature before it installs it.", false, Column(m_progress));
			break;
		case UpdateState.Waiting waiting:
			Show(InfoBarSeverity.Success, $"Pi/Ne-Sy {waiting.Version} is ready to install",
				"Pi/Ne-Sy closes and installs it when the machine stops.", false, null);
			break;
		case UpdateState.Failed failed:
			Show(InfoBarSeverity.Error, failed.Title, failed.Error, true, null);
			break;
		default:
			Bar.IsOpen = false;
			break;
		}
	}

	private void ShowNotice(JsonObject texts)
	{
		string Text(string key) => texts[key]?.GetValue<string>() ?? "";
		var update = new Button { Content = Text("update"), Style = (Style)Application.Current.Resources["AccentButtonStyle"] };
		update.Click += (_, _) => m_updates.Choose(CoreApi.UpdateNow);
		var ignore = new Button { Content = Text("ignoreBuild") };
		ignore.Click += (_, _) => m_updates.Choose(CoreApi.UpdateIgnoreBuild);
		var never = new Button { Content = Text("neverRemind") };
		never.Click += (_, _) => m_updates.Choose(CoreApi.UpdateNeverRemind);
		var buttons = new StackPanel
		{
			Orientation = Orientation.Horizontal,
			Spacing = 8,
			Children = { update, ignore, never },
		};
		Show(InfoBarSeverity.Informational, Text("title"), Text("message"), true, Column(buttons));
	}

	private void Show(InfoBarSeverity severity, string title, string message, bool closable, UIElement? content)
	{
		Bar.Severity = severity;
		Bar.Title = title;
		Bar.Message = message;
		Bar.IsClosable = closable;
		Bar.Content = content;
		Bar.IsOpen = true;
	}

	// The bar's content, under its title and message.
	private static StackPanel Column(params UIElement[] children)
	{
		var column = new StackPanel { Spacing = 8, Margin = new Thickness(0, 0, 0, 12) };
		foreach (UIElement child in children)
		{
			if (child is FrameworkElement element && element.Parent is Panel parent)
				parent.Children.Remove(element);
			column.Children.Add(child);
		}
		return column;
	}

	private void UpdateProgress()
	{
		m_progress.Value = m_updates.Progress;
		m_progressText.Text = m_updates.ProgressText;
	}
}
