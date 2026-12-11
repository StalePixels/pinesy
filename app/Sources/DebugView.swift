// A MAME debug view in AppKit: a grid of characters, each with
// attributes, that scrolls over a larger whole. Every MAME debugger draws
// these views; the engine gives them through pinesy_debug_view_*.

import AppKit
import CPinesy

@MainActor
final class DebugView: NSView {
    private(set) var handle: OpaquePointer?
    private let vertical = NSScroller()
    private let horizontal = NSScroller()
    private let font: NSFont
    private var cell = NSSize.zero
    private var scrolling = false
    private var selfBox: Unmanaged<DebugView>?

    /// Raised when what the view shows changes, before it is drawn again.
    var changed: () -> Void = {}

    /// Raised after the view is brought up to date.
    var updated: () -> Void = {}

    /// Items a window adds to the view's context menu, after Copy Visible
    /// and Paste.
    var contextItems: (NSMenu) -> Void = { _ in }

    init(type: Int32) {
        font = Self.debuggerFont()
        super.init(frame: NSRect(x: 0, y: 0, width: 200, height: 100))
        let box = Unmanaged.passUnretained(self)
        selfBox = box
        handle = pinesy_debug_view_create(type, Self.changedCallback, box.toOpaque())
        cell = Self.cellSize(font)
        for scroller in [vertical, horizontal] {
            scroller.scrollerStyle = .legacy
            scroller.controlSize = .small
            scroller.isEnabled = true
            scroller.target = self
            scroller.action = #selector(scrolled(_:))
            scroller.isHidden = true
            addSubview(scroller)
        }
        setAccessibilityElement(true)
        setAccessibilityRole(.textArea)
    }

    @available(*, unavailable)
    required init?(coder: NSCoder) {
        fatalError("init(coder:) is not used")
    }

    /// The view's machine has gone, or its window: nothing more is asked
    /// of it.
    func destroy() {
        if let handle {
            pinesy_debug_view_destroy(handle)
        }
        handle = nil
    }

    nonisolated private static let changedCallback: pinesy_pump_fn = { context in
        guard let context else { return }
        let view = Unmanaged<DebugView>.fromOpaque(context).takeUnretainedValue()
        MainActor.assumeIsolated {
            view.changed()
            view.refresh()
        }
    }

    // MARK: - The font

    /// MAME's debugger font, with the Qt debugger's default: "auto", and a
    /// font that macOS does not have, give Courier New, and no size gives
    /// 11 points.
    private static func debuggerFont() -> NSFont {
        var points: Double = 0
        let family = Debugger.text { points = pinesy_debug_font($0, $1) }
        let size = CGFloat(points > 0 ? points : 11)
        if family != "auto", !family.isEmpty, let font = NSFont(name: family, size: size) {
            return font
        }
        return NSFont(name: "Courier New", size: size) ?? .monospacedSystemFont(ofSize: size, weight: .regular)
    }

    private static func cellSize(_ font: NSFont) -> NSSize {
        let width = ("MMMMMMMMMM" as NSString).size(withAttributes: [.font: font]).width / 10
        let height = NSLayoutManager().defaultLineHeight(for: font)
        return NSSize(width: width, height: ceil(height))
    }

    // MARK: - Layout

    override var isFlipped: Bool { true }

    private var bar: CGFloat { NSScroller.scrollerWidth(for: .small, scrollerStyle: .legacy) }

    /// The part of the view with the characters, without the scroll bars.
    private var textArea: NSRect {
        var area = bounds
        if !vertical.isHidden { area.size.width -= bar }
        if !horizontal.isHidden { area.size.height -= bar }
        return area
    }

    override func layout() {
        super.layout()
        placeScrollers()
        updateSize()
    }

    private func placeScrollers() {
        let area = textArea
        vertical.frame = NSRect(x: area.maxX, y: 0, width: bar, height: area.height)
        horizontal.frame = NSRect(x: 0, y: area.maxY, width: area.width, height: bar)
    }

