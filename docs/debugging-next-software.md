# Debugging Next software with Pinesy, for agents

This is for an agent that has to find out why a ZX Spectrum Next program goes wrong, or prove that it works. Pinesy runs the Next with no window. You send it Lua through the Lua channel, and read and change the machine by the names in your own source.

[lua-channel.md](lua-channel.md) is the reference for the channel, `pinesy-lua`, `pinesy.symbols` and `pinesy.next`. This page is how to work with them.

Pinesy is the same on macOS, Linux and Windows, and so is all the Lua on this page. Only the paths and the shell differ, and both are given for each system.

## First: set up an SD card image

Do this before anything else. The image in this repo, `sd-images/tbblue-256mb.zip`, is a new NextZXOS card, as a user gets it. At its first boot it shows the test card and waits for a person to choose a video mode, and then it shows the NextZXOS welcome pages and waits for a key. Your program does not start until both are answered. Answer them in your own copy of the image. Do not change the image in the repo: a user's first boot must stay as it is.

You need two tools, and both run on all three systems:

- `mtools`, which reads and writes files on an image: `brew install mtools`, `apt install mtools`, or in MSYS2 on Windows `pacman -S mingw-w64-ucrt-x86_64-mtools`.
- `txt2bas`, which makes a NextBASIC file from text. It needs Node.js: `npm install -g txt2bas`.

Make these two text files in a folder `work`, as plain ASCII. `work/config.ini` chooses the video mode, in place of the test card (50 Hz, for an RGB screen):

```ini
timing=0
scandoubler=0
50_60hz=0
```

`work/autoexec.txt` starts your program. NextZXOS runs it at each boot:

```basic
10 PRINT "READY"
20 .nexload /game.nex
30 PRINT "AFTER"
40 FOR i=0 TO 1 STEP 0: NEXT i
```

Unpack the image into `work`: `unzip sd-images/tbblue-256mb.zip -d work`, or on Windows `Expand-Archive sd-images\tbblue-256mb.zip work`. Then run these, which are the same in every shell. `@@32256` is where the card's partition starts in the image.

```sh
mcopy -o -i work/tbblue-256mb.img@@32256 work/config.ini ::/machines/next/config.ini
mdel -i work/tbblue-256mb.img@@32256 ::/nextzxos/autoexec.1st
txt2bas -A 10 -i work/autoexec.txt -o work/autoexec.bas
mcopy -o -i work/tbblue-256mb.img@@32256 work/autoexec.bas ::/nextzxos/autoexec.bas
```

That is your base image. For each run, copy it to `work/run.img` and put the program on the copy:

```sh
cp work/tbblue-256mb.img work/run.img
mcopy -o -i work/run.img@@32256 game.nex ::/game.nex
```

About `autoexec.txt`:

- `READY` tells you that the boot is over. `AFTER` tells you that the program came back to BASIC.
- Line 40 never ends. When `autoexec.bas` ends, NextZXOS shows its menu, as it does after a reset, and you cannot tell the two apart. `PAUSE 0` is no replacement, because a key typed for the program can end it.
- For a dot command, copy it to `::/dot/NAME` and put `.name arguments` in line 20.
- An error from a dot command also ends `autoexec.bas`. To see it, add `5 ON ERROR ERROR TO e,l: PRINT "ERR ";e;" ";l;" END": FOR i=0 TO 1 STEP 0: NEXT i` and give `txt2bas` `-A 5`. Then wait for `END`, which is on the screen only when the rest is.

## Find Pinesy

| System | `Pinesy` | `pinesy-lua` |
|---|---|---|
| macOS | `/Applications/Pinesy.app/Contents/MacOS/Pinesy` | beside it |
| Linux, GNOME app | `<prefix>/bin/pinesy` | `<prefix>/lib/pinesy/pinesy-lua` |
| Linux, KDE app | `<prefix>/bin/pinesy-kde` | `<prefix>/lib/pinesy-kde/pinesy-lua` |
| Flatpak, GNOME app | `flatpak run com.stalepixels.Pinesy` | `flatpak run --command=/app/lib/pinesy/pinesy-lua com.stalepixels.Pinesy` |
| Flatpak, KDE app | `flatpak run com.stalepixels.pinesy.kde` | `flatpak run --command=/app/lib/pinesy-kde/pinesy-lua com.stalepixels.pinesy.kde` |
| Windows | `%LOCALAPPDATA%\Programs\Pinesy\Pinesy.com` | `pinesy-lua.exe`, beside it |

