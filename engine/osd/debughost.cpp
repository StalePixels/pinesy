// license:BSD-3-Clause
// copyright-holders:D. Rimron-Soutter
//============================================================
//
//  debughost.cpp - MAME's debugger, with windows the host draws
//
//  The debugger module "windows" on Windows: the host app makes
//  the debugger's windows, and draws MAME's debug views in them
//  through the C interface in pinesy.h (pinesy_debug_*). A view
//  is MAME's own debug_view: a grid of characters with
//  attributes, which every MAME debugger draws.
//
//  MAME's own Win32 debugger needs the Windows OSD's build, so
//  the engine leaves out src/osd/modules/debugger/debugwin.cpp
//  and this module stands in its place, under its module name
//  DEBUG_WINDOWS. In a run with -debug and no debugger host it
//  is not supported, and MAME picks another debugger.
//
//  The host's window layout goes in MAME's debugger
//  configuration, as XML text both ways: MAME loads the
//  configuration before the first stop, and the host gets the
//  layout at that stop; MAME saves it as the machine exits,
//  while the windows are still open.
//
//  While a CPU is stopped, MAME calls wait_for_debugger again
//  and again. The first call of a stop tells the host; each call
//  runs the host's events, then waits for more for up to 10 ms,
//  so a stopped machine takes no CPU time.
//
//============================================================

#include "pinesy.h"

#include "emu.h"
#include "debugger.h"
#include "debug/debugcon.h"
#include "debug/debugcpu.h"
#include "debug/debugvw.h"
#include "debug/dvdisasm.h"
#include "debug/dvmemory.h"

#include "modules/osdmodule.h"
#include "modules/debugger/debug_module.h"
#include "modules/lib/osdobj_common.h"

#include "config.h"
#include "ioprocsvec.h"
#include "xmlfile.h"

#include <cstring>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <windows.h>


namespace {

pinesy_debugger_host s_host = {};
running_machine *s_machine = nullptr;

} // anonymous namespace


struct pinesy_debug_view
{
	debug_view *view = nullptr;
	pinesy_pump_fn changed = nullptr;
	void *context = nullptr;
};


namespace osd {

namespace {

class debug_host : public osd_module, public debug_module
{
public:
	debug_host() : osd_module(OSD_DEBUG_PROVIDER, "windows")
	{
	}

	virtual int init(osd_interface &osd, osd_options const &options) override
	{
		// the host must draw the windows; a run without the debugger
		// needs none, and gets no message about it
		return ((s_host.stop != nullptr) || !options.debug()) ? 0 : -1;
	}

	virtual void exit() override
	{
		if (s_machine && s_host.end)
			s_host.end(s_host.context);
		s_machine = nullptr;
	}

	virtual void init_debugger(running_machine &machine) override
	{
		s_machine = &machine;
		m_first = true;
		m_in_stop = false;
		m_layout.clear();
		machine.configuration().config_register("debugger",
				configuration_manager::load_delegate(&debug_host::configuration_load, this),
				configuration_manager::save_delegate(&debug_host::configuration_save, this));
	}

