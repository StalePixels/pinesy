// license:BSD-3-Clause
// copyright-holders:D. Rimron-Soutter
//============================================================
//
//  debughost.cpp - MAME's debugger, with windows the host draws
//
//  The debugger module "windows" on Windows, macOS and Linux: the
//  host app makes the debugger's windows, and draws MAME's debug
//  views in them through the C interface in pinesy.h
//  (pinesy_debug_*). A view is MAME's own debug_view: a grid of
//  characters with attributes, which every MAME debugger draws. On
//  Linux the KDE app is the host; the engine with the GTK debugger
//  (PINESY_DEBUG_GTK) leaves this module out.
//
//  MAME's own Win32 debugger needs the Windows OSD's build, so
//  the engine leaves out src/osd/modules/debugger/debugwin.cpp
//  and this module stands in its place, under its module name
//  DEBUG_WINDOWS. On macOS the engine leaves out MAME's Cocoa
//  debugger too, and this file gives its DEBUG_OSX a module that
//  is never supported, so "-debugger osx" picks another. In a run
//  with -debug and no debugger host this module is not supported
//  either, and MAME picks another debugger.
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
//  so a stopped machine takes no CPU time: on Windows for a
//  message, on macOS for the main run loop's next source. On
//  Linux the engine knows nothing of the host's toolkit, so the
//  host's pump does the wait.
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
#include "debug/points.h"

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

#if defined(_WIN32)
#include <windows.h>
#elif defined(__APPLE__)
#include <CoreFoundation/CoreFoundation.h>
#endif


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
		{
#if defined(_WIN32)
			MsgWaitForMultipleObjectsEx(0, nullptr, 10, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
#elif defined(__APPLE__)
			CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.010, true);
#endif
		}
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

#if defined(__APPLE__)
namespace osd { namespace { MODULE_NOT_SUPPORTED(debugger_osx, OSD_DEBUG_PROVIDER, "osx") } }
MODULE_DEFINITION(DEBUG_OSX, osd::debugger_osx)
#endif


//============================================================
//  the C interface
//============================================================