    private func updateSize() {
        guard let handle, cell.width > 0 else { return }
        let area = textArea
        let columns = max(1, Int32(area.width / cell.width))
        let rows = max(1, Int32(area.height / cell.height))
        pinesy_debug_view_set_size(handle, columns, rows)
        refresh()
    }

    private func viewLayout() -> pinesy_debug_view_layout_t {
        var layout = pinesy_debug_view_layout_t()
        if let handle {
            pinesy_debug_view_layout(handle, &layout)
        }
        return layout
    }

    /// Draws the view again and brings the scroll bars up to date.
    func refresh() {
        guard handle != nil else { return }
        let layout = viewLayout()
        scrolling = true
        let showVertical = setBar(vertical, total: layout.total_rows, shown: layout.rows, position: layout.row)
        let showHorizontal = setBar(horizontal, total: layout.total_columns, shown: layout.columns, position: layout.column)
        scrolling = false
        if showVertical == vertical.isHidden || showHorizontal == horizontal.isHidden {
            vertical.isHidden = !showVertical
            horizontal.isHidden = !showHorizontal
            placeScrollers()
            updateSize()
            return
        }
        needsDisplay = true
        updated()
    }

    /// Sets the scroll bar; returns whether it is needed.
    private func setBar(_ scroller: NSScroller, total: Int32, shown: Int32, position: Int32) -> Bool {
        let maximum = max(0, total - shown)
        guard maximum > 0 else { return false }
        scroller.knobProportion = CGFloat(max(1, shown)) / CGFloat(max(1, total))
        scroller.doubleValue = Double(min(max(position, 0), maximum)) / Double(maximum)
        return true
    }

    @objc private func scrolled(_ sender: NSScroller) {
        guard !scrolling, let handle else { return }
        let layout = viewLayout()
        var column = layout.column, row = layout.row
        let isVertical = sender === vertical
        let total = isVertical ? layout.total_rows : layout.total_columns
        let shown = isVertical ? layout.rows : layout.columns
        let maximum = max(0, total - shown)
        var position = isVertical ? row : column
        switch sender.hitPart {
        case .decrementPage: position -= max(1, shown - 1)
        case .incrementPage: position += max(1, shown - 1)
        case .decrementLine: position -= 1
        case .incrementLine: position += 1
        default: position = Int32((sender.doubleValue * Double(maximum)).rounded())
        }
        position = min(max(position, 0), maximum)
        if isVertical { row = position } else { column = position }
        pinesy_debug_view_set_position(handle, column, row)
        refresh()
    }

    // MARK: - Drawing

    private var dark: Bool {
        effectiveAppearance.bestMatch(from: [.darkAqua, .aqua]) == .darkAqua
    }

    private static func colour(_ red: Int, _ green: Int, _ blue: Int) -> NSColor {
        NSColor(srgbRed: CGFloat(red) / 255, green: CGFloat(green) / 255, blue: CGFloat(blue) / 255, alpha: 1)
    }

    /// MAME's attributes, in the app's colours.
    private func background(_ attributes: UInt8) -> NSColor {
        let dark = self.dark
        if attributes & UInt8(PINESY_DEBUG_SELECTED) != 0 {
            return dark ? Self.colour(0x70, 0x30, 0x30) : Self.colour(0xff, 0xc0, 0xc0)
        }
        if attributes & UInt8(PINESY_DEBUG_CURRENT) != 0 {
            return dark ? Self.colour(0x60, 0x58, 0x10) : Self.colour(0xff, 0xf0, 0x80)
        }
        if attributes & UInt8(PINESY_DEBUG_VISITED) != 0 {
            return dark ? Self.colour(0x20, 0x38, 0x58) : Self.colour(0xc8, 0xe0, 0xff)
        }
        if attributes & UInt8(PINESY_DEBUG_ANCILLARY) != 0 {
            return dark ? Self.colour(0x30, 0x30, 0x30) : Self.colour(0xe4, 0xe4, 0xe4)
        }
        return dark ? Self.colour(0x1e, 0x1e, 0x1e) : .white
    }