- On macOS, run `Pinesy` by its full path, or through a shell script that does. Through a symbolic link it does not find the ROMs in its bundle.
- `<prefix>` is `/usr` for an installed package.
- A Flatpak sees your home folder and not `/tmp`. Keep the image, the symbol files and the Lua files under home.
- On Windows the setup program puts the folder on the `PATH`, so `Pinesy` and `pinesy-lua` work in a new window. Use `Pinesy.com`, not `Pinesy.exe`: a shell does not wait for `Pinesy.exe` and shows none of its output.

None of them needs a display for the runs on this page.

## Rules

1. **Boot the program from NextZXOS on an SD image.** A real Next starts software that way. MAME's `-snapshot` and `-quik` skip the operating system, so a program that works there can still fail on a Next.
2. **Wait for a state, never for a time.** Wait for text on the screen, a value in memory or a breakpoint. A time is only the limit at which you give up, and reaching it is a failure. `sleep` and "press the key at 12 seconds" make tests that pass on one computer and fail on a busy one.
3. **Ask memory first.** Registers, variables and the text on the screen are exact, and cheap to read. Take a snapshot for a question about how something looks.
4. **Explain every failure.** A test that fails now and then has a fault, or the program has. Do not run it again until it passes, and do not raise its limit.
5. **Give each run its own files.** That means its own copy of the SD image, its own channel address, and its own `-cfg_directory`, `-nvram_directory` and `-snapshot_directory`. Two machines on one image corrupt its file system. So does writing to an image, or mounting it, while a machine runs on it.
6. **Stop only what you started.** Other agents can be running Pinesy on the same computer. End a run with `manager.machine:exit()`, or end the process you saved, never every process with the name.

## Build with symbols

| Assembler or compiler | Symbol file |
|---|---|
| sjasmplus | `sjasmplus --fullpath --sld=game.sld game.asm`. The source needs `DEVICE ZXSPECTRUMNEXT`. |
| z88dk | add `-m` to `zcc`. It writes `game.map`. |

Use the symbol file from the same build as the program on the image. An old one gives wrong addresses without an error.

## Start the machine

macOS and Linux:

```sh
mkdir -p work/run
Pinesy --paused --lua 23948 -- tbblue -hard1 work/run.img \
    -debug -debugger none -video none -sound none -nothrottle \
    -cfg_directory work/run/cfg -nvram_directory work/run/nvram \
    -snapshot_directory work/run/snap > work/run/log 2>&1 &
pinesy=$!
until pinesy-lua 23948 -e 'return 1' > /dev/null 2>&1; do
    kill -0 $pinesy || { cat work/run/log; exit 1; }
    sleep 0.1
done
```

Windows PowerShell:

```powershell
New-Item -ItemType Directory -Force work\run | Out-Null
$pinesy = Start-Process Pinesy.com -PassThru -NoNewWindow `
    -RedirectStandardOutput work\run\log -RedirectStandardError work\run\errors `
    -ArgumentList ('--paused --lua 23948 -- tbblue -hard1 work/run.img ' +
        '-debug -debugger none -video none -sound none -nothrottle ' +
        '-cfg_directory work/run/cfg -nvram_directory work/run/nvram ' +
        '-snapshot_directory work/run/snap')
do {
    if ($pinesy.HasExited) { Get-Content work\run\errors; exit 1 }
    Start-Sleep -Milliseconds 100
    pinesy-lua 23948 -e 'return 1' *> $null
} until ($LASTEXITCODE -eq 0)
```

- `--paused` holds the Next at its first instruction, so you can set breakpoints before anything runs. Nothing runs until you say so.
- `-debug -debugger none` gives breakpoints and watchpoints with no window. A stop holds until a chunk runs the machine on.
- `-nothrottle` runs as fast as the computer can. Leave it out when the program uses the network: servers work in real time, and a fast Next breaks the timing between them.
- Use another port for each machine that runs at the same time.
- MAME warns about `-video none` without `-seconds_to_run`. It means nothing here. `-seconds_to_run` counts emulated time, which stands still at a breakpoint, so it cannot end a stopped run.
- When a run hangs and `manager.machine:exit()` gets no answer, end the process: `kill $pinesy`, or `$pinesy.Kill()` in PowerShell.

