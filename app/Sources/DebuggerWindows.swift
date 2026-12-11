// The debugger's other windows: memory, disassembly, the machine's log,
// the points, the devices and a device, as MAME's Qt debugger has them.

import AppKit
import CPinesy

final class MemoryWindow: DebuggerWindow {
    override class var layoutType: Int { 2 }
    override var selectionView: DebugView? { memoryView }

    private var memoryView: DebugView!
    private var source: NSPopUpButton!
    private var expression: HistoryField!
    private var format: Choice!
    private var addressMode: Choice!
    private var radix: Choice!
    private var reverse: NSMenuItem!

    init(layout: XMLElement?) {
        super.init(title: "Debug: Memory View", width: 800, height: 400, layout: layout)
        let view = self.view(PINESY_DEBUG_MEMORY)
        memoryView = view
        if let handle = view.handle {
            _ = pinesy_debug_view_set_source_for_cpu(handle)
        }
        view.contextItems = { [unowned self] menu in lastPCItem(menu) }
        expression = Self.expressionBox(view, start: "0")
        source = Self.sourceList(view) { [unowned self] in sourceChanged() }

        let memory = self.memory()
        format = Choice(Int(memory.format)) { [unowned self] format in set { $0.format = Int32(format) } }
        addressMode = Choice(Int(memory.physical)) { [unowned self] physical in set { $0.physical = Int32(physical) } }
        radix = Choice(Int(memory.radix)) { [unowned self] radix in
            guard let handle = memoryView.handle else { return }
            pinesy_debug_view_set_address_radix(handle, Int32(radix))
            memoryView.refresh()
        }
        reverse = toggleItem("Reverse View", on: memory.reverse != 0, key: "r") { [unowned self] on in set { $0.reverse = on ? 1 : 0 } }
        let options = barMenu("Options", [
            format.item("1-byte Chunks (Hex)", 1, key: "1"),
            format.item("2-byte Chunks (Hex)", 2, key: "2"),
            format.item("4-byte Chunks (Hex)", 4, key: "4"),
            format.item("8-byte Chunks (Hex)", 8, key: "8"),
            format.item("1-byte Chunks (Octal)", 12, key: "3"),
            format.item("2-byte Chunks (Octal)", 13, key: "5"),
            format.item("4-byte Chunks (Octal)", 14, key: "7"),
            format.item("8-byte Chunks (Octal)", 15, key: "9"),
            format.item("32-bit Floating Point", 9, key: "f", modifiers: [.command, .shift]),
            format.item("64-bit Floating Point", 10, key: "d", modifiers: [.command, .shift]),
            format.item("80-bit Floating Point", 11, key: "e", modifiers: [.command, .shift]),
            .separator(),
            addressMode.item("Logical Addresses", 0, key: "g"),
            addressMode.item("Physical Addresses", 1, key: "y"),
            .separator(),
            radix.item("Hexadecimal Addresses", 16, key: "h", modifiers: [.command, .shift]),
            radix.item("Decimal Addresses", 10),
            radix.item("Octal Addresses", 8, key: "o", modifiers: [.command, .shift]),
            .separator(),
            reverse,
            .separator(),
            menuItem("Increase Bytes Per Line", key: "p") { [unowned self] in set { $0.chunks_per_row += 1 } },
            menuItem("Decrease Bytes Per Line", key: "o") { [unowned self] in set { $0.chunks_per_row -= 1 } },
        ])
        build(Self.framed(view), bar: Self.bar([expression.field, source]), menus: [options])
    }

    private func memory() -> pinesy_debug_memory_t {
        var memory = pinesy_debug_memory_t()
        if let handle = memoryView.handle {
            pinesy_debug_view_memory(handle, &memory)
        }
        return memory
    }

    /// One setting of the view changed, the others as they are.
    private func set(_ change: (inout pinesy_debug_memory_t) -> Void) {
        guard let handle = memoryView.handle else { return }
        var memory = self.memory()
        let chunks = memory.chunks_per_row
        change(&memory)
        pinesy_debug_view_set_memory(handle, memory.format, memory.chunks_per_row == chunks ? 0 : memory.chunks_per_row,
                                     memory.reverse, memory.physical)
        memoryView.refresh()
    }

    /// A new memory space has formats and a radix of its own.
    private func sourceChanged() {
        let memory = self.memory()
        format.show(Int(memory.format))
        radix.show(Int(memory.radix))
    }

