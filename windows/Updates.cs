// license:BSD-3-Clause
// copyright-holders:D. Rimron-Soutter
//
// Updates (../app/README.md, "Updates"): a build that CI made looks once,
// at startup, for a newer build of its own track. A local build has no
// identity and never looks.

namespace Pinesy;

internal sealed class Updates
{
	private readonly App m_app;

	public Updates(App app) => m_app = app;

	public void Start()
	{
		if (!m_app.Core.UpdateChecks)
			return;
	}
}