    private func foreground(_ attributes: UInt8) -> NSColor {
        let dark = self.dark
        var red = dark ? 0xe0 : 0, green = dark ? 0xe0 : 0, blue = dark ? 0xe0 : 0
        if attributes & UInt8(PINESY_DEBUG_CHANGED) != 0 {
            (red, green, blue) = dark ? (0xff, 0x70, 0x70) : (0xc0, 0x00, 0x00)
        } else if attributes & UInt8(PINESY_DEBUG_INVALID) != 0 {
            (red, green, blue) = dark ? (0x80, 0xa0, 0xff) : (0x00, 0x00, 0xa0)
        } else if attributes & UInt8(PINESY_DEBUG_COMMENT) != 0 {
            (red, green, blue) = dark ? (0x70, 0xd0, 0x70) : (0x00, 0x80, 0x00)
        }
        if attributes & UInt8(PINESY_DEBUG_DISABLED) != 0 {
            (red, green, blue) = (red / 2 + 0x40, green / 2 + 0x40, blue / 2 + 0x40)
        }
        return Self.colour(red, green, blue)
    }

    override func draw(_ dirtyRect: NSRect) {
        background(0).setFill()
        bounds.fill()
        guard let handle, let data = pinesy_debug_view_data(handle) else { return }
        let layout = viewLayout()
        let columns = Int(layout.columns)
        for row in 0..<Int(layout.rows) {
            let y = CGFloat(row) * cell.height
            var column = 0
            // runs of characters with the same attributes, drawn as one string
            while column < columns {
                let attributes = data[(row * columns + column) * 2 + 1]
                var end = column
                var bytes: [UInt8] = []
                while end < columns, data[(row * columns + end) * 2 + 1] == attributes {
                    bytes.append(data[(row * columns + end) * 2])
                    end += 1
                }
                let x = CGFloat(column) * cell.width
                if attributes != 0 {
                    background(attributes).setFill()
                    NSRect(x: x, y: y, width: CGFloat(end - column) * cell.width, height: cell.height).fill()
                }
                // the view's text is Latin-1
                let text = String(bytes: bytes.map { $0 < 0x20 ? 0x20 : $0 }, encoding: .isoLatin1) ?? ""
                if !text.trimmingCharacters(in: .whitespaces).isEmpty {
                    (text as NSString).draw(at: NSPoint(x: x, y: y), withAttributes: [.font: font, .foregroundColor: foreground(attributes)])
                }
                column = end
            }
        }
        if layout.cursor_visible != 0, window?.firstResponder === self {
            let column = layout.cursor_column - layout.column
            let row = layout.cursor_row - layout.row
            if column >= 0, row >= 0, column < layout.columns, row < layout.rows {
                foreground(0).setStroke()
                NSBezierPath(rect: NSRect(x: CGFloat(column) * cell.width + 0.5, y: CGFloat(row) * cell.height + 0.5,
                                          width: cell.width - 1, height: cell.height - 1)).stroke()
            }
        }
    }

    override func viewDidChangeEffectiveAppearance() {
        super.viewDidChangeEffectiveAppearance()
        needsDisplay = true
    }

    // MARK: - The cursor in the layout

    /// The cursor of a view that has one, in the layout, with MAME's names:
    /// <selection visible start_x start_y>, as MAME's own debuggers keep it.
    func saveSelection(_ element: XMLElement) {
        guard handle != nil else { return }
        let layout = viewLayout()
        guard layout.cursor_supported != 0 else { return }
        let selection = XMLElement(name: "selection")
        selection.setAttribute("visible", Int(layout.cursor_visible))
        selection.setAttribute("start_x", Int(layout.cursor_column))
        selection.setAttribute("start_y", Int(layout.cursor_row))
        element.addChild(selection)
    }