Core 3.03.03 is `-bios v30303`.

## Send Lua

Save each Lua block on this page to a file, and send the file: `pinesy-lua 23948 step.lua`. That is the same in every shell. `-e` is for a short chunk with no double quotes in it, because Windows PowerShell removes them.

In Lua, write a Windows path with forward slashes: `"C:/work/game.sld"`.

## A helper file

Save this as `next.lua`, and send it once after the start. Globals last between chunks, so later chunks can call everything in it.

```lua
machine = manager.machine
debugger = machine.debugger
cpu = machine.devices[":maincpu"]
mem, io_ports = cpu.spaces["program"], cpu.spaces["io"]
regs = machine.devices[":regs_map"].spaces["program"]   -- the NextRegs, one byte each
bank5, bank7 = machine.memory.shares[":bram_bank5"], machine.memory.shares[":bram_bank7"]

function now() return machine.time:as_double() end      -- emulated seconds
function run() debugger.execution_state = "run" end

-- Machine resets. NextZXOS makes one while it boots.
if not resets then
  resets = 0
  reset_notifier = emu.add_machine_reset_notifier(function() resets = resets + 1 end)
end

-- Runs until test() is true. The limit is in emulated seconds.
function wait(what, test, limit)
  local start = now()
  while not test() do
    if debugger.execution_state == "stop" then
      error("stopped at " .. tostring((pinesy.symbols.where() or {}).text or cpu.state.PC.value) .. ", waiting for " .. what, 2)
    end
    if now() - start > (limit or 30) then error("waited too long for " .. what, 2) end
    pinesy.yield()
  end
end

-- Runs a command of MAME's debugger and gives what it prints.
function command(text)
  local first, out = #debugger.consolelog + 1, {}
  debugger:command(text)
  for i = first, #debugger.consolelog do out[#out + 1] = debugger.consolelog[i] end
  return table.concat(out, "\n")
end

-- Keys. Half row 0 is port $FEFE, half row 7 is $7FFE.
local half_rows = {
  [0] = {"CAPS", "z", "x", "c", "v"}, {"a", "s", "d", "f", "g"}, {"q", "w", "e", "r", "t"},
  {"1", "2", "3", "4", "5"}, {"0", "9", "8", "7", "6"}, {"p", "o", "i", "u", "y"},
  {"ENTER", "l", "k", "j", "h"}, {"SPACE", "SYM", "m", "n", "b"},
}
local keys, line_of = {}, {}
for line = 0, 7 do
  for _, field in pairs(machine.ioport.ports[":LINE" .. line].fields) do
    for bit, name in ipairs(half_rows[line]) do
      if field.mask == 1 << (bit - 1) then keys[name], line_of[name] = field, line end
    end
  end
end
function down(name) keys[name]:set_value(1) end
function up(name) keys[name]:clear_value() end

-- Runs until the half rows of these keys have been read in this many frames.
local function keys_read(names, wanted)
  local frames, taps = {}, {}
  for _, name in ipairs(names) do
    local line, last = line_of[name], nil
    if not frames[line] then
      frames[line] = 0
      local port = ((~(1 << line)) & 0xFF) << 8 | 0xFE
      taps[#taps + 1] = io_ports:install_read_tap(port, port, "keys_read", function()
        local frame = machine.screens[":screen"]:frame_number()
        if frame ~= last then last, frames[line] = frame, frames[line] + 1 end
      end)
    end
  end
  local ok, problem = pcall(wait, "a read of the key " .. table.concat(names, "+"), function()
    for _, count in pairs(frames) do if count < wanted then return false end end
    return true
  end)
  for _, tap in ipairs(taps) do tap:remove() end
  if not ok then
    for _, name in ipairs(names) do up(name) end
    error(problem, 0)
  end
end

-- One key with its shifts: press("a"), press("CAPS", "SPACE"), press("SYM", "p").
-- BASIC takes the same key again only after it has been up for 5 frames.
function press(...)
  local names = {...}
  for i = 1, #names do down(names[i]) keys_read(names, 2) end
  for i = #names, 1, -1 do up(names[i]) keys_read(names, 6) end
end

-- Letters, digits, spaces, and a newline for ENTER
function type_text(text)
  for c in text:gmatch(".") do
    if c == "\n" then press("ENTER") elseif c == " " then press("SPACE")
    elseif c:match("%u") then press("CAPS", c:lower()) else press(c) end
  end
end

-- The text on the ULA screen, in the ROM's font, or in a font of your own:
-- 768 bytes, 8 for each character from the space.
function ula_text(font)
  if not font then
    local ram, bytes = emu.item(machine.devices[":ram"].items["0/m_pointer"]), {}
    for i = 0, 767 do bytes[#bytes + 1] = string.char(ram:read(0xFD00 + i)) end
    font = table.concat(bytes)
  end
  local shapes, out = {}, {}
  for c = 95, 0, -1 do shapes[font:sub(c * 8 + 1, c * 8 + 8)] = string.char(c + 32) end
  for row = 0, 23 do
    local line = {}
    for column = 0, 31 do
      local cell = {}
      for y = 0, 7 do
        cell[#cell + 1] = string.char(bank5:read_u8((row & 0x18) << 8 | y << 8 | (row & 7) << 5 | column))
      end
      line[#line + 1] = shapes[table.concat(cell)] or "?"
    end
    out[#out + 1] = (table.concat(line):gsub("%s+$", ""))
  end
  return table.concat(out, "\n")
end
function on_screen(text) return ula_text():find(text, 1, true) ~= nil end

-- The text on the tilemap, when its tiles are numbered as ASCII. nil when it is off.
function tile_text()
  local control, base = regs:read_u8(0x6B), regs:read_u8(0x6E)
  if control & 0x80 == 0 then return nil end
  local share, from = base & 0x80 ~= 0 and bank7 or bank5, (base & 0x3F) << 8
  local size, columns = control & 0x20 ~= 0 and 1 or 2, control & 0x40 ~= 0 and 80 or 40
  local out = {}
  for row = 0, 31 do
    local line = {}
    for column = 0, columns - 1 do
      local c = share:read_u8(from + (row * columns + column) * size)
      line[#line + 1] = c >= 32 and c < 127 and string.char(c) or "."
    end
    out[#out + 1] = (table.concat(line):gsub("[%s.]+$", ""))
  end
  return table.concat(out, "\n")
end
```

