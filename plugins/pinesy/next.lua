-- license:BSD-3-Clause
-- copyright-holders:D. Rimron-Soutter
--
-- The ZX Spectrum Next's memory and its MMU, for the machines of MAME's
-- specnext driver (tbblue and its clones).
--
-- The MMU is NextRegs $50 to $57, one per 8K slot, read through the
-- driver's :regs_map address space. That leaves the NextReg the running
-- program has selected on port $243B as it is.
--
-- All the memory the CPU can see is the driver's SRAM, in 8K pieces
-- that this file calls SRAM pages (specnext.cpp,
-- specnext_state::bank_update):
--
--   0-7     the four ROMs, two pieces each: ROM n is 2n and 2n+1
--   8       the DivMMC ROM
--   10, 11  the Multiface ROM and its RAM
--   12-15   the alternate ROM, two halves of two pieces
--   16-31   the DivMMC RAM banks 0-15
--   32-255  RAM pages 0-223: RAM page p is SRAM page p + $20
--
-- They are in :ram, SRAM page s at s * $2000, except where the CPU sees
-- RAM pages $0A and $0B (16K bank 5) in the :bram_bank5 share and RAM
-- page $0E (the lower half of bank 7) in the :bram_bank7 share.

local next = {}

local page_size = 0x2000
local ram_base = 0x20

next.ram_base = ram_base

local function device(tag)
	local d = manager.machine.devices[tag]
	if not d then
		error('this machine is not a ZX Spectrum Next: it has no ' .. tag, 3)
	end
	return d
end

local function regs()
	return device(':regs_map').spaces['program']
end

-- true on a machine of the specnext driver
function next.is_next()
	return manager.machine.devices[':regs_map'] ~= nil
end

-- the page in an 8K slot, 0 to 7: NextReg $50 + slot
function next.mmu(slot)
	return regs():read_u8(0x50 + (slot & 7))
end

-- the page that a CPU address is in now, and the address's offset in it
function next.page_of(address)
	return next.mmu((address >> 13) & 7), address & (page_size - 1)
end

-- The SRAM page that a CPU address is in now. In slots 0 and 1 the ROMs,
-- the DivMMC and the Multiface can be mapped; the driver keeps what it
-- mapped there in the slot's memory bank, :bank_ram0 and :bank_ram1.
-- Elsewhere, and for a RAM page in slots 0 and 1, the MMU says.
function next.sram_page_of(address)
	local slot = (address >> 13) & 7
	local page = next.mmu(slot)
	if slot <= 1 then
		local entry = manager.machine.memory.banks[':bank_ram' .. slot].entry
		-- a ROM only where the MMU has no RAM page; the DivMMC and the
		-- Multiface over anything
		if entry < ram_base and (page >= 0xe0 or entry >= 8) then
			return entry
		end
	end
	if page >= 0xe0 then return nil end
	return page + ram_base
end

-- the number of 8K pages the machine's RAM has
function next.pages()
	return emu.item(device(':ram').items['0/m_pointer']).count // page_size - ram_base
end

-- reads and writes one byte of an SRAM page
local function byte_access(sram, offset)
	if sram == ram_base + 0x0a or sram == ram_base + 0x0b then
		local share = manager.machine.memory.shares[':bram_bank5']
		return share, (sram - ram_base - 0x0a) * page_size + offset, true
	elseif sram == ram_base + 0x0e then
		return manager.machine.memory.shares[':bram_bank7'], offset, true
	end
	if sram < 0 or sram >= next.pages() + ram_base then
		error(string.format('SRAM page $%02X is not on this machine', sram), 4)
	end
	return emu.item(device(':ram').items['0/m_pointer']), sram * page_size + offset, false
end

local function read_byte(sram, offset)
	local store, index, is_share = byte_access(sram, offset)
	if is_share then return store:read_u8(index) end
	return store:read(index)
end

local function write_byte(sram, offset, value)
	local store, index, is_share = byte_access(sram, offset)
	if is_share then store:write_u8(index, value & 0xff) else store:write(index, value & 0xff) end
end

-- Reads size bytes (1 by default), little-endian, from offset in an
-- SRAM page. An offset past the page's end goes on into the next one.
function next.read_sram(sram, offset, size)
	size = size or 1
	local value = 0
	for i = size - 1, 0, -1 do
		local at = offset + i
		value = (value << 8) | read_byte(sram + (at // page_size), at % page_size)
	end
	return value
end

-- Writes size bytes (1 by default), little-endian, at offset in an SRAM
-- page.
function next.write_sram(sram, offset, size, value)
	size = size or 1
	for i = 0, size - 1 do
		local at = offset + i
		write_byte(sram + (at // page_size), at % page_size, (value >> (8 * i)) & 0xff)
	end
end

-- The same for a RAM page, 0-223.
function next.read(page, offset, size)
	return next.read_sram(page + ram_base, offset, size)
end

function next.write(page, offset, size, value)
	next.write_sram(page + ram_base, offset, size, value)
end

-- The debugger condition under which a slot holds a RAM page.
function next.page_condition(page, slot)
	return string.format(':regs_map.b@0x%02x == 0x%02x', 0x50 + (slot & 7), page)
end

-- A breakpoint at offset in a RAM page that fires only while that page
-- is in the slot: one breakpoint at the offset in the given slot, or one
-- in each of the 8 slots without a slot. Returns the breakpoints'
-- numbers, for MAME's bpclear. Needs the debugger (-debug).
function next.break_page(page, offset, slot)
	local cpu = manager.machine.devices[':maincpu']
	if not cpu or not cpu.debug then
		error('breakpoints need the debugger: run with -debug', 2)
	end
	local slots = {}
	if slot then slots[1] = slot & 7 else for s = 0, 7 do slots[#slots + 1] = s end end
	local numbers = {}
	for _, s in ipairs(slots) do
		local address = s * page_size + (offset & (page_size - 1))
		numbers[#numbers + 1] = cpu.debug:bpset(address, next.page_condition(page, s), '')
	end
	return numbers
end

return next
