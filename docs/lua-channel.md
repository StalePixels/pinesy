# The Lua channel and pinesy.symbols

The Lua channel lets a program on the same computer run Lua in a machine that Pinesy runs. Each request is one Lua chunk of any length. The reply has everything the chunk printed, its return values and its error. Chunks run in MAME's own Lua state, so they have MAME's whole Lua API (`manager`, `emu`), and they share one environment for the life of the process: a global that one chunk sets is there for the next.

`pinesy.symbols` reads the symbols of z88dk map files and sjasmplus SLD files, and knows where each banked symbol's memory is: an 8K page of RAM, or, in NextZXOS's own SLD file, a ROM or the DivMMC's memory. With it, a chunk reads and writes variables by name, sets breakpoints by name that fire only while the symbol's memory is mapped, turns the PC into a symbol and a source line, and makes a backtrace.

Both work headless and in a machine that runs in an app, on every Pinesy app.

## Opening the channel

The address is a TCP port on the loopback address, from 1 to 65535, or the path of a Unix domain socket. Only programs on the same computer can connect.

- Headless: the switch `--lua <address>`, before `--`. `Pinesy --lua 23948 -- tbblue -hard1 next.img`.
- In an app: Machine > Lua Channel. It opens the channel at the address in Settings (23948 by default), for the machine that runs and every machine run after it, until it is turned off. On Windows the address is under Settings > Debugger; in the GNOME app under Preferences > Debugger; in the KDE app under Settings > Configure Pi/Ne-Sy > Debugger. A new address takes effect the next time the channel is turned on. While it is on, the command line that a configuration window shows, and Machine > Copy Command Line gives, opens the channel at the same address, with `--lua`.

The channel listens while a machine runs. When the address cannot be listened on, for example a port that another program holds, the reason goes to stderr (the Error Viewer in an app) and the channel stays closed.

On Windows the socket path is a Windows path. In a Flatpak, a socket path must be in a folder that the sandbox shares.

## pinesy-lua

`pinesy-lua` is the channel's client, and comes with every app:

| Build | Path |
|---|---|
| macOS app | `Pinesy.app/Contents/MacOS/pinesy-lua` |
| Windows app | `pinesy-lua.exe`, beside `Pinesy.exe` |
| Linux install | `<prefix>/lib/pinesy/pinesy-lua` (GNOME) or `<prefix>/lib/pinesy-kde/pinesy-lua` (KDE) |
| Flatpak | `flatpak run --command=/app/lib/pinesy/pinesy-lua com.stalepixels.Pinesy`, and `/app/lib/pinesy-kde/pinesy-lua` in the KDE app |
| A build from source | `build/core/pinesy-lua` |

```sh
pinesy-lua 23948 chunk.lua                # a file
pinesy-lua 23948 - < chunk.lua            # standard input; so is no file at all
pinesy-lua 23948 -e 'return manager.machine.system.name'
pinesy-lua --json 23948 -e 'print("hi") return 1, {a = 2}'
```

It prints what the chunk printed, then each return value on a line of its own: a string as it is, any other value as JSON. The error goes to stderr. With `--json` it prints the reply as it came. The exit code is 0 when the chunk ran, 1 when it failed (a Lua error, or a chunk that does not compile), 2 when there is no channel at the address, and 64 for a bad command line.

## The wire format

A connection carries any number of requests, one after another. A request is the chunk's length in bytes, in decimal, then a newline (`\n`; `\r\n` works too), then the chunk's bytes. A reply has the same form: its length, a newline, then that many bytes of JSON:

```
{"ok":true,"output":"x is\t42\n","results":[42,null,"s"],"error":null}
{"ok":false,"output":"before\n","results":[],"error":"chunk:1: boom\nstack traceback:\n\tchunk:1: in main chunk"}
```