`press` and `type_text` work for programs that read the keyboard one half row at a time, NextZXOS and BASIC included. A key stays down until the machine has read it, and up until the machine has read that too, so a slow program loses no keys. For a program that reads several half rows at once (port `$00FE`, for example), use `down`, wait for the effect, then `up`.

## Work through a bug

### 1. Get to the fault

Load the symbols, stop where the program starts, and look around.

```lua
pinesy.symbols.load("/full/path/game.sld")
pinesy.symbols.break_at("start")
run()
return pinesy.wait_stop(60), pinesy.symbols.where().text
```

Pinesy reads the symbol file from its own working folder, so give the full path. When `wait_stop` gives `nil`, the program did not get there. `return ula_text()` usually says why.

Then make the fault happen, with as few steps as you can:

```lua
cpu.debug:bpclear()
run()
press("p")
wait("the score", function() return pinesy.symbols.read("score") > 0 end, 5)
return pinesy.symbols.read("score"), pinesy.symbols.read("frames", 2)
```

The machine runs on between two chunks. Put steps that belong together in one chunk. To hold the machine while you think, set `debugger.execution_state = "stop"`, and call `run()` to go on.

### 2. Say what you expect, then test that

Write down one cause that would explain what you see, and one thing you could read that would prove it wrong. Then read it. Change the program only when you can name the instruction that does the wrong thing.

| What you see | What to do |
|---|---|
| A variable has a wrong value | Set a watchpoint on it. The stop names the instruction that wrote it. |
| A routine does the wrong thing | `break_at` it, read the registers, then step. |
| The program jumps into nowhere | Break where it lands, then read `history` and `backtrace`. |
| The program hangs | Stop it, and read `where()` and the registers. `HALT` is 1 and `IFF1` is 0 when it waits with interrupts off for an interrupt that cannot come. |
| The machine resets | Compare `resets` before and after. Then set a watchpoint on NextReg `$02`. The PC is 0 after the stop, and the console line has the PC of the write. |
| A banked variable or routine is wrong | Compare `pinesy.next.mmu(slot)` with the page in `find(name)`. |
| The picture is wrong | Read the NextRegs of the layers, then the layer's memory. |
| It fails only on some runs | Look for memory that is read before it is written, and for code that an interrupt can break into. |