    /// The memory space of a device's address space, when the list has it.
    func selectSpace(tag: String, space: Int) {
        guard let handle = memoryView.handle else { return }
        let index = Int(pinesy_debug_view_source_for_space(handle, tag, Int32(space)))
        if index >= 0, index != source.indexOfSelectedItem {
            Self.chooseSource(source, index)
        }
    }

    /// A new memory window from this one shows the same space and address.
    override func openMemory() {
        let other = MemoryWindow(layout: nil)
        open(other)
        Self.chooseSource(other.source, source.indexOfSelectedItem)
        other.expression.text = Debugger.expression(memoryView)
        Self.submitExpression(other.memoryView, other.expression)
    }

    /// The last PC that wrote the memory at the cursor, to copy.
    private func lastPCItem(_ menu: NSMenu) {
        guard let handle = memoryView.handle else { return }
        var known: Int32 = -1
        let text = Debugger.text { known = pinesy_debug_view_memory_last_pc(handle, $0, $1) }
        guard known >= 0 else { return }
        let item = menuItem(text) {
            NSPasteboard.general.clearContents()
            NSPasteboard.general.setString(text, forType: .string)
        }
        item.isEnabled = known > 0
        menu.addItem(.separator())
        menu.addItem(item)
    }

    override func saveDetails(_ element: XMLElement) {
        let memory = self.memory()
        element.setAttribute("memoryregion", source.indexOfSelectedItem)
        element.setAttribute("reverse", Int(memory.reverse))
        element.setAttribute("addressmode", Int(memory.physical))
        element.setAttribute("addressradix", Int(memory.radix))
        element.setAttribute("dataformat", Int(memory.format))
        element.setAttribute("rowchunks", Int(memory.chunks_per_row))
        Self.saveExpression(element, memoryView)
    }

    override func saveHistory(_ element: XMLElement) {
        expression.history.save(element)
    }

    /// In the order MAME's own debuggers restore it: each setting as if
    /// chosen in the menu.
    override func restore(_ element: XMLElement) {
        Self.chooseSource(source, element.int("memoryregion"))
        let memory = self.memory()
        if let reversed = element.int("reverse"), (reversed != 0) != (memory.reverse != 0) {
            set { $0.reverse = reversed != 0 ? 1 : 0 }
            reverse.state = reversed != 0 ? .on : .off
        }
        if let mode = element.int("addressmode"), mode == 0 || mode == 1 {
            addressMode.choose(mode)
        }
        if let radix = element.int("addressradix"), [16, 10, 8].contains(radix) {
            self.radix.choose(radix)
        }
        if let format = element.int("dataformat"), [1, 2, 4, 8].contains(format) || (9...15).contains(format) {
            self.format.choose(format)
        }
        if let chunks = element.int("rowchunks") {
            set { $0.chunks_per_row = Int32(chunks) }
        }
        Self.restoreExpression(element, memoryView, expression)
        expression.history.restore(element)
    }
}

final class DisassemblyWindow: DebuggerWindow {
    override class var layoutType: Int { 3 }
    override var selectionView: DebugView? { disassemblyView }

    private var disassemblyView: DebugView!
    private var source: NSPopUpButton!
    private var expression: HistoryField!
    private var rightColumn: Choice!
    private var breakpoints: BreakpointItems!

    init(layout: XMLElement?) {
        super.init(title: "Debug: Disassembly View", width: 800, height: 400, layout: layout)
        let view = self.view(PINESY_DEBUG_DISASSEMBLY)
        disassemblyView = view
        if let handle = view.handle {
            _ = pinesy_debug_view_set_source_for_cpu(handle)
        }
        expression = Self.expressionBox(view, start: "curpc")
        source = Self.sourceList(view)
        breakpoints = BreakpointItems(toggle: { [unowned self] in act(pinesy_debug_view_toggle_breakpoint) },
                                      enable: { [unowned self] in act(pinesy_debug_view_enable_breakpoint) },
                                      runToCursor: { [unowned self] in act(pinesy_debug_view_run_to_cursor) })
        rightColumn = Choice(1) { [unowned self] column in
            guard let handle = disassemblyView.handle else { return }
            pinesy_debug_view_set_disassembly(handle, Int32(column))
            disassemblyView.refresh()
        }
        let options = barMenu("Options", breakpoints.items + [.separator()] + BreakpointItems.rightColumn(rightColumn))
        view.updated = { [unowned self] in
            var cursor = pinesy_debug_cursor_t()
            let haveCursor = disassemblyView.handle.map { pinesy_debug_view_cursor($0, &cursor) != 0 } == true && cursor.visible != 0
            breakpoints.update(haveCursor: haveCursor, cursor: cursor)
        }
        build(Self.framed(view), bar: Self.bar([expression.field, source]), menus: [options])
    }