- `ok`: the chunk compiled and ran without an error.
- `output`: everything the chunk printed with `print` and `io.write`, also when it failed.
- `results`: the chunk's return values, in order. Integers and floats keep their type, `nil` is `null`, and a table with the keys 1 to n is an array, any other table an object. Functions and userdata are the text `tostring` gives. NaN and the infinities are strings.
- `error`: the error and the traceback of the chunk's own calls; `null` when `ok` is true.

Strings are bytes. Valid UTF-8 passes through, and any other byte becomes the character with that code (`\u0080` to `ÿ`), so binary data comes back as Latin-1.

A connection's requests run one at a time, in order, and each gets its reply before the next one runs. Requests on different connections run side by side. A request that does not start with a length gets a reply with `ok` false, and the connection closes after it.

From a shell without `pinesy-lua`:

```sh
chunk='return 6 * 7'
printf '%d\n%s' "${#chunk}" "$chunk" | nc 127.0.0.1 23948
```

## How chunks run

Each chunk is a coroutine in MAME's Lua state. Pinesy polls the channel from MAME's periodic Lua callback, which MAME calls at each frame and in the debugger's wait loop. Chunks therefore run on the main thread at a point where the machine is between frames or stopped, never in the middle of an instruction, and they still run while the debugger has the machine stopped.

The machine does not run while a chunk runs. A chunk that waits gives the machine back, and its reply goes when it ends:

- `pinesy.yield()`: goes on at the next frame or debugger wait.
- `pinesy.wait_until(test, seconds)`: yields until `test()` is true and gives `true`; gives `false` when `seconds` of wall time pass first. Without `seconds` it waits as long as it takes.
- `pinesy.wait_stop(seconds)`: yields until the debugger stops the machine, and gives the PC; `nil` when `seconds` pass first.
- MAME's own `emu.wait(seconds)`, `emu.wait_next_frame()` and `emu.wait_next_update()` work too. They count emulated time and frames, so they do not end while the debugger has the machine stopped.

A chunk that runs for 10 seconds of CPU time without waiting is stopped with an error. A loop that waits for the machine to do something needs one of the waits in it.

Things that can bite:

- `local` does not outlive the chunk. Use globals for what the next chunk needs.
- A plain `coroutine.yield()` in a chunk leaves it suspended for good, and its connection gets no reply. Use the waits above.
- A coroutine that a chunk makes prints into the chunk's output. A function that a chunk defines prints into the output of the chunk that calls it. Code that MAME calls later, such as a frame callback, prints to the process's stdout.

## Breakpoints that hold

Breakpoints need the debugger: `-debug`. A breakpoint stops the machine, and the chunks that come in after that see it stopped, until a chunk runs it on:

```lua
manager.machine.debugger.execution_state = 'run'    -- or cpu.debug:go(), cpu.debug:step(1)
```

MAME's debugger `none` runs the machine on at every stop. With the Lua channel open, Pinesy holds each stop instead, so `-debug -debugger none` is the headless debugger for the channel. `--paused` then holds the machine at its first instruction too. With debugger windows, or the GDB stub, a stop holds as it always does, and the channel works beside them.

```sh
Pinesy --lua 23948 -- tbblue -hard1 game.img -debug -debugger none -video none -sound none
```

## pinesy.symbols

The `pinesy` table is a global in every Lua chunk, not only the channel's: `-console`, `-autoboot_script` and other plugins have it too. Its functions for the Next's memory and MMU need a machine of MAME's `specnext` driver (`tbblue` and its models).

```lua
pinesy.symbols.load('/path/game.map')                  -- z88dk
pinesy.symbols.load('/path/prog.sld')                  -- sjasmplus --sld
pinesy.symbols.load('/path/prog.sld', { pages = { [4] = 0x5a, [5] = 0x5b } })

local s = pinesy.symbols.find('_score')                -- or 'MODULE.label', or 'label'
pinesy.symbols.read('_score', 2)                       -- 2 bytes, little-endian
pinesy.symbols.write('_score', 2, 1000)
pinesy.symbols.break_at('_update')                     -- a breakpoint's number, for bpclear
pinesy.symbols.where()                                 -- the PC: { text = '_update+$12 src/game.c:310', ... }
for _, f in ipairs(pinesy.symbols.backtrace()) do print(f.text) end
```