**Watchpoints.** The arguments are the address space, `"r"`, `"w"` or `"rw"`, the address and the length.

```lua
cpu.debug:wpset(mem, "w", pinesy.symbols.find("score").address, 1)
run()
down("p")                                  -- what makes the fault happen
local pc = pinesy.wait_stop(20)
up("p")
assert(pc, "nothing wrote to it")
return pinesy.symbols.where().text, debugger.consolelog[#debugger.consolelog]
```

The machine stops after the instruction, so the PC is at the next one. The console line has the value, the address and the PC of the write. The watchpoint is on a CPU address: with a banked variable, it also stops for other pages at that address. `cpu.debug:wpclear()` removes all of them.

**NextRegs.** `regs:read_u8(0x07)` reads one. `cpu.debug:wpset(regs, "w", 0x07, 1)` stops at each write to it, both by the `NEXTREG` instruction and through the ports. Do not read NextRegs from Lua through ports `$243B` and `$253B`: that changes the register the program has selected, and breaks the program you are looking at.

**Steps and history,** while the machine is stopped:

```lua
cpu.debug:step(1)
pinesy.wait_stop(5)
print(pinesy.symbols.where().text)
print(command("history :maincpu,20"))      -- the last 20 instructions
for _, frame in ipairs(pinesy.symbols.backtrace()) do print(frame.text) end
```

`backtrace` lists each word on the stack that could be a return address, so some of its lines can be wrong. `history` is what ran. `where()` gives `nil` for an address outside your symbol files, in NextZXOS for example.

**Conditions.** `cpu.debug:bpset(address, "a == 0 && w@801E > 100", "")` stops only when the condition is true. Numbers in the debugger's expressions are hexadecimal. `b@` and `w@` read a byte and a word of memory, and `:regs_map.b@0x07` a NextReg.

**A trace** shows each instruction. Trace as little as you can, because the files become large fast.

```lua
command("trace trace.log,:maincpu")
run()
local start = now()
wait("a tenth of a second", function() return now() - start > 0.1 end)
command("trace off,:maincpu")
```

**Code that runs often.** A breakpoint in a busy loop stops too often. A tap calls Lua at each access and does not stop the machine:

```lua
writes = {}
tap = io_ports:install_write_tap(0x133B, 0x133B, "uart", function(offset, data)
  writes[#writes + 1] = data & 0xFF
end)
```

Keep the tap in a global, or Lua deletes it and it stops. Do little in the function. In a tap, the PC can be past the instruction already. `tap:remove()` ends it.

### 3. Prove the cause, then the fix

Before you change the source, change the machine. Write the right value with `pinesy.symbols.write`, and see whether the fault goes away. When it does not, you have found a different fault.

Then build, put the new program and its new symbol file in place, and run the same steps on a new copy of the image.

## Turn it into a test

A chunk that ends in an error makes `pinesy-lua` exit with 1, so one chunk is a test. This is a whole one, `test.lua`:

```lua
pinesy.symbols.load("/full/path/game.sld")
run()
wait("the end of the boot", function() return on_screen("READY") end, 60)
local before = resets
wait("the game", function() return pinesy.symbols.read("frames", 2) > 0 end)
assert(pinesy.symbols.read("score") == 0, "the score does not start at 0")
press("p")
wait("the score", function() return pinesy.symbols.read("score") > 0 end, 5)
assert(resets == before, "the machine was reset")
```

On macOS and Linux:

```sh
pinesy-lua 23948 next.lua && pinesy-lua 23948 test.lua
result=$?
[ $result = 0 ] || pinesy-lua 23948 -e 'return ula_text(), pinesy.symbols.where()'
pinesy-lua 23948 -e 'machine:exit()'
exit $result
```

In Windows PowerShell:

```powershell
pinesy-lua 23948 next.lua
if ($LASTEXITCODE -eq 0) { pinesy-lua 23948 test.lua }
$result = $LASTEXITCODE
if ($result -ne 0) { pinesy-lua 23948 -e 'return ula_text(), pinesy.symbols.where()' }
pinesy-lua 23948 -e 'machine:exit()'
exit $result
```

- Run it on the old build first. A test that has never failed has not shown that it can.
- To show that something does not happen, wait for a later event, then check. "The score is the same after 2 seconds" depends on the time. "The score is the same after the next level starts" does not.
- Wait for the last thing that the program writes. The screen can hold half a message when you look at it.
- MAME's exit code says whether MAME ran, not whether your test passed. Use the one from `pinesy-lua`.
- Clear breakpoints and watchpoints that the test does not need. `wait` fails when the machine stops at one.

