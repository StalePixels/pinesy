-- license:BSD-3-Clause
-- copyright-holders:D. Rimron-Soutter
--
-- Symbols from z88dk map files and sjasmplus SLD files, with where each
-- banked symbol's memory is, for the ZX Spectrum Next.
--
-- A symbol is a table:
--   name      the name; an SLD label's full name, module.label.local
--   kind      "address" or "value": a constant (z88dk const, sjasmplus
--             EQU or structure field) is a value, never an address
--   value     the number the file gives
--   address   for an address: the CPU address it was built for
--   location  for a banked address: where its memory is (kinds below)
--   offset    for a banked address: its offset in its 8K piece
--   page      for an address in a RAM page: the page
--   file, line  where it is defined
--   module, section, scope   as the file gives them (scope: "public"
--             or "local" for z88dk)
--
-- A symbol without a location is at its CPU address in whatever memory
-- the MMU maps there.
--
-- The kinds of location, each an 8K piece of the driver's SRAM
-- (next.lua):
--   { kind = "ram", page = p }           RAM page p, 0-223
--   { kind = "rom", rom = n }            ROM n, 0-3 ($0000-$3FFF)
--   { kind = "altrom", half = h }        the alternate ROM's half h, 0-1
--   { kind = "divmmc_rom" }              the DivMMC ROM ($0000-$1FFF)
--   { kind = "multiface_rom" }           the Multiface ROM ($0000-$1FFF)
--   { kind = "divmmc_ram", bank = n }    DivMMC RAM bank n ($2000-$3FFF)
-- Every location also has sram, its SRAM page.

local next = require('pinesy/next')

local symbols = {}

local page_size = 0x2000

-- the tables load() has made, in load order
local tables = {}

local function trim(s)
	return (s:gsub('^%s+', ''):gsub('%s+$', ''))
end