    func restoreSelection(_ element: XMLElement) {
        guard let handle, let selection = element.elements(forName: "selection").first else { return }
        let layout = viewLayout()
        guard layout.cursor_supported != 0 else { return }
        func read(_ name: String, _ value: Int32) -> Int32 {
            selection.attribute(forName: name)?.stringValue.flatMap { Int32($0) } ?? value
        }
        pinesy_debug_view_set_cursor(handle, read("visible", layout.cursor_visible),
                                     read("start_x", layout.cursor_column), read("start_y", layout.cursor_row))
        refresh()
    }

    // MARK: - Mouse and keys

    override var acceptsFirstResponder: Bool { true }

    override func becomeFirstResponder() -> Bool {
        needsDisplay = true
        return true
    }

    override func resignFirstResponder() -> Bool {
        needsDisplay = true
        return true
    }

    /// The character under a point of the view, in the part shown.
    private func character(at point: NSPoint) -> (column: Int32, row: Int32) {
        let layout = viewLayout()
        let column = min(Int32(point.x / cell.width), max(0, layout.columns - 1))
        let row = min(Int32(point.y / cell.height), max(0, layout.rows - 1))
        return (max(0, column), max(0, row))
    }

    override func mouseDown(with event: NSEvent) {
        window?.makeFirstResponder(self)
        guard let handle else { return }
        let at = character(at: convert(event.locationInWindow, from: nil))
        pinesy_debug_view_click(handle, 0, at.column, at.row)
        refresh()
    }

    override func otherMouseDown(with event: NSEvent) {
        window?.makeFirstResponder(self)
        guard let handle, event.buttonNumber == 2 else { return }
        let at = character(at: convert(event.locationInWindow, from: nil))
        pinesy_debug_view_click(handle, 2, at.column, at.row)
        refresh()
    }

    /// A right click, or a Control-click, puts the cursor there, then opens
    /// the context menu.
    override func menu(for event: NSEvent) -> NSMenu? {
        window?.makeFirstResponder(self)
        guard let handle else { return nil }
        let layout = viewLayout()
        if layout.cursor_supported != 0 {
            let at = character(at: convert(event.locationInWindow, from: nil))
            pinesy_debug_view_set_cursor(handle, 1, layout.column + at.column, layout.row + at.row)
            refresh()
        }
        let menu = NSMenu(title: "Context")
        menu.addItem(menuItem("Copy Visible") { [weak self] in self?.copyVisible() })
        let paste = menuItem("Paste") { [weak self] in
            if let text = NSPasteboard.general.string(forType: .string) {
                self?.type(text)
            }
        }
        paste.isEnabled = NSPasteboard.general.string(forType: .string) != nil
        menu.autoenablesItems = false
        menu.addItem(paste)
        contextItems(menu)
        return menu
    }

    /// Pasted text: its printable ASCII characters, as typed keys.
    private func type(_ text: String) {
        guard let handle else { return }
        for scalar in text.unicodeScalars where scalar.value >= 32 && scalar.value <= 127 {
            pinesy_debug_view_char(handle, Int32(scalar.value))
        }
        refresh()
    }

    /// The characters shown, row by row, without the spaces at the end of a
    /// row, on the clipboard.
    func visibleText() -> String {
        guard let handle, let data = pinesy_debug_view_data(handle) else { return "" }
        let layout = viewLayout()
        var text = ""
        for row in 0..<Int(layout.rows) {
            var bytes: [UInt8] = []
            for column in 0..<Int(layout.columns) {
                bytes.append(data[(row * Int(layout.columns) + column) * 2])
            }
            let line = String(bytes: bytes, encoding: .isoLatin1) ?? ""
            var trimmed = Substring(line)
            while let last = trimmed.last, last == " " || last == "\t" || last == "\r" || last == "\n" || last == "\u{0B}" {
                trimmed.removeLast()
            }
            text += trimmed + "\n"
        }
        return text
    }