- `load(path, options)` reads a file, z88dk or SLD by its content, and adds its symbols to the ones the other functions search. It returns the file's table (`path`, `format`, `symbols`, `lines`). `options.pages` maps a page in the file to the page the program has at run time (see SLD files below): a RAM page, or in an SLD file of NextZXOS's device, a page of that device.
- `clear()` forgets every file, and `files()` gives the loaded ones.
- `find(name)` gives a symbol: a table with `name`, `kind` (`"address"` or `"value"`), `value`, and for an address `address` (the CPU address it was built for) and, when it is banked, `location` and `offset`, with `file` and `line` where it is defined. `location` says where the symbol's memory is (see "Locations" below), and `offset` is the symbol's offset in that 8K piece. A symbol in a RAM page also has `page`. The full name is tried first in every file, then an SLD label's own name.
- `read(name, size)` and `write(name, size, value)` read and write `size` bytes (1 by default), little-endian. A banked symbol is read in its own memory, whatever is mapped now; a write to a ROM changes the copy the machine runs. Any other symbol is read at its CPU address, in the memory mapped there now. A value is not an address, and gives an error.
- `break_at(name)` sets a breakpoint at a symbol's CPU address. For a banked symbol it fires only while the symbol's memory is mapped at that address (see "Locations"). It returns the breakpoint's number.
- `where(address)` gives where a CPU address is (the PC without one), by the memory mapped there now: `symbol`, `offset` from it, `file` and `line`, `sram` (the SRAM page, below), and `text`, which is all of these on one line. An SLD file gives the exact line of the instruction, and for an instruction from a macro, `macro_file` and `macro_line` as well. Where an SLD file has more than one block at a place, `lines` has every line there, and `text` names them all. A z88dk map gives the line where the nearest symbol at or below the address is defined: for C, the function's first line. It gives `nil` when no file has the address.
- `backtrace(depth)` gives the PC, then each word on the stack from SP up that is a return address: the instruction before it is a CALL, or an RST from 8 to $30, in the memory mapped now. The Z80 keeps no frames, so a word that only looks like a return address is in the list too, and so are words above the top of the stack. At most `depth` entries (16), from the first 128 stack words. Each has `sp`, `address`, `where` and `text`.

### Locations

All the memory the Next's CPU can see is SRAM in MAME's driver, in 8K pieces: SRAM pages. A location is one of them:

| `location` | SRAM page | Where the CPU sees it |
|---|---|---|
| `{ kind = "ram", page = p }` | p + $20 | RAM page p (0-223), in a slot that NextRegs $50-$57 give it |
| `{ kind = "rom", rom = n }` | 2n, 2n + 1 | ROM n (0-3), at $0000-$3FFF |
| `{ kind = "altrom", half = h }` | 12 + 2h, 13 + 2h | the alternate ROM's half h, at $0000-$3FFF |
| `{ kind = "divmmc_rom" }` | 8 | the DivMMC ROM, at $0000-$1FFF |
| `{ kind = "multiface_rom" }` | 10 | the Multiface ROM, at $0000-$1FFF |
| `{ kind = "divmmc_ram", bank = n }` | 16 + n | DivMMC RAM bank n (0-15), at $2000-$3FFF |

Every location has `sram`, its SRAM page. A z88dk map gives RAM pages only; an SLD file gives the other kinds only with NextZXOS's own device (below).

The memory of an SRAM page is in `:ram` at `page * $2000`, except where the CPU sees RAM pages $0A and $0B (16K bank 5), in the `:bram_bank5` share, and RAM page $0E (the first half of bank 7), in the `:bram_bank7` share. In slots 0 and 1 the driver keeps the SRAM page it mapped in the slot's memory bank, `:bank_ram0` and `:bank_ram1` (`manager.machine.memory.banks[":bank_ram0"].entry`); that is how `pinesy.next.sram_page_of` knows which ROM, DivMMC or Multiface memory is there.

