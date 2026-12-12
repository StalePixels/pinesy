-- license:BSD-3-Clause
-- copyright-holders:D. Rimron-Soutter
--
-- The Lua channel's session: runs each chunk that comes in on the
-- engine's socket (_pinesy_channel, engine/osd/luachannel.cpp) and
-- sends back what it printed, what it returned and its error.
--
-- Every chunk runs in one environment for the life of the process, so
-- a global that one chunk sets is there for the next. The environment
-- reads through to MAME's globals (manager, emu, pinesy). Each chunk is
-- a coroutine. A chunk that waits (pinesy.yield, pinesy.wait_until,
-- emu.wait and the other emu waits) lets the machine run, and its reply
-- goes when it ends. A connection's chunks run one at a time, in order;
-- chunks of different connections can wait at the same time.

local json = require('pinesy/json')

local channel = {}

-- a chunk that runs this long without waiting is stopped
local run_limit_seconds = 10

-- the environment the chunks share
local session

-- per coroutine: its chunk's output, and the coroutine that made it
local outputs = setmetatable({}, { __mode = 'k' })
local parents = setmetatable({}, { __mode = 'k' })

-- coroutines that pinesy.yield() left, to resume at the next poll
local waiting = {}

-- the output of the chunk a coroutine belongs to
local function output_of(co)
	while co do
		local out = outputs[co]
		if out then return out end
		co = parents[co]
	end
	return nil
end

local function capture(text)
	local out = output_of(coroutine.running())
	if out then
		out[#out + 1] = text
	else
		io.write(text)
	end
end

local function make_session()
	local env = setmetatable({}, { __index = _G })

	env.print = function (...)
		local n = select('#', ...)
		local parts = {}
		for i = 1, n do parts[i] = tostring((select(i, ...))) end
		capture(table.concat(parts, '\t') .. '\n')
	end

	local io_proxy = setmetatable({}, { __index = io })
	io_proxy.write = function (...)
		for i = 1, select('#', ...) do
			local v = select(i, ...)
			capture(type(v) == 'number' and tostring(v) or v)
		end
		return io_proxy
	end
	env.io = io_proxy

	-- a coroutine that a chunk makes prints into the chunk's output
	local co_proxy = setmetatable({}, { __index = coroutine })
	co_proxy.create = function (f)
		local co = coroutine.create(f)
		parents[co] = coroutine.running()
		return co
	end
	co_proxy.wrap = function (f)
		local co = co_proxy.create(f)
		return function (...)
			local results = table.pack(coroutine.resume(co, ...))
			if not results[1] then error(results[2], 2) end
			return table.unpack(results, 2, results.n)
		end
	end
	env.coroutine = co_proxy

	return env
end

local function reply_text(ok, output, results, err)
	local parts = {}
	if results then
		for i = 1, results.n do parts[i] = json.encode(results[i]) end
	end
	return string.format('{"ok":%s,"output":%s,"results":[%s],"error":%s}',
			ok and 'true' or 'false', json.encode(output), table.concat(parts, ','),
			err == nil and 'null' or json.encode(tostring(err)))
end

-- Resumes a chunk's coroutine, with a limit on how long it runs before
-- it waits again.
local function resume(co)
	local started = os.clock()
	debug.sethook(co, function ()
		if os.clock() - started > run_limit_seconds then
			error(string.format('the chunk ran for %d seconds without waiting; '
					.. 'a loop that waits for the machine needs pinesy.yield() or pinesy.wait_until()', run_limit_seconds), 2)
		end
	end, '', 100000)
	local ok, err = coroutine.resume(co)
	if coroutine.status(co) ~= 'dead' then
		debug.sethook(co)
	end
	if not ok then
		emu.print_error('Lua channel: ' .. tostring(err))
	end
end

-- the error and the traceback of the chunk's own calls, without the
-- frames of this file
local function traceback(err)
	local text = debug.traceback(tostring(err), 2)
	local cut = text:find("\n%s*%[C%]: in function 'xpcall'")
	if cut then text = text:sub(1, cut - 1) end
	text = text:gsub("\n%s*%[C%]: in function 'error'", '')
	text = text:gsub("\n%s*[^\n]*pinesy/channel%.lua:%d+: in hook[^\n]*", '')
	return text
end

local function start(request)
	local out = {}
	local fn, err = load(request.chunk, '=chunk', 't', session)
	if not fn then
		_pinesy_channel.reply(request.id, reply_text(false, '', nil, err))
		return
	end
	local co
	co = coroutine.create(function ()
		local results = table.pack(xpcall(fn, traceback))
		local text = table.concat(out)
		outputs[co] = nil
		if results[1] then
			_pinesy_channel.reply(request.id, reply_text(true, text, table.pack(table.unpack(results, 2, results.n)), nil))
		else
			_pinesy_channel.reply(request.id, reply_text(false, text, nil, results[2]))
		end
	end)
	outputs[co] = out
	resume(co)
end

-- Called by pinesy.yield(): the running coroutine goes on at the next
-- poll.
function channel.yield()
	local co, main = coroutine.running()
	if main then error('pinesy.yield() is for a chunk of the Lua channel, or another coroutine', 2) end
	waiting[#waiting + 1] = co
	coroutine.yield()
end

-- Called from MAME's periodic callback: each frame, and in the
-- debugger's wait loop.
function channel.poll()
	if not _pinesy_channel then return end
	if not session then session = make_session() end
	if #waiting > 0 then
		local ready = waiting
		waiting = {}
		for _, co in ipairs(ready) do
			if coroutine.status(co) == 'suspended' then resume(co) end
		end
	end
	for _, request in ipairs(_pinesy_channel.poll()) do
		start(request)
	end
end

return channel