local function split(s, separator)
	local parts = {}
	local start = 1
	while true do
		local at = s:find(separator, start, true)
		if not at then
			parts[#parts + 1] = s:sub(start)
			return parts
		end
		parts[#parts + 1] = s:sub(start, at - 1)
		start = at + #separator
	end
end

-- a RAM page's location, with options.pages applied
local function ram_location(page, remap)
	page = remap[page] or page
	return { kind = 'ram', page = page, sram = page + next.ram_base }
end

-- Gives an entry (symbol or instruction line) its location and offset
local function place(entry, location, offset)
	entry.location = location
	entry.offset = offset
	entry.page = location.kind == 'ram' and location.page or nil
	entry.key = location.sram * page_size + offset
end

-- The memory that code at one SRAM page can run on into: a ROM's two
-- pieces, one DivMMC RAM bank, or a 16K bank of RAM
local function region(sram)
	if sram < 16 then return sram // 2 end
	if sram < next.ram_base then return sram end
	return 1000 + (sram - next.ram_base) // 2
end

--------------------------------------------------------------
-- what each kind of location does
--------------------------------------------------------------

local function mapped(s)
	return next.sram_page_of(s.address) == s.location.sram
end

-- For each kind: the debugger condition under which a CPU address is in
-- the location's memory, as far as the debugger's expressions can tell;
-- and, for a kind they cannot tell in full, a Lua test of the rest.
local kinds = {
	ram = {
		condition = function (s) return next.page_condition(s.page, s.address >> 13) end,
	},
	rom = {
		condition = function (s) return string.format(':regs_map.b@0x%02x >= 0xe0', 0x50 + (s.address >> 13)) end,
		test = mapped,
	},
	divmmc_rom = { test = mapped },
	multiface_rom = { test = mapped },
	divmmc_ram = { test = mapped },
}
kinds.altrom = kinds.rom

--------------------------------------------------------------
-- z88dk map files
--
-- name = $ADDR ; kind, scope, , module, section, file:line
--
-- A banked address is a 24-bit number with the 8K page of the start of
-- its 16K bank in the top byte and its CPU address, $C000 to $FFFF, in
-- the low 16 bits; or a 16-bit address in a section BANK_nn (16K bank
-- nn: pages 2nn and 2nn+1) or PAGE_nn (8K page nn). Constants can be
-- 64-bit: $FFFFFFFFFFFFFFFF is -1.
--------------------------------------------------------------

local function load_z88dk(text, remap)
	local list = {}
	local function banked(symbol, physical)
		place(symbol, ram_location(physical // page_size, remap), physical % page_size)
	end
	for line in text:gmatch('[^\r\n]+') do
		local name, hex, rest = line:match('^(%S+)%s*=%s*%$(%x+)%s*;(.*)$')
		if name then
			local fields = split(rest, ',')
			local kind = trim(fields[1] or '')
			local location = trim(table.concat(fields, ',', 6))
			local file, number = location:match('^(.*):(%d+)$')
			local symbol = {
				name = name,
				value = math.tointeger(tonumber('0x' .. hex)),
				scope = trim(fields[2] or ''),
				module = trim(fields[4] or ''),
				section = trim(fields[5] or ''),
				file = file or (location ~= '' and location or nil),
				line = number and tonumber(number) or nil }
			if kind == 'addr' then
				symbol.kind = 'address'
				local v = symbol.value
				local bank = symbol.section:match('^BANK_(%d+)')
				local page = symbol.section:match('^PAGE_(%d+)')
				if v > 0xffff then
					symbol.address = v & 0xffff
					banked(symbol, (v >> 16) * page_size + (v & 0x3fff))
				elseif bank then
					symbol.address = v
					banked(symbol, tonumber(bank) * 2 * page_size + (v & 0x3fff))
				elseif page then
					symbol.address = v
					banked(symbol, tonumber(page) * page_size + (v & 0x1fff))
				else
					symbol.address = v
				end
			else
				symbol.kind = 'value'
			end
			list[#list + 1] = symbol
		end
	end
	return list, {}
end

--------------------------------------------------------------
-- sjasmplus SLD files (--sld, SLD.data.version 1)
--
-- file|line|definition file|definition line|page|address|type|data
--
-- Z gives the device: its page size and page count; a file can have
-- more than one Z line. L is a label: module,name,local,flags; T an
-- instruction, at its source line. The page is the device page that
-- holds the code, -1 for a value (+equ). The address is the CPU address.
--
-- An SLD file of NextZXOS's own source has a device with 254 8K pages:
-- 0-223 are RAM pages, and 224-253 the ROMs, the Multiface ROM and the
-- DivMMC's memory, where the code runs on a Next.
--------------------------------------------------------------

-- a page of NextZXOS's device as a location, with options.pages
-- applied: there it maps a page of the device to another
local function nextzxos_location(page, remap)
	page = remap[page] or page
	if page < 224 then return ram_location(page, {}) end
	if page <= 231 then return { kind = 'rom', rom = (page - 224) // 2, sram = page - 224 } end
	if page <= 235 then return { kind = 'altrom', half = (page - 232) // 2, sram = 12 + page - 232 } end
	if page == 236 then return { kind = 'divmmc_rom', sram = 8 } end
	if page == 237 then return { kind = 'multiface_rom', sram = 10 } end
	return { kind = 'divmmc_ram', bank = page - 238, sram = 16 + page - 238 }
end

local function load_sld(text, remap)
	local list, lines = {}, {}
	local device_page_size, nextzxos = page_size, false
	for line in text:gmatch('[^\r\n]+') do
		local f = split(line, '|')
		local kind = f[7]
		if kind == 'Z' then
			local data = f[8] or ''
			device_page_size = tonumber(data:match('pages%.size:(%d+)')) or device_page_size
			nextzxos = device_page_size == page_size and data:match('pages%.count:254,') ~= nil
		elseif kind == 'L' or kind == 'T' then
			local device_page = tonumber(f[5]) or -1
			local address = tonumber(f[6]) or 0
			local location, offset
			if device_page >= 0 then
				if nextzxos then
					location, offset = nextzxos_location(device_page, remap), address % page_size
				else
					local physical = device_page * device_page_size + (address % device_page_size)
					location, offset = ram_location(physical // page_size, remap), physical % page_size
				end
			end
			if kind == 'T' then
				local entry = { file = f[1], line = tonumber(f[2]), address = address }
				if f[3] and f[3] ~= '' then
					entry.macro_file, entry.macro_line = f[3], tonumber(f[4])
				end
				if location then place(entry, location, offset) end
				lines[#lines + 1] = entry
			else
				local d = split(f[8] or '', ',')
				local module, label, sublabel = d[1] or '', d[2] or '', d[3] or ''
				local flags = {}
				for i = 4, #d do flags[d[i]] = true end
				if label ~= '' and not flags['+module'] and not flags['+endmod'] and not flags['+macro'] then
					local name = label
					if module ~= '' then name = module .. '.' .. name end
					if sublabel ~= '' then name = name .. '.' .. sublabel end
					local symbol = {
						name = name, short = sublabel ~= '' and sublabel or label,
						value = address, module = module ~= '' and module or nil,
						file = f[1], line = tonumber(f[2]) }
					if flags['+equ'] or flags['+struct_def'] or not location then
						symbol.kind = 'value'
					else
						symbol.kind = 'address'
						symbol.address = address
						place(symbol, location, offset)
					end
					list[#list + 1] = symbol
				end
			end
		end
	end
	return list, lines
end

--------------------------------------------------------------
-- a loaded file
--------------------------------------------------------------

local function index(t)
	t.by_name, t.by_short = {}, {}
	t.banked, t.unbanked = {}, {}
	t.srams = {}
	for _, s in ipairs(t.symbols) do
		local known = t.by_name[s.name]
		-- a public symbol wins over a local one of the same name
		if not known or (known.scope == 'local' and s.scope == 'public') then
			t.by_name[s.name] = s
		end
		if s.short and not t.by_short[s.short] then t.by_short[s.short] = s end
		if s.kind == 'address' then
			if s.location then
				t.banked[#t.banked + 1] = s
				t.srams[s.location.sram] = true
			else
				t.unbanked[#t.unbanked + 1] = s
			end
		end
	end
	table.sort(t.banked, function (a, b) return a.key < b.key end)
	table.sort(t.unbanked, function (a, b) return a.address < b.address end)
	-- An SLD file's RAM pages are the pages the assembler put the code
	-- in, which a program that is given its pages at run time does not
	-- run from; by CPU address, its labels still name the code.
	t.by_address = t.unbanked
	if t.format == 'sld' then
		t.by_address = {}
		for _, s in ipairs(t.symbols) do
			if s.kind == 'address' then t.by_address[#t.by_address + 1] = s end
		end
		table.sort(t.by_address, function (a, b) return a.address < b.address end)
	end
	-- every instruction line at a place: some places hold more than one
	-- block, which run there at different times
	t.lines_at_key, t.lines_at_address = {}, {}
	for _, l in ipairs(t.lines) do
		if l.key then
			local at = t.lines_at_key[l.key]
			if not at then at = {}; t.lines_at_key[l.key] = at end
			at[#at + 1] = l
			t.srams[l.location.sram] = true
		end
		local at = t.lines_at_address[l.address]
		if not at then at = {}; t.lines_at_address[l.address] = at end
		at[#at + 1] = l
	end
end

-- Loads a z88dk .map file or a sjasmplus .sld file, by its content, and
-- adds its symbols to the ones the other functions search. options.pages
-- maps a page in the file to the page the program has at run time, for
-- a program that is given its pages at run time: { [4] = 0x5a }. In an
-- SLD file of NextZXOS's device the pages are the device's, 0-253.
function symbols.load(path, options)
	options = options or {}
	local f, err = io.open(path, 'rb')
	if not f then error('cannot read ' .. path .. ': ' .. tostring(err), 2) end
	local text = f:read('a')
	f:close()
	local remap = options.pages or {}
	local list, lines, format
	if text:match('^|SLD%.data%.version|') then
		format = 'sld'
		list, lines = load_sld(text, remap)
	else
		format = 'z88dk'
		list, lines = load_z88dk(text, remap)
	end
	if #list == 0 then error(path .. ' has no symbols of a z88dk map or a sjasmplus SLD file', 2) end
	local t = { path = path, format = format, symbols = list, lines = lines }
	index(t)
	tables[#tables + 1] = t
	return t
end

-- Forgets every loaded file.
function symbols.clear()
	tables = {}
end

-- The loaded files, in load order.
function symbols.files()
	return tables
end

-- The symbol with a name: the full name, or an SLD label's own name.
function symbols.find(name)
	for _, t in ipairs(tables) do
		local s = t.by_name[name]
		if s then return s end
	end
	for _, t in ipairs(tables) do
		local s = t.by_short[name]
		if s then return s end
	end
	return nil
end

local function address_symbol(name, level)
	local s = symbols.find(name)
	if not s then error('no symbol ' .. tostring(name), level + 1) end
	if s.kind ~= 'address' then
		error(string.format('%s is a value (%d), not an address', s.name, s.value), level + 1)
	end
	return s
end

local function program()
	return manager.machine.devices[':maincpu'].spaces['program']
end

-- Reads size bytes (1 by default), little-endian, at a symbol: a banked
-- symbol from its own memory, whatever is mapped now; any other at its
-- CPU address.
function symbols.read(name, size)
	local s = address_symbol(name, 2)
	size = size or 1
	if s.location then return next.read_sram(s.location.sram, s.offset, size) end
	local value = 0
	for i = size - 1, 0, -1 do
		value = (value << 8) | program():read_u8((s.address + i) & 0xffff)
	end
	return value
end

-- Writes size bytes (1 by default), little-endian, at a symbol, as
-- read() finds it. A ROM's bytes change in the copy the machine runs.
function symbols.write(name, size, value)
	local s = address_symbol(name, 2)
	size = size or 1
	if s.location then return next.write_sram(s.location.sram, s.offset, size, value) end
	for i = 0, size - 1 do
		program():write_u8((s.address + i) & 0xffff, (value >> (8 * i)) & 0xff)
	end
end

--------------------------------------------------------------
-- breakpoints
--------------------------------------------------------------

-- Breakpoints with a Lua test, by number: their address and symbol
local tested = {}
-- the machine's time at the stop last tested
local tested_at

-- Called at MAME's periodic Lua callback, which MAME also calls as each
-- stop starts. A stop at one of the tested breakpoints, which MAME
-- reports as "Stopped at breakpoint n", runs on at once when the
-- symbol's memory is not the memory at its address. A stop is tested
-- once: at a stop the machine's time is the CPU's own, to the cycle, so
-- two stops never have the same time.
function symbols.test_stop()
	local debugger = manager.machine.debugger
	if not debugger or _G.next(tested) == nil then return end
	if debugger.execution_state ~= 'stop' then return end
	local time = manager.machine.time
	local at = time.seconds .. ':' .. time.attoseconds
	if at == tested_at then return end
	tested_at = at
	local log = debugger.consolelog
	-- MAME gives the number in hex
	local number = tonumber((log[#log] or ''):match('^Stopped at breakpoint (%x+)') or '', 16)
	local bp = number and tested[number]
	if not bp then return end
	local cpu = manager.machine.devices[':maincpu']
	if cpu.state['PC'].value == bp.address and not kinds[bp.symbol.location.kind].test(bp.symbol) then
		cpu.debug:go()
	end
end

-- A breakpoint at a symbol. For a banked symbol it fires only while the
-- symbol's memory is at its CPU address: for a RAM page, while the page
-- is in that address's slot; for a ROM, the DivMMC or the Multiface,
-- while the driver has that memory mapped there. A symbol without a
-- location gets a plain breakpoint. Returns the breakpoint's number.
-- Needs -debug.
function symbols.break_at(name)
	local s = address_symbol(name, 2)
	local cpu = manager.machine.devices[':maincpu']
	if not cpu.debug then error('breakpoints need the debugger: run with -debug', 2) end
	local kind = s.location and kinds[s.location.kind] or {}
	local number = cpu.debug:bpset(s.address, kind.condition and kind.condition(s) or '', '')
	if kind.test then
		tested[number] = { address = s.address, symbol = s }
	end
	return number
end

--------------------------------------------------------------
-- where the PC is
--------------------------------------------------------------

-- the last entry of a sorted list with key(entry) <= value
local function last_at_or_below(list, key, value)
	local low, high, found = 1, #list, nil
	while low <= high do
		local mid = (low + high) // 2
		if key(list[mid]) <= value then
			found = list[mid]
			low = mid + 1
		else
			high = mid - 1
		end
	end
	return found
end

local function line_text(l)
	local text = l.file .. ':' .. l.line
	if l.macro_file then text = text .. string.format(' (macro %s:%d)', l.macro_file, l.macro_line) end
	return text
end

-- Where a CPU address is, by the memory mapped there now: the nearest
-- symbol at or below it and the offset from it, and the source line.
-- An SLD file gives the instruction's own line; a z88dk map the line of
-- the symbol. Without an address, the PC. Returns a table with text
-- ("name+$12 file:line"), symbol, offset, file, line and sram, and with
-- lines when more than one block of an SLD file is at the place; nil
-- when no loaded file has the address.
function symbols.where(address)
	if address == nil then
		address = manager.machine.devices[':maincpu'].state['PC'].value
	end
	address = address & 0xffff
	local sram = next.is_next() and next.sram_page_of(address) or nil
	local key = sram and (sram * page_size + address % page_size)
	for _, t in ipairs(tables) do
		local banked = sram and t.srams[sram]
		local lines, symbol
		if banked then
			lines = t.lines_at_key[key]
			symbol = last_at_or_below(t.banked, function (s) return s.key end, key)
			-- a symbol in other memory is not this code's
			if symbol and region(symbol.location.sram) ~= region(sram) then symbol = nil end
		else
			lines = t.lines_at_address[address]
			symbol = last_at_or_below(t.by_address, function (s) return s.address end, address)
		end
		if symbol or lines then
			local result = { sram = sram, address = address, symbol = symbol }
			local text
			if symbol then
				result.offset = banked and (key - symbol.key) or (address - symbol.address)
				text = result.offset == 0 and symbol.name or string.format('%s+$%X', symbol.name, result.offset)
			else
				text = string.format('$%04X', address)
			end
			if lines then
				result.file, result.line = lines[1].file, lines[1].line
				result.macro_file, result.macro_line = lines[1].macro_file, lines[1].macro_line
				text = text .. ' ' .. line_text(lines[1])
				if #lines > 1 then
					result.lines = lines
					local others = {}
					for i = 2, #lines do others[#others + 1] = line_text(lines[i]) end
					text = text .. ' or ' .. table.concat(others, ' or ')
				end
			elseif symbol.file then
				result.file, result.line = symbol.file, symbol.line
				text = text .. ' ' .. symbol.file .. (symbol.line and (':' .. symbol.line) or '')
			end
			result.text = text
			return result
		end
	end
	return nil
end

-- the instruction before a return address is a CALL or an RST
local call_opcodes = {
	[0xcd] = true, [0xc4] = true, [0xcc] = true, [0xd4] = true,
	[0xdc] = true, [0xe4] = true, [0xec] = true, [0xf4] = true, [0xfc] = true }

-- A backtrace from the stack: the PC, then each word on the stack, from
-- SP up, that is a return address, one after a CALL or an RST 8 to RST
-- $30 in the memory mapped now. The Z80 keeps no frames, so a word that
-- only looks like a return address shows too. At most depth entries (16
-- by default), from the first 128 stack words. Each entry has sp (where
-- the word is; nil for the PC), address, and where (symbols.where).
function symbols.backtrace(depth)
	depth = depth or 16
	local cpu = manager.machine.devices[':maincpu']
	local space = program()
	local frames = {}
	local pc = cpu.state['PC'].value
	frames[1] = { address = pc, where = symbols.where(pc) }
	local sp = cpu.state['SP'].value
	for i = 0, 127 do
		if #frames >= depth then break end
		local at = (sp + 2 * i) & 0xffff
		local ret = space:read_u8(at) | (space:read_u8((at + 1) & 0xffff) << 8)
		local is_return = call_opcodes[space:read_u8((ret - 3) & 0xffff)]
		if not is_return then
			-- RST 8 to RST 30; RST 0 resets, and RST 38 ($FF) is the byte
			-- of unwritten memory more often than a call
			local rst = space:read_u8((ret - 1) & 0xffff)
			is_return = (rst & 0xc7) == 0xc7 and rst ~= 0xc7 and rst ~= 0xff
		end
		if is_return then
			frames[#frames + 1] = { sp = at, address = ret, where = symbols.where(ret) }
		end
	end
	for _, f in ipairs(frames) do
		local where = f.where and f.where.text or string.format('$%04X', f.address)
		if f.sp then
			f.text = string.format('[$%04X] $%04X %s', f.sp, f.address, where)
		else
			f.text = string.format('PC     $%04X %s', f.address, where)
		end
	end
	return frames
end

return symbols
