-- license:BSD-3-Clause
-- copyright-holders:D. Rimron-Soutter
--
-- The Pinesy plugin: the Lua channel's session, and the pinesy table,
-- which every Lua chunk can use (the Lua channel, -console,
-- -autoboot_script and other plugins):
--
--   pinesy.symbols   symbols from z88dk and sjasmplus (symbols.lua)
--   pinesy.next      the Next's memory by page, and its MMU (next.lua)
--   pinesy.json      JSON text for Lua values (json.lua)
--   pinesy.yield()   lets the machine run, and goes on at the next frame
--                    or debugger wait
--   pinesy.wait_until(test, seconds)
--                    yields until test() is true; false when seconds
--                    (wall time) pass first
--   pinesy.wait_stop(seconds)
--                    yields until the debugger stops the machine, and
--                    gives the PC; nil when seconds pass first
--
-- The waits are for a coroutine: a chunk of the Lua channel is one.

local exports = {
	name = 'pinesy',
	version = '1.0.0',
	description = 'Pinesy: the Lua channel, and symbols for ZX Spectrum Next software',
	license = 'BSD-3-Clause',
	author = { name = 'D. Rimron-Soutter' } }

local plugin = exports

function plugin.startplugin()
	local channel = require('pinesy/channel')

	local pinesy = {
		symbols = require('pinesy/symbols'),
		next = require('pinesy/next'),
		json = require('pinesy/json'),
		yield = channel.yield }

	function pinesy.wait_until(test, seconds)
		local deadline = seconds and (os.time() + seconds)
		while not test() do
			if deadline and os.time() >= deadline then return false end
			channel.yield()
		end
		return true
	end

	function pinesy.wait_stop(seconds)
		local debugger = manager.machine.debugger
		if not debugger then error('pinesy.wait_stop() needs the debugger: run with -debug', 2) end
		if not pinesy.wait_until(function () return debugger.execution_state == 'stop' end, seconds) then
			return nil
		end
		return manager.machine.devices[':maincpu'].state['PC'].value
	end

	_G.pinesy = pinesy
	emu.register_periodic(function ()
		pinesy.symbols.test_stop()
		channel.poll()
	end)
end

return exports