	virtual void wait_for_debugger(device_t &device, bool firststop) override
	{
		if (!s_machine)
			return;
		if (!m_in_stop)
		{
			m_in_stop = true;
			s_machine->debugger().console().set_visible_cpu(&device);
			if (m_first && !m_layout.empty() && s_host.restore_layout)
				s_host.restore_layout(s_host.context, m_layout.c_str());
			m_layout.clear();
			if (s_host.stop)
				s_host.stop(s_host.context, std::exchange(m_first, false) ? 1 : 0);
		}
		if (s_host.pump)
			s_host.pump(s_host.context);
		if (s_machine->debugger().cpu().is_stopped())
			MsgWaitForMultipleObjectsEx(0, nullptr, 10, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
	}

	virtual void debugger_update() override
	{
		if (!s_machine)
			return;
		if (m_in_stop && !s_machine->debugger().cpu().is_stopped())
			m_in_stop = false;
		if (s_host.update)
			s_host.update(s_host.context);
	}

private:
	// The <debugger> element of the system's configuration file, as XML
	// text, kept for the first stop.
	void configuration_load(config_type which_type, config_level level, util::xml::data_node const *parentnode)
	{
		if ((which_type != config_type::SYSTEM) || !parentnode)
			return;
		util::xml::file::ptr const file = util::xml::file::create();
		parentnode->copy_into(*file);
		std::vector<char> text;
		util::vector_read_write_adapter<char> stream(text);
		if (file->write(stream))
			m_layout.assign(text.begin(), text.end());
	}

	// The host's layout, as the children of the <debugger> element.
	void configuration_save(config_type which_type, util::xml::data_node *parentnode)
	{
		if ((which_type != config_type::SYSTEM) || !parentnode || !s_host.save_layout)
			return;
		char const *const text = s_host.save_layout(s_host.context);
		if (!text || !*text)
			return;
		util::xml::file::ptr const file = util::xml::file::string_read(text, nullptr);
		util::xml::data_node const *const debugger = file ? file->get_child("debugger") : nullptr;
		if (!debugger)
			return;
		for (util::xml::data_node const *node = debugger->get_first_child(); node; node = node->get_next_sibling())
			node->copy_into(*parentnode);
	}

	bool m_first = true;     // the machine's first stop is still to come
	bool m_in_stop = false;  // the host knows of the stop that runs
	std::string m_layout;    // the saved layout, until the first stop
};

} // anonymous namespace

} // namespace osd

MODULE_DEFINITION(DEBUG_WINDOWS, osd::debug_host)


//============================================================
//  the C interface
//============================================================

namespace {

void view_changed(debug_view &view, void *data)
{
	auto *const handle = static_cast<pinesy_debug_view *>(data);
	if (handle->changed)
		handle->changed(handle->context);
}

} // anonymous namespace

extern "C" void pinesy_set_debugger_host(const pinesy_debugger_host *host)
{
	s_host = host ? *host : pinesy_debugger_host{};
}

extern "C" pinesy_debug_view *pinesy_debug_view_create(int type, pinesy_pump_fn changed, void *context)
{
	if (!s_machine || (type < PINESY_DEBUG_CONSOLE) || (type > PINESY_DEBUG_EXCEPTION_POINTS))
		return nullptr;
	auto handle = std::make_unique<pinesy_debug_view>();
	handle->changed = changed;
	handle->context = context;
	handle->view = s_machine->debug_view().alloc_view(debug_view_type(type), view_changed, handle.get());
	if (!handle->view)
		return nullptr;
	return handle.release();
}

extern "C" void pinesy_debug_view_destroy(pinesy_debug_view *view)
{
	if (!view)
		return;
	if (s_machine && view->view)
		s_machine->debug_view().free_view(*view->view);
	delete view;
}

extern "C" void pinesy_debug_view_set_size(pinesy_debug_view *view, int columns, int rows)
{
	if (view && view->view)
		view->view->set_visible_size(debug_view_xy(columns, rows));
}

extern "C" void pinesy_debug_view_set_position(pinesy_debug_view *view, int column, int row)
{
	if (view && view->view)
		view->view->set_visible_position(debug_view_xy(column, row));
}

extern "C" void pinesy_debug_view_layout(pinesy_debug_view *view, pinesy_debug_view_layout_t *layout)
{
	if (!layout)
		return;
	std::memset(layout, 0, sizeof(*layout));
	if (!view || !view->view)
		return;
	debug_view &v = *view->view;
	debug_view_xy const total = v.total_size();
	debug_view_xy const visible = v.visible_size();
	debug_view_xy const position = v.visible_position();
	debug_view_xy const cursor = v.cursor_position();
	layout->total_columns = total.x;
	layout->total_rows = total.y;
	layout->columns = visible.x;
	layout->rows = visible.y;
	layout->column = position.x;
	layout->row = position.y;
	layout->cursor_column = cursor.x;
	layout->cursor_row = cursor.y;
	layout->cursor_visible = (v.cursor_supported() && v.cursor_visible()) ? 1 : 0;
	layout->cursor_supported = v.cursor_supported() ? 1 : 0;
}

extern "C" void pinesy_debug_view_set_cursor(pinesy_debug_view *view, int visible, int column, int row)
{
	if (!view || !view->view || !view->view->cursor_supported())
		return;
	view->view->set_cursor_visible(visible != 0);
	view->view->set_cursor_position(debug_view_xy(column, row));
}

extern "C" const unsigned char *pinesy_debug_view_data(pinesy_debug_view *view)
{
	static_assert(sizeof(debug_view_char) == 2);
	if (!view || !view->view)
		return nullptr;
	view->view->total_size();   // brings the view up to date
	return reinterpret_cast<const unsigned char *>(view->view->viewdata());
}

extern "C" void pinesy_debug_view_char(pinesy_debug_view *view, int character)
{
	if (view && view->view)
		view->view->process_char(character);
}

extern "C" void pinesy_debug_view_click(pinesy_debug_view *view, int button, int column, int row)
{
	if (view && view->view)
		view->view->process_click(button, debug_view_xy(column, row));
}

extern "C" int pinesy_debug_view_sources(pinesy_debug_view *view, pinesy_text_fn fn, void *context)
{
	if (!view || !view->view)
		return -1;
	debug_view &v = *view->view;
	int current = -1;
	std::string json = "[";
	for (unsigned i = 0; v.source(i); i++)
	{
		if (v.source(i) == v.source())
			current = int(i);
		json += i ? "," : "";
		json += '"';
		for (char c : std::string_view(v.source(i)->name()))
		{
			if ((c == '"') || (c == '\\'))
				json += '\\';
			if (static_cast<unsigned char>(c) >= 0x20)
				json += c;
		}
		json += '"';
	}
	json += "]";
	if (fn)
		fn(context, json.c_str());
	return current;
}

extern "C" int pinesy_debug_view_set_source(pinesy_debug_view *view, int index)
{
	if (!view || !view->view || (index < 0) || !view->view->source(unsigned(index)))
		return 0;
	view->view->set_source(*view->view->source(unsigned(index)));
	return 1;
}

extern "C" int pinesy_debug_view_set_source_for_cpu(pinesy_debug_view *view)
{
	if (!s_machine || !view || !view->view)
		return 0;
	device_t *const cpu = s_machine->debugger().console().get_visible_cpu();
	debug_view_source const *const source = cpu ? view->view->source_for_device(cpu) : nullptr;
	if (!source)
		return 0;
	view->view->set_source(*source);
	return 1;
}

extern "C" void pinesy_debug_view_set_expression(pinesy_debug_view *view, const char *expression)
{
	if (!view || !view->view || !expression)
		return;
	if (view->view->type() == DVT_DISASSEMBLY)
		downcast<debug_view_disasm &>(*view->view).set_expression(expression);
	else if (view->view->type() == DVT_MEMORY)
		downcast<debug_view_memory &>(*view->view).set_expression(expression);
}

extern "C" void pinesy_debug_view_set_disassembly(pinesy_debug_view *view, int right_column)
{
	if (view && view->view && (view->view->type() == DVT_DISASSEMBLY)
			&& (right_column >= DASM_RIGHTCOL_NONE) && (right_column <= DASM_RIGHTCOL_COMMENTS))
		downcast<debug_view_disasm &>(*view->view).set_right_column(disasm_right_column(right_column));
}

extern "C" void pinesy_debug_view_set_memory(pinesy_debug_view *view, int format, int chunks_per_row, int reverse, int physical)
{
	if (!view || !view->view || (view->view->type() != DVT_MEMORY))
		return;
	auto &memory = downcast<debug_view_memory &>(*view->view);
	auto const data_format = debug_view_memory::data_format(format);
	if (debug_view_memory::is_valid_format(data_format))
		memory.set_data_format(data_format);
	if (chunks_per_row > 0)
		memory.set_chunks_per_row(u32(chunks_per_row));
	memory.set_reverse(reverse != 0);
	memory.set_physical(physical != 0);
}

extern "C" int pinesy_debug_command(const char *command)
{
	if (!s_machine || !command)
		return -1;
	CMDERR const error = s_machine->debugger().console().execute_command(command, true);
	s_machine->debug_view().update_all();
	return (error.error_class() != CMDERR::NONE) ? -1 : 0;
}

extern "C" void pinesy_debug_break(void)
{
	if (s_machine)
		s_machine->debugger().debug_break();
}

extern "C" int pinesy_debug_stopped(void)
{
	return (s_machine && s_machine->debugger().cpu().is_stopped()) ? 1 : 0;
}

extern "C" void pinesy_debug_cpu_name(pinesy_text_fn fn, void *context)
{
	device_t *const cpu = s_machine ? s_machine->debugger().console().get_visible_cpu() : nullptr;
	std::string const name = cpu ? std::string(cpu->tag()) : std::string();
	if (fn)
		fn(context, name.c_str());
}