A breakpoint on a RAM page has a debugger condition on the MMU, which MAME checks itself. In slots 0 and 1 the DivMMC and the Multiface can be mapped over the MMU's page, and the condition does not see them. The debugger's expressions cannot read which ROM, DivMMC or Multiface memory is mapped, so a breakpoint on those kinds stops at its address, and the Pinesy plugin, at the next periodic callback, runs the machine on at once when the memory there is not the symbol's. It knows its stop from MAME's "Stopped at breakpoint n" line in the debugger's console, which shows for each such stop, and tests each stop once. A breakpoint on a ROM also has the condition that the slot's MMU page is a ROM's ($E0 or more), so it stops only where a ROM can be. The memory at an address is the memory as the CPU reaches it, before it fetches there; a DivMMC automap that the fetch itself sets off is not mapped yet.

`pinesy.next` has what these use:

- `mmu(slot)`: the page in an 8K slot, 0 to 7. It reads NextReg $50 + slot through the driver's `:regs_map` space, which leaves the NextReg selected on port $243B as the running program left it.
- `page_of(address)`: the page that the MMU has at a CPU address now, and the address's offset in the page.
- `sram_page_of(address)`: the SRAM page at a CPU address now; `nil` where nothing is mapped.
- `read(page, offset, size)` and `write(page, offset, size, value)`: memory by RAM page. An offset past the page's end goes on into the next page. `read_sram` and `write_sram` do the same by SRAM page.
- `break_page(page, offset, slot)`: a breakpoint at `offset` in the slot, with a condition that the slot has the RAM page. Without a slot, one breakpoint in each of the 8 slots. It returns the breakpoints' numbers.
- `pages()`: how many 8K pages of RAM the machine has.
- `is_next()`: true on a machine of the `specnext` driver.

### z88dk map files

A z88dk map file has a line for each symbol:

```
_bolt_on    = $2AC00B ; addr, public, , bank_riders, BANK_21, src/riders/riders.c:820
_main       = $9216 ; addr, public, , main, code_compiler, src/main.c:760
NEXTOS_VERSION = $FFFFFFFFFFFFFFFF ; const, local, , zxn_crt_asm_m4, , .../zxn_crt.asm.m4:3169
```

The fields after `;` are the kind (`addr` or `const`), the scope (`public` or `local`), an empty field, the module, the section, and the file and line.

- `const` is a value, never an address. Values can be written as 64 bits: `$FFFFFFFFFFFFFFFF` is -1.
- A 24-bit address is banked. The top byte is the 8K page at the start of its 16K bank, and the low 16 bits are its CPU address in slots 6 and 7 ($C000 to $FFFF): `$2AC00B` is page $2A, offset $000B, CPU address $C00B, and `$2AE2B4` is page $2B, offset $02B4. The page is `top byte + (address - $C000) / $2000`.
- A 16-bit address in a section `BANK_nn` (also `BANK_nn_L` and `BANK_nn_H`) is in 16K bank nn, decimal: 8K pages 2nn and 2nn+1, by its offset from $C000. In a section `PAGE_nn` it is in 8K page nn.
- Any other address has no page.
- A name can be both `public` in one module and `local` in others; `find` gives the public one. Locals of the same name in different modules are all in the file's `symbols`.

### sjasmplus SLD files

`sjasmplus --sld=prog.sld` writes an SLD file (`SLD.data.version 1`). Each line is `file|line|definition file|definition line|page|address|type|data`:

```
DPM.asm|10||0|-1|-1|Z|pages.size:8192,pages.count:224,slots.count:8,slots.adr:0,8192,...
ROM.asm|883||0|4|34091|L|KERNEL,keyboard_in,wait,+local,+used
addresses.asm|14||0|-1|65024|L|,BIOS_A,,+equ,+used
ROM.asm|884||0|4|34091|T|
ROM.asm|56|macros.asm|28|4|32768|T|
```