    private func copyVisible() {
        NSPasteboard.general.clearContents()
        NSPasteboard.general.setString(visibleText(), forType: .string)
    }

    /// A notch of the wheel scrolls three rows, or three columns sideways;
    /// a trackpad scrolls by the distance it gives.
    override func scrollWheel(with event: NSEvent) {
        guard let handle else { return }
        let layout = viewLayout()
        func step(_ delta: CGFloat, _ size: CGFloat) -> Int32 {
            if event.hasPreciseScrollingDeltas {
                return Int32((delta / size).rounded())
            }
            return delta == 0 ? 0 : (delta > 0 ? 3 : -3)
        }
        let rows = step(event.scrollingDeltaY, cell.height)
        let columns = step(event.scrollingDeltaX, cell.width)
        guard rows != 0 || columns != 0 else { return }
        let row = min(max(layout.row - rows, 0), max(0, layout.total_rows - layout.rows))
        let column = min(max(layout.column - columns, 0), max(0, layout.total_columns - layout.columns))
        pinesy_debug_view_set_position(handle, column, row)
        refresh()
    }

    /// The keys MAME's own debuggers give a view: the arrows, Page Up, Page
    /// Down, Home and End, and hex digits, which edit memory. Each shows the
    /// cursor. Command with Home, End and the arrows is Qt's Ctrl.
    override func keyDown(with event: NSEvent) {
        guard let handle else { return }
        let command = event.modifierFlags.contains(.command)
        let typed = !command && !event.modifierFlags.contains(.option) && !event.modifierFlags.contains(.control)
        var key: Int32 = 0
        switch Int(event.charactersIgnoringModifiers?.unicodeScalars.first?.value ?? 0) {
        case NSUpArrowFunctionKey: key = PINESY_DEBUG_KEY_UP
        case NSDownArrowFunctionKey: key = PINESY_DEBUG_KEY_DOWN
        case NSLeftArrowFunctionKey: key = command ? PINESY_DEBUG_KEY_CTRL_LEFT : PINESY_DEBUG_KEY_LEFT
        case NSRightArrowFunctionKey: key = command ? PINESY_DEBUG_KEY_CTRL_RIGHT : PINESY_DEBUG_KEY_RIGHT
        case NSPageUpFunctionKey: key = PINESY_DEBUG_KEY_PAGE_UP
        case NSPageDownFunctionKey: key = PINESY_DEBUG_KEY_PAGE_DOWN
        case NSHomeFunctionKey: key = command ? PINESY_DEBUG_KEY_CTRL_HOME : PINESY_DEBUG_KEY_HOME
        case NSEndFunctionKey: key = command ? PINESY_DEBUG_KEY_CTRL_END : PINESY_DEBUG_KEY_END
        default:
            if typed, let typedKey = event.characters?.lowercased().unicodeScalars.first?.value,
               (48...57).contains(typedKey) || (97...102).contains(typedKey) {
                key = Int32(typedKey)
            }
        }
        guard key != 0 else {
            super.keyDown(with: event)
            return
        }
        let layout = viewLayout()
        if layout.cursor_supported != 0 {
            pinesy_debug_view_set_cursor(handle, 1, layout.cursor_column, layout.cursor_row)
        }
        pinesy_debug_view_char(handle, key)
        refresh()
    }
}

extension XMLElement {
    func setAttribute(_ name: String, _ value: Int) {
        setAttribute(name, String(value))
    }

    func setAttribute(_ name: String, _ value: String) {
        if let node = XMLNode.attribute(withName: name, stringValue: value) as? XMLNode {
            removeAttribute(forName: name)
            addAttribute(node)
        }
    }

    func int(_ name: String) -> Int? {
        attribute(forName: name)?.stringValue.flatMap { Int($0.trimmingCharacters(in: .whitespaces)) }
    }
}