    /// An Options action at the cursor, on this view's CPU.
    private func act(_ action: (OpaquePointer?) -> Int32) {
        guard let handle = disassemblyView.handle else { return }
        _ = action(handle)
        Debugger.refreshAll()
    }

    /// A new disassembly window from this one shows the same CPU and address.
    override func openDisassembly() {
        let other = DisassemblyWindow(layout: nil)
        open(other)
        Self.chooseSource(other.source, source.indexOfSelectedItem)
        other.expression.text = Debugger.expression(disassemblyView)
        Self.submitExpression(other.disassemblyView, other.expression)
    }

    override func saveDetails(_ element: XMLElement) {
        element.setAttribute("cpu", source.indexOfSelectedItem)
        element.setAttribute("rightbar", rightColumn.value)
        Self.saveExpression(element, disassemblyView)
    }

    override func saveHistory(_ element: XMLElement) {
        expression.history.save(element)
    }

    override func restore(_ element: XMLElement) {
        Self.chooseSource(source, element.int("cpu"))
        if let column = element.int("rightbar"), BreakpointItems.isRightColumn(column) {
            rightColumn.choose(column)
        }
        Self.restoreExpression(element, disassemblyView, expression)
        expression.history.restore(element)
    }
}

final class LogWindow: DebuggerWindow {
    override class var layoutType: Int { 4 }
    override var selectionView: DebugView? { logView }

    private var logView: DebugView!

    init(layout: XMLElement?) {
        super.init(title: "Debug: Machine Log", width: 800, height: 400, layout: layout)
        logView = view(PINESY_DEBUG_LOG)
        build(Self.framed(logView))
    }
}

/// Breakpoints, watchpoints, registerpoints or exception points, one kind
/// at a time: the Options menu chooses the one shown, and the title names
/// it, as in MAME's Qt debugger.
final class PointsWindow: DebuggerWindow {
    override class var layoutType: Int { 5 }
    override var selectionView: DebugView? { views[kind.value] }

    private static let titles = ["Debug: All Breakpoints", "Debug: All Watchpoints", "Debug: All Registerpoints", "Debug: All Exceptionpoints"]
    private var kind: Choice!

    init(layout: XMLElement?) {
        super.init(title: Self.titles[0], width: 800, height: 400, layout: layout)
        let shown = NSView()
        var frames: [NSView] = []
        for type in [PINESY_DEBUG_BREAKPOINTS, PINESY_DEBUG_WATCHPOINTS, PINESY_DEBUG_REGISTER_POINTS, PINESY_DEBUG_EXCEPTION_POINTS] {
            let frame = Self.framed(view(type))
            frame.translatesAutoresizingMaskIntoConstraints = false
            frame.isHidden = !frames.isEmpty
            shown.addSubview(frame)
            NSLayoutConstraint.activate([
                frame.leadingAnchor.constraint(equalTo: shown.leadingAnchor),
                frame.trailingAnchor.constraint(equalTo: shown.trailingAnchor),
                frame.topAnchor.constraint(equalTo: shown.topAnchor),
                frame.bottomAnchor.constraint(equalTo: shown.bottomAnchor),
            ])
            frames.append(frame)
        }
        kind = Choice(0) { [unowned self] type in
            for (index, frame) in frames.enumerated() {
                frame.isHidden = index != type
            }
            setTitle(Self.titles[type])
        }
        let options = barMenu("Options", [
            kind.item("Breakpoints", 0, key: "1"),
            kind.item("Watchpoints", 1, key: "2"),
            kind.item("Registerpoints", 2, key: "3"),
            kind.item("Exceptionpoints", 3, key: "4"),
        ])
        build(shown, menus: [options])
    }

    /// The kind shown: 0 breakpoints, 1 watchpoints, 2 registerpoints, 3
    /// exception points, as MAME numbers them.
    override func saveDetails(_ element: XMLElement) {
        element.setAttribute("bwtype", kind.value)
    }

    override func restore(_ element: XMLElement) {
        if let type = element.int("bwtype"), type >= 0, type < Self.titles.count {
            kind.choose(type)
        }
    }
}

/// The machine's devices, as a tree from the root device, with each
/// device's tag and name in two columns. The tag column fits the widest tag,
/// and its header's edge resizes it. A double click or Return on a device
/// opens its device window.
final class DevicesWindow: DebuggerWindow, NSOutlineViewDataSource, NSOutlineViewDelegate {
    override class var layoutType: Int { 6 }

    /// A device in the tree.
    private final class Device {
        let tag: String
        let shown: String
        let name: String
        let children: [Device]

