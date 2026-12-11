// license:BSD-3-Clause
// copyright-holders:D. Rimron-Soutter
//
// The out-of-date notice, as a bar at the top of a window: the core's
// texts, Update, Never Remind for This Version and Never Remind Again.
// Closing the bar chooses nothing; the next start looks again. Every
// window with a bar shows the same notice, and a choice in one closes
// them all.

using System.Text.Json.Nodes;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Pinesy.Native;

namespace Pinesy;

internal sealed class UpdateBar
{
	private readonly Updates m_updates;

	public InfoBar Bar { get; } = new()
	{
		Severity = InfoBarSeverity.Informational,
		IsOpen = false,
		Margin = new Thickness(12, 4, 12, 4),
	};

	public UpdateBar(Updates updates, Window window)
	{
		m_updates = updates;
		Bar.CloseButtonClick += (_, _) => m_updates.Choose(-1);
		m_updates.NoticeChanged += Update;
		window.Closed += (_, _) => m_updates.NoticeChanged -= Update;
		Update();
	}

	private void Update()
	{
		if (m_updates.Notice is not (_, JsonObject texts))
		{
			Bar.IsOpen = false;
			return;
		}
		string Text(string key) => texts[key]?.GetValue<string>() ?? "";
		Bar.Title = Text("title");
		Bar.Message = Text("message");
		var update = new Button { Content = Text("update"), Style = (Style)Application.Current.Resources["AccentButtonStyle"] };
		update.Click += (_, _) => m_updates.Choose(CoreApi.UpdateNow);
		var ignore = new Button { Content = Text("ignoreBuild") };
		ignore.Click += (_, _) => m_updates.Choose(CoreApi.UpdateIgnoreBuild);
		var never = new Button { Content = Text("neverRemind") };
		never.Click += (_, _) => m_updates.Choose(CoreApi.UpdateNeverRemind);
		Bar.Content = new StackPanel
		{
			Orientation = Orientation.Horizontal,
			Spacing = 8,
			Margin = new Thickness(0, 0, 0, 12),
			Children = { update, ignore, never },
		};
		Bar.IsOpen = true;
	}
}