## Read the machine

`pinesy.symbols.read` and `pinesy.next.read(page, offset, size)` find memory wherever the Next keeps it, whatever is mapped. `mem:read_u8(address)` reads what the CPU sees at this moment, which can be NextZXOS's own pages when an interrupt runs or a dot command works. Prefer the first two. Most of RAM is in `:ram`, but bank 5 and the first half of bank 7 are not ([lua-channel.md](lua-channel.md#locations)).

`cpu.state["HL"].value` reads a register. The others are `AF`, `BC`, `DE`, `IX`, `IY`, `SP`, `PC`, `AF2`, `BC2`, `DE2`, `HL2`, `IFF1`, `IM` and `HALT`.

These NextRegs say what the picture is made of:

| Layer | On when | More |
|---|---|---|
| ULA | `$68` bit 7 is 0 | `$1A` is its clip window |
| Layer 2 | `$69` bit 7 is 1 | `$12` is its first 16K bank, `$70` bits 5-4 its resolution |
| Tilemap | `$6B` bit 7 is 1 | `$6E` is the map's address, `$6F` the tiles' |
| Sprites | `$15` bit 0 is 1 | `$15` bits 4-2 are the order of the layers |

A layer that is on can still be empty or transparent, so look at its memory too.

For a picture, `machine.screens[":screen"]:snapshot("name.png")` writes into the snapshot folder, also with `-video none`. It shows the last whole frame, so wait two frames after a change. A snapshot is 720 pixels wide and 288 high (240 at 60 Hz), and each pixel is twice as tall as it is wide: double the height before you judge a shape. To judge single pixels, read their values in the file.

## The mouse

The Kempston mouse takes absolute positions. The program reads them shifted right by the mouse DPI in NextReg `$0A`, so shift them left first:

```lua
function mouse_move(x, y)
  local dpi, ports = regs:read_u8(0x0A) & 3, machine.ioport.ports
  ports[":mouse_input0"].fields["Mouse X"]:set_value((x << dpi) & 0x7FF)
  ports[":mouse_input1"].fields["Mouse Y"]:set_value((y << dpi) & 0x7FF)
end
function mouse_button(name, pressed)          -- "Left", "Right" or "Middle"
  local field = machine.ioport.ports[":mouse_input2"].fields["Mouse Button " .. name]
  if pressed then field:set_value(1) else field:clear_value() end
end
```

Hold a button until a variable of the program shows that it has seen it, then let it go.

## Network programs

`tbblue` has the ESP WiFi module fitted (`-rs232_esp esp8266_at`). It connects to the real network through the computer that runs Pinesy, and `127.0.0.1` is that computer. Test against a server of your own there, not against somebody's live server.

Run at real speed, without `-nothrottle`. Do not hold the machine at a breakpoint in the middle of a connection, because the server does not wait. Record what goes over the UART instead, with taps on ports `$133B` (the program sends) and `$143B` (the program receives).

## GDB and the Pi

[gdb.md](gdb.md) is about `gdb-pinesy`, which debugs the Next's Z80 and the Raspberry Pi's ARM. For the Z80, the Lua channel is the better tool: it knows about banked memory and reads your symbol files as they are. For code on the Pi, use GDB.

## Things that mislead

- **PC at `$0000` is not a crash or a reset.** NextZXOS runs from there in normal work, for example when a program ends. Count `resets`.
- **The screen is the same and nothing moves.** The program can be waiting for a key, or the debugger can hold the machine. `return debugger.execution_state, now()`, sent twice, tells you: a stopped machine has `stop` and the same time.
- **A breakpoint never fires.** The symbol file is from another build, or the program runs from pages it got at run time. [lua-channel.md](lua-channel.md#sjasmplus-sld-files) says how to give `load` those pages.
- **A program that gets its memory right by luck.** MAME fills RAM with `$FF` at the start. A Next can have anything there.
- **`local` in a chunk ends with the chunk.** Use globals for what the next chunk needs.

## When you are done

End the run with `machine:exit()`, and delete the copies of the SD image. Say what you ran and what it showed: the instruction at fault, the values before and after, and the test that failed before the fix and passes now. Say what you did not test.