        init(_ json: [String: Any], depth: Int) {
            tag = json["tag"] as? String ?? ":"
            shown = depth == 0 ? "<root>" : json["basetag"] as? String ?? ""
            name = json["name"] as? String ?? ""
            children = (json["children"] as? [[String: Any]] ?? []).map { Device($0, depth: depth + 1) }
        }
    }

    private var root: Device?
    private let outline = DeviceOutline()

    init(layout: XMLElement?) {
        super.init(title: "Debug: All Devices", width: 600, height: 400, layout: layout)
        if let json = Debugger.json({ pinesy_debug_devices($0, $1) }) as? [String: Any], json["tag"] != nil {
            root = Device(json, depth: 0)
        }
        let tagColumn = NSTableColumn(identifier: NSUserInterfaceItemIdentifier("tag"))
        tagColumn.title = "Tag"
        let nameColumn = NSTableColumn(identifier: NSUserInterfaceItemIdentifier("name"))
        nameColumn.title = "Name"
        outline.addTableColumn(tagColumn)
        outline.addTableColumn(nameColumn)
        outline.outlineTableColumn = tagColumn
        outline.columnAutoresizingStyle = .lastColumnOnlyAutoresizingStyle
        outline.dataSource = self
        outline.delegate = self
        outline.target = self
        outline.doubleAction = #selector(openDevice(_:))
        outline.activated = { [unowned self] in openDevice(nil) }
        outline.setAccessibilityLabel("Devices")
        outline.reloadData()
        outline.expandItem(nil, expandChildren: true)
        tagColumn.width = fittedTagWidth()

        let scroll = NSScrollView()
        scroll.documentView = outline
        scroll.hasVerticalScroller = true
        scroll.hasHorizontalScroller = true
        build(Self.framed(scroll))
    }

    /// The width that shows every tag whole, with its indentation and a gap
    /// before the name, as Qt's resizeColumnToContents() gives it.
    private func fittedTagWidth() -> CGFloat {
        var widest: CGFloat = 0
        for row in 0..<outline.numberOfRows {
            guard let device = outline.item(atRow: row) as? Device else { continue }
            let text = (device.shown as NSString).size(withAttributes: [.font: NSFont.systemFont(ofSize: NSFont.systemFontSize)]).width
            widest = max(widest, CGFloat(outline.level(forRow: row) + 1) * outline.indentationPerLevel + text)
        }
        return widest > 0 ? widest + 24 : 220
    }

    func outlineView(_ outlineView: NSOutlineView, numberOfChildrenOfItem item: Any?) -> Int {
        guard let device = item as? Device else { return root == nil ? 0 : 1 }
        return device.children.count
    }

    func outlineView(_ outlineView: NSOutlineView, child index: Int, ofItem item: Any?) -> Any {
        guard let device = item as? Device else { return root! }
        return device.children[index]
    }

    func outlineView(_ outlineView: NSOutlineView, isItemExpandable item: Any) -> Bool {
        !((item as? Device)?.children.isEmpty ?? true)
    }

    func outlineView(_ outlineView: NSOutlineView, viewFor tableColumn: NSTableColumn?, item: Any) -> NSView? {
        guard let device = item as? Device, let tableColumn else { return nil }
        let text = tableColumn.identifier.rawValue == "tag" ? device.shown : device.name
        let cell = NSTextField(labelWithString: text)
        cell.lineBreakMode = .byTruncatingTail
        return cell
    }

    @objc private func openDevice(_ sender: Any?) {
        let row = outline.clickedRow >= 0 ? outline.clickedRow : outline.selectedRow
        guard row >= 0, let device = outline.item(atRow: row) as? Device else { return }
        open(DeviceWindow(layout: nil, tag: device.tag))
    }
}

/// The devices tree: Return opens the device chosen.
private final class DeviceOutline: NSOutlineView {
    var activated: () -> Void = {}

    override func keyDown(with event: NSEvent) {
        if event.keyCode == 36 || event.keyCode == 76 {
            activated()
        } else {
            super.keyDown(with: event)
        }
    }
}

/// One device: its tag, name, short name and interfaces, and its address
/// spaces in numbered rows. A double click or Return on a space opens a
/// memory window on it.
final class DeviceWindow: DebuggerWindow, NSTableViewDataSource, NSTableViewDelegate {
    override class var layoutType: Int { 7 }

    private var tag = ":"
    private var spaces: [[String: Any]] = []
    private let table = DeviceOutlineTable()
    private static let columns = [("", "number"), ("Name", "name"), ("Data width", "data_width"), ("Address width", "address_width"),
                                  ("Address shift", "address_shift"), ("Alignment", "alignment"), ("Endianness", "endianness")]