- `Z` gives the device's page size and page count. Pages are in that size; `pinesy.symbols` turns them into 8K pages. A file can have more than one `Z` line, and each applies to the lines after it.
- `L` is a label: module, name, local name and flags. Its full name is `module.name.local`, and `find` also takes the name or the local name alone. An `+equ` label or a structure field (`+struct_def`) is a value, with page -1. `+module`, `+endmod` and `+macro` lines are not symbols.
- `T` is an instruction at its source line: the exact line that `where` gives. The definition file and line are the macro's, for an instruction from a macro.
- The page is the device page the assembler put the code in. A program that runs from those pages (a NEX that sjasmplus wrote with `SAVENEX`, for example) needs nothing more. A program that gets its pages at run time, such as a dot command that asks NextZXOS for pages and maps them itself, runs from other pages: read them with `pinesy.next.mmu` while it runs, and give them to `load` as `options.pages`. Until then, `where` finds the code of such a program by its CPU address alone, and `break_at` waits for the assembler's page.

An SLD file of NextZXOS's own source uses a device of its own with 254 8K pages: its `Z` line has `pages.size:8192,pages.count:254`, and each line's page is the memory the code runs in on a Next, at the address it runs at there. Pages 0-223 are RAM pages; 224-231 are ROMs 0-3, two pages each; 232-235 the alternate ROM's two halves, two pages each; 236 the DivMMC ROM; 237 the Multiface ROM; and 238-253 the DivMMC RAM banks 0-15. Each is an 8K piece, as in the table under "Locations". `pinesy.symbols` reads these pages only from a file with that `Z` line. In such a file some blocks of code share a page and address, because they run there at different times; `where` names them all. Code that NextZXOS gives a DivMMC bank at run time, such as a driver that `IDE_BANK` gets a bank for, is in the file at a stand-in page; `options.pages` maps that page to the bank's (`{ [253] = 238 + bank }`).

## A session

```sh
Pinesy --lua 23948 -- tbblue -hard1 speeder.img -bios v30303 \
    -debug -debugger none -video none -sound none &

pinesy-lua 23948 -e 'pinesy.symbols.load("/build/speeder.map") return #pinesy.symbols.files()'
pinesy-lua 23948 -e 'pinesy.symbols.break_at("_riders_frame")
                     return pinesy.wait_stop(60)'          # 58036: $E2B4
pinesy-lua 23948 -e 'return pinesy.symbols.where().text'  # _riders_frame src/riders/riders.c:7376
pinesy-lua 23948 -e 'return pinesy.symbols.read("_sc_runs", 2), pinesy.next.mmu(7)'
pinesy-lua 23948 -e 'for _, f in ipairs(pinesy.symbols.backtrace()) do print(f.text) end'
pinesy-lua 23948 -e 'manager.machine.devices[":maincpu"].debug:bpclear()
                     manager.machine.debugger.execution_state = "run"'
pinesy-lua 23948 -e 'manager.machine:exit()'
```

## Where it lives

- `engine/osd/luachannel.cpp`: the sockets. A listening socket and its connections, polled without blocking and without a thread, and the framing of requests and replies. It gives MAME's Lua state the table `_pinesy_channel` (`poll`, `reply`, `address`). `pinesy_set_lua_channel()` and `pinesy_lua_channel_valid()` in `engine/include/pinesy.h` are its C interface.
- `plugins/pinesy`: the Pinesy plugin, a MAME plugin that starts by default. `channel.lua` runs the chunks and makes the replies, `symbols.lua` is `pinesy.symbols`, `next.lua` is `pinesy.next`, and `json.lua` the replies' JSON. The apps put it in their resources folder as `pinesy-plugins`, which MAME searches after its own `plugins`.

The sockets are C++ because MAME's own socket files cannot serve a channel: a listening one takes a single connection and never listens again, and Lua cannot tell the end of a connection from no data yet. The session is a plugin because Lua is the right language for it, and because a plugin's `pinesy` table is there for every Lua chunk in the process, so a `-console` session or an autoboot script can load symbols too. `-noplugin pinesy` turns the plugin off, and with it the channel.