namespace {

// text as a JSON string, quoted; control characters are left out
void json_string(std::string &json, std::string_view text)
{
	json += '"';
	for (char c : text)
	{
		if ((c == '"') || (c == '\\'))
			json += '\\';
		if (static_cast<unsigned char>(c) >= 0x20)
			json += c;
	}
	json += '"';
}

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
		view->view->process_click(button + DCK_LEFT_CLICK, debug_view_xy(column, row));   // DCK_LEFT_CLICK, DCK_RIGHT_CLICK, DCK_MIDDLE_CLICK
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
		json_string(json, v.source(i)->name());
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

namespace {

debug_view_memory *memory_debug_view(pinesy_debug_view *view)
{
	return (view && view->view && (view->view->type() == DVT_MEMORY)) ? &downcast<debug_view_memory &>(*view->view) : nullptr;
}

debug_view_disasm *disassembly_debug_view(pinesy_debug_view *view)
{
	return (view && view->view && (view->view->type() == DVT_DISASSEMBLY)) ? &downcast<debug_view_disasm &>(*view->view) : nullptr;
}

} // anonymous namespace

extern "C" void pinesy_debug_view_expression(pinesy_debug_view *view, pinesy_text_fn fn, void *context)
{
	std::string expression;
	if (debug_view_disasm *const disasm = disassembly_debug_view(view))
		expression = disasm->expression();
	else if (debug_view_memory *const memory = memory_debug_view(view))
		expression = memory->expression();
	if (fn)
		fn(context, expression.c_str());
}

extern "C" void pinesy_debug_view_memory(pinesy_debug_view *view, pinesy_debug_memory_t *memory)
{
	if (!memory)
		return;
	std::memset(memory, 0, sizeof(*memory));
	debug_view_memory *const m = memory_debug_view(view);
	if (!m)
		return;
	memory->format = int(m->get_data_format());
	memory->chunks_per_row = int(m->chunks_per_row());
	memory->reverse = m->reverse() ? 1 : 0;
	memory->physical = m->physical() ? 1 : 0;
	memory->radix = m->address_radix();
}

extern "C" void pinesy_debug_view_set_address_radix(pinesy_debug_view *view, int radix)
{
	if (debug_view_memory *const m = memory_debug_view(view))
		m->set_address_radix(radix);
}

// as MAME's Qt debugger finds it for its memory view's context menu
extern "C" int pinesy_debug_view_memory_last_pc(pinesy_debug_view *view, pinesy_text_fn fn, void *context)
{
	debug_view_memory *const m = memory_debug_view(view);
	if (!m || !m->cursor_visible())
		return -1;
	auto const &source = downcast<debug_view_memory_source const &>(*m->source());
	auto const [mintf, spacenum] = source.space();
	if (!mintf)
		return -1;

	int known = 0;
	std::string text;
	address_space_config const *const config = mintf->logical_space_config(spacenum);
	offs_t const address = config->byte2addr(m->addressAtCursorPosition(m->cursor_position()));
	offs_t a = address & config->logaddrmask();
	address_space *tspace;
	if (!mintf->translate(spacenum, device_memory_interface::TR_READ, a, tspace))
	{
		text = "Bad address";
	}
	else
	{
		u64 value = tspace->unmap();
		auto dis = tspace->device().machine().disable_side_effects();
		switch (tspace->data_width())
		{
		case  8: value = tspace->read_byte(a);            break;
		case 16: value = tspace->read_word_unaligned(a);  break;
		case 32: value = tspace->read_dword_unaligned(a); break;
		case 64: value = tspace->read_qword_unaligned(a); break;
		}
		offs_t const pc = source.device()->debug()->track_mem_pc_from_space_address_data(tspace->spacenum(), address, value);
		if (pc != offs_t(-1))
		{
			text = util::string_format(tspace->is_octal() ? "Address %2o written at PC=%2o" : "Address %2x written at PC=%2x", address, pc);
			known = 1;
		}
		else
		{
			text = "Unknown PC";
		}
	}
	if (fn)
		fn(context, text.c_str());
	return known;
}

extern "C" int pinesy_debug_view_source_for_space(pinesy_debug_view *view, const char *tag, int space)
{
	debug_view_memory *const m = memory_debug_view(view);
	device_t *const device = (m && s_machine && tag) ? s_machine->root_device().subdevice(tag) : nullptr;
	device_memory_interface *memory;
	if (!device || !device->interface(memory) || !memory->has_space(space))
		return -1;
	address_space &target = memory->space(space);
	int index = 0;
	for (auto const &source : m->source_list())
	{
		auto const [mintf, spacenum] = downcast<debug_view_memory_source const &>(*source).space();
		if (mintf && (&mintf->space(spacenum) == &target))
			return index;
		index++;
	}
	return -1;
}

extern "C" int pinesy_debug_view_cursor(pinesy_debug_view *view, pinesy_debug_cursor_t *cursor)
{
	if (!cursor)
		return 0;
	std::memset(cursor, 0, sizeof(*cursor));
	cursor->breakpoint = -1;
	debug_view_disasm *const disasm = disassembly_debug_view(view);
	if (!disasm)
		return 0;
	if (!disasm->cursor_visible() || !disasm->source())
		return 1;
	device_t *const device = disasm->source()->device();
	cursor->visible = 1;
	cursor->address = disasm->selected_address();
	cursor->visible_cpu = (s_machine && (s_machine->debugger().console().get_visible_cpu() == device)) ? 1 : 0;
	if (debug_breakpoint const *const bp = device->debug()->breakpoint_find(cursor->address))
	{
		cursor->breakpoint = bp->index();
		cursor->breakpoint_enabled = bp->enabled() ? 1 : 0;
	}
	return 1;
}

extern "C" int pinesy_debug_view_toggle_breakpoint(pinesy_debug_view *view)
{
	debug_view_disasm *const disasm = disassembly_debug_view(view);
	if (!s_machine || !disasm || !disasm->cursor_visible())
		return 0;
	offs_t const address = disasm->selected_address();
	device_debug *const cpuinfo = disasm->source()->device()->debug();
	if (debug_breakpoint const *const bp = cpuinfo->breakpoint_find(address))
	{
		int const index = bp->index();
		cpuinfo->breakpoint_clear(index);
		s_machine->debugger().console().printf("Breakpoint %X cleared\n", index);
	}
	else
	{
		int const index = cpuinfo->breakpoint_set(address);
		s_machine->debugger().console().printf("Breakpoint %X set\n", index);
	}
	s_machine->debug_view().update_all();
	s_machine->debugger().refresh_display();
	return 1;
}

extern "C" int pinesy_debug_view_enable_breakpoint(pinesy_debug_view *view)
{
	debug_view_disasm *const disasm = disassembly_debug_view(view);
	if (!s_machine || !disasm || !disasm->cursor_visible())
		return 0;
	device_debug *const cpuinfo = disasm->source()->device()->debug();
	if (debug_breakpoint const *const bp = cpuinfo->breakpoint_find(disasm->selected_address()))
	{
		cpuinfo->breakpoint_enable(bp->index(), !bp->enabled());
		s_machine->debugger().console().printf("Breakpoint %X %s\n", u32(bp->index()), bp->enabled() ? "enabled" : "disabled");
		s_machine->debug_view().update_all();
		s_machine->debugger().refresh_display();
	}
	return 1;
}

extern "C" int pinesy_debug_view_run_to_cursor(pinesy_debug_view *view)
{
	debug_view_disasm *const disasm = disassembly_debug_view(view);
	if (!disasm || !disasm->cursor_visible())
		return 0;
	disasm->source()->device()->debug()->go(disasm->selected_address());
	return 1;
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

extern "C" double pinesy_debug_font(pinesy_text_fn fn, void *context)
{
	if (!s_machine)
	{
		if (fn)
			fn(context, OSDOPTVAL_AUTO);
		return 0.0;
	}
	osd_options const &options = downcast<osd_options const &>(s_machine->options());
	if (fn)
		fn(context, options.debugger_font());
	return options.debugger_font_size();
}

extern "C" void pinesy_debug_images(pinesy_text_fn fn, void *context)
{
	std::string json = "[";
	if (s_machine)
	{
		for (device_image_interface &image : image_interface_enumerator(s_machine->root_device()))
		{
			json += (json.size() > 1) ? ",{\"name\":" : "{\"name\":";
			json_string(json, image.device().name());
			json += ",\"file\":";
			if (image.exists())
				json_string(json, image.filename());
			else
				json += "null";
			json += "}";
		}
	}
	json += "]";
	if (fn)
		fn(context, json.c_str());
}

extern "C" int pinesy_debug_image_mount(int index, const char *file)
{
	if (!s_machine)
		return 0;
	device_image_interface *const image = image_interface_enumerator(s_machine->root_device()).byindex(index);
	if (!image)
	{
		s_machine->debugger().console().printf("Something is wrong with the mount menu.\n");
		return 0;
	}
	std::string const filename = file ? file : "";
	auto [error, message] = image->load(filename);
	if (error)
	{
		s_machine->debugger().console().printf("Image could not be mounted: %s\n", !message.empty() ? message : error.message());
		return 0;
	}
	s_machine->debugger().console().printf("Image %s mounted successfully.\n", filename);
	return 1;
}

extern "C" int pinesy_debug_image_unmount(int index)
{
	if (!s_machine)
		return 0;
	device_image_interface *const image = image_interface_enumerator(s_machine->root_device()).byindex(index);
	if (!image)
		return 0;
	image->unload();
	s_machine->debugger().console().printf("Image successfully unmounted.\n");
	return 1;
}

namespace {

void device_json(std::string &json, device_t &device)
{
	json += "{\"tag\":";
	json_string(json, device.tag());
	json += ",\"basetag\":";
	json_string(json, device.basetag());
	json += ",\"name\":";
	json_string(json, device.name());
	json += ",\"children\":[";
	bool first = true;
	for (device_t &child : device.subdevices())
	{
		json += first ? "" : ",";
		first = false;
		device_json(json, child);
	}
	json += "]}";
}

} // anonymous namespace

extern "C" void pinesy_debug_devices(pinesy_text_fn fn, void *context)
{
	std::string json = "{}";
	if (s_machine)
	{
		json.clear();
		device_json(json, s_machine->root_device());
	}
	if (fn)
		fn(context, json.c_str());
}

extern "C" void pinesy_debug_device(const char *tag, pinesy_text_fn fn, void *context)
{
	std::string json = "{}";
	if (s_machine)
	{
		device_t *device = tag ? s_machine->root_device().subdevice(tag) : nullptr;
		if (!device)
			device = &s_machine->root_device();
		json = "{\"tag\":";
		json_string(json, device->tag());
		json += ",\"name\":";
		json_string(json, device->name());
		json += ",\"shortname\":";
		json_string(json, device->shortname());
		json += ",\"interfaces\":[";
		for (device_interface *intf = device->interfaces().first(); intf; intf = intf->interface_next())
		{
			json += (json.back() == '[') ? "" : ",";
			json_string(json, intf->interface_type());
		}
		json += "],\"spaces\":[";
		device_memory_interface *memory;
		if (device->interface(memory))
		{
			for (int i = 0; i < memory->max_space_count(); i++)
			{
				if (!memory->has_space(i))
					continue;
				address_space &space = memory->space(i);
				json += (json.back() == '[') ? "{\"index\":" : ",{\"index\":";
				json += std::to_string(space.spacenum());
				json += ",\"name\":";
				json_string(json, space.name());
				json += util::string_format(",\"data_width\":%d,\"address_width\":%d,\"address_shift\":%d,\"alignment\":%d,\"endianness\":\"%s\"}",
						space.data_width(), space.addr_width(), space.addr_shift(), space.alignment(),
						(space.endianness() == ENDIANNESS_BIG) ? "big" : "little");
			}
		}
		json += "]}";
	}
	if (fn)
		fn(context, json.c_str());
}