    /// tag nil: the device the layout names, or the root device.
    init(layout: XMLElement?, tag: String?) {
        super.init(title: "Debug: Device", width: 600, height: 400, layout: layout)
        let wanted = tag ?? layout?.attribute(forName: "device-tag")?.stringValue ?? ":"
        let device = Debugger.json { pinesy_debug_device(wanted, $0, $1) } as? [String: Any] ?? [:]
        self.tag = device["tag"] as? String ?? wanted
        setTitle("Debug: Device \(self.tag)")

        let facts = NSGridView()
        facts.columnSpacing = 12
        facts.rowSpacing = 4
        func fact(_ label: String, _ value: String) {
            let name = NSTextField(labelWithString: label)
            let text = NSTextField(labelWithString: value)
            text.isSelectable = true
            facts.addRow(with: [name, text])
        }
        fact("Tag", self.tag)
        fact("Name", device["name"] as? String ?? "")
        fact("Shortname", device["shortname"] as? String ?? "")
        for (index, interface) in (device["interfaces"] as? [String] ?? []).enumerated() {
            fact(index == 0 ? "Interfaces" : "", interface)
        }
        var parts: [NSView] = [Self.framed(Self.padded(facts))]

        spaces = device["spaces"] as? [[String: Any]] ?? []
        if !spaces.isEmpty {
            for (title, identifier) in Self.columns {
                let column = NSTableColumn(identifier: NSUserInterfaceItemIdentifier(identifier))
                column.title = title
                column.width = identifier == "number" ? 32 : identifier == "name" ? 110 : 90
                table.addTableColumn(column)
            }
            table.dataSource = self
            table.delegate = self
            table.target = self
            table.doubleAction = #selector(openSpace(_:))
            table.activated = { [unowned self] in openSpace(nil) }
            table.setAccessibilityLabel("Address spaces")
            let scroll = NSScrollView()
            scroll.documentView = table
            scroll.hasVerticalScroller = true
            let label = NSTextField(labelWithString: "Address spaces")
            let box = NSStackView(views: [label, scroll])
            box.orientation = .vertical
            box.alignment = .leading
            box.edgeInsets = NSEdgeInsets(top: 6, left: 6, bottom: 6, right: 6)
            scroll.widthAnchor.constraint(equalTo: box.widthAnchor, constant: -12).isActive = true
            scroll.heightAnchor.constraint(greaterThanOrEqualToConstant: 120).isActive = true
            parts.append(Self.framed(box))
        }
        let stack = NSStackView(views: parts)
        stack.orientation = .vertical
        stack.alignment = .leading
        stack.spacing = 0
        for part in parts {
            part.widthAnchor.constraint(equalTo: stack.widthAnchor).isActive = true
        }
        build(stack)
    }

    private static func padded(_ view: NSView) -> NSView {
        let pad = NSStackView(views: [view])
        pad.edgeInsets = NSEdgeInsets(top: 8, left: 8, bottom: 8, right: 8)
        pad.alignment = .leading
        return pad
    }

    func numberOfRows(in tableView: NSTableView) -> Int {
        spaces.count
    }

    func tableView(_ tableView: NSTableView, viewFor tableColumn: NSTableColumn?, row: Int) -> NSView? {
        guard let identifier = tableColumn?.identifier.rawValue else { return nil }
        let space = spaces[row]
        // the row's number, from 1, as Qt's table numbers its rows
        let text: String = switch identifier {
        case "number": String(row + 1)
        case "name", "endianness": space[identifier] as? String ?? ""
        default: String(space[identifier] as? Int ?? 0)
        }
        return NSTextField(labelWithString: text)
    }

    @objc private func openSpace(_ sender: Any?) {
        let row = table.clickedRow >= 0 ? table.clickedRow : table.selectedRow
        guard row >= 0, row < spaces.count else { return }
        let memory = MemoryWindow(layout: nil)
        open(memory)
        memory.selectSpace(tag: tag, space: spaces[row]["index"] as? Int ?? 0)
    }

    override func saveDetails(_ element: XMLElement) {
        element.setAttribute("device-tag", tag)
    }
}

/// The address spaces table: Return opens the space chosen.
private final class DeviceOutlineTable: NSTableView {
    var activated: () -> Void = {}

    override func keyDown(with event: NSEvent) {
        if event.keyCode == 36 || event.keyCode == 76 {
            activated()
        } else {
            super.keyDown(with: event)
        }
    }
}
