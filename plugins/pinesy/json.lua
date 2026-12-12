-- license:BSD-3-Clause
-- copyright-holders:D. Rimron-Soutter
--
-- JSON text for Lua values, for the Lua channel's replies.
--
-- Strings are bytes: valid UTF-8 passes through, and any other byte
-- becomes the character with that code (\u0080 to ÿ), so binary
-- data survives as Latin-1. Integers and floats keep their type; NaN and
-- the infinities, which JSON cannot hold, become strings. A table with
-- the keys 1 to n and no others is an array, any other table an object
-- with string keys. A table met again inside itself, and anything nested
-- deeper than the limit, becomes a string; so do functions, userdata
-- and threads, as tostring() gives them.

local json = {}

local depth_limit = 16

local escapes = {
	['"'] = '\\"', ['\\'] = '\\\\', ['\b'] = '\\b', ['\f'] = '\\f',
	['\n'] = '\\n', ['\r'] = '\\r', ['\t'] = '\\t' }

local function string_text(s)
	local out = {}
	local i, n = 1, #s
	while i <= n do
		local b = s:byte(i)
		local length = 0
		if b >= 0xc2 and b <= 0xdf then length = 2
		elseif b >= 0xe0 and b <= 0xef then length = 3
		elseif b >= 0xf0 and b <= 0xf4 then length = 4 end
		local valid = false
		if length > 0 and i + length - 1 <= n then
			valid = utf8.len(s, i, i + length - 1) == 1
		end
		if valid then
			out[#out + 1] = s:sub(i, i + length - 1)
			i = i + length
		else
			local c = string.char(b)
			if escapes[c] then
				out[#out + 1] = escapes[c]
			elseif b < 0x20 or b >= 0x7f then
				out[#out + 1] = string.format('\\u%04x', b)
			else
				out[#out + 1] = c
			end
			i = i + 1
		end
	end
	return '"' .. table.concat(out) .. '"'
end

local function is_array(t)
	local count = 0
	for _ in pairs(t) do count = count + 1 end
	for i = 1, count do
		if rawget(t, i) == nil then return false end
	end
	return true
end

local function value_text(v, depth, seen)
	local kind = type(v)
	if v == nil then
		return 'null'
	elseif kind == 'boolean' then
		return v and 'true' or 'false'
	elseif kind == 'number' then
		if math.type(v) == 'integer' then
			return string.format('%d', v)
		elseif v ~= v or v == math.huge or v == -math.huge then
			return string_text(tostring(v))
		else
			return string.format('%.17g', v)
		end
	elseif kind == 'string' then
		return string_text(v)
	elseif kind == 'table' then
		if seen[v] or depth >= depth_limit then
			return string_text(tostring(v))
		end
		seen[v] = true
		local parts = {}
		if is_array(v) then
			for i = 1, #v do
				parts[i] = value_text(v[i], depth + 1, seen)
			end
			seen[v] = nil
			return '[' .. table.concat(parts, ',') .. ']'
		end
		local keys = {}
		for k in pairs(v) do keys[#keys + 1] = k end
		table.sort(keys, function (a, b) return tostring(a) < tostring(b) end)
		for _, k in ipairs(keys) do
			parts[#parts + 1] = string_text(tostring(k)) .. ':' .. value_text(v[k], depth + 1, seen)
		end
		seen[v] = nil
		return '{' .. table.concat(parts, ',') .. '}'
	else
		return string_text(tostring(v))
	end
end

function json.encode(v)
	return value_text(v, 0, {})
end

return json
