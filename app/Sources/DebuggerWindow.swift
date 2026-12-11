// A window of the debugger, and the console window with its docks. The
// other windows are in DebuggerWindows.swift.

import AppKit
import CPinesy

/// The window AppKit shows. Its owner's menus take their keys before
/// anything in the window does, and before the app's menus, as the Qt
/// debugger's shortcuts do: AppKit asks the key window for a key
/// equivalent before the menu bar, and a key that is not one comes
/// through sendEvent.
final class DebuggerNSWindow: NSWindow {
    weak var owner: DebuggerWindow?

    override func performKeyEquivalent(with event: NSEvent) -> Bool {
        if let owner, owner.performKey(event) {
            return true
        }
        return super.performKeyEquivalent(with: event)
    }

    override func sendEvent(_ event: NSEvent) {
        if event.type == .keyDown, let owner, owner.performKey(event) {
            return
        }
        super.sendEvent(event)
    }
}

@MainActor
class DebuggerWindow: NSObject, NSWindowDelegate {
    let window: DebuggerNSWindow
    private(set) var views: [DebugView] = []
    private let layout: XMLElement?
    /// The window's menus, in the menu bar while it is the key window.
    private(set) var menus: [NSMenuItem] = []
    private(set) var closing = false

    /// MAME's number for the kind of window (xmlconfig.h), in the layout.
    class var layoutType: Int { 0 }

    /// The view whose cursor the layout keeps, as MAME's own debuggers do.
    var selectionView: DebugView? { nil }

    /// A window as the layout had it, or a new one with layout nil.
    init(title: String, width: CGFloat, height: CGFloat, layout: XMLElement?) {
        self.layout = layout
        window = DebuggerNSWindow(contentRect: NSRect(x: 0, y: 0, width: width, height: height),
                                  styleMask: [.titled, .closable, .miniaturizable, .resizable],
                                  backing: .buffered, defer: false)
        window.title = title
        window.isReleasedWhenClosed = false
        window.tabbingMode = .disallowed
        super.init()
        window.owner = self
        window.delegate = self
    }

    static func layoutType(of element: XMLElement) -> Int {
        element.int("type") ?? 0
    }

    func view(_ type: Int32) -> DebugView {
        let view = DebugView(type: type)
        views.append(view)
        return view
    }

    func setTitle(_ title: String) {
        window.title = title
    }

    /// The window's content, under the window's own bar when it has one,
    /// and its menus after the Debug menu. A window from the layout takes
    /// its place, size and settings from it.
    func build(_ content: NSView, bar: NSView? = nil, menus extra: [NSMenuItem] = []) {
        menus = [debugMenu()] + extra
        let stack = NSStackView()
        stack.orientation = .vertical
        stack.spacing = 0
        stack.alignment = .leading
        stack.distribution = .fill
        if let bar {
            stack.addArrangedSubview(bar)
            bar.setContentHuggingPriority(.required, for: .vertical)
        }
        stack.addArrangedSubview(content)
        content.setContentHuggingPriority(.defaultLow, for: .vertical)
        for view in stack.arrangedSubviews {
            view.widthAnchor.constraint(equalTo: stack.widthAnchor).isActive = true
        }
        window.contentView = stack
        if let layout {
            place(layout)
        } else {
            window.center()
        }
        window.makeKeyAndOrderFront(nil)
        if let layout {
            restore(layout)
            selectionView?.restoreSelection(layout)
        }
    }

    /// The window's menus, for the keys typed in it.
    func performKey(_ event: NSEvent) -> Bool {
        for item in menus {
            if let menu = item.submenu, menu.performKeyEquivalent(with: event) {
                return true
            }
        }
        return false
    }

    // MARK: - Places on the screen

    /// Places are as the Qt debugger keeps them on macOS: a window's
    /// top-left corner, in points from the top left of the main screen, and
    /// the size of its content.
    static var primaryTop: CGFloat { NSScreen.screens.first?.frame.maxY ?? 0 }

    static func topLeft(_ frame: NSRect) -> NSPoint {
        NSPoint(x: frame.minX, y: primaryTop - frame.maxY)
    }

    static func origin(topLeft: NSPoint, height: CGFloat) -> NSPoint {
        NSPoint(x: topLeft.x, y: primaryTop - topLeft.y - height)
    }

    /// A frame moved inside the visible area of the screen it is most on,
    /// or of the main screen, and no larger than that area.
    static func inside(_ frame: NSRect) -> NSRect {
        let screen = NSScreen.screens.max { a, b in
            let one = a.frame.intersection(frame), other = b.frame.intersection(frame)
            return one.width * one.height < other.width * other.height
        }
        guard let work = (screen?.frame.intersects(frame) == true ? screen : NSScreen.main)?.visibleFrame else { return frame }
        var placed = frame
        placed.size.width = min(placed.width, work.width)
        placed.size.height = min(placed.height, work.height)
        placed.origin.x = min(max(placed.minX, work.minX), work.maxX - placed.width)
        placed.origin.y = min(max(placed.minY, work.minY), work.maxY - placed.height)
        return placed
    }

    /// The window's place and size from the layout, kept inside the visible
    /// area of the screen it was on, which can have changed since.
    private func place(_ element: XMLElement) {
        guard let x = element.int("position_x"), let y = element.int("position_y"),
              let width = element.int("size_x"), let height = element.int("size_y"),
              width > 0, height > 0 else {
            window.center()
            return
        }
        var frame = window.frameRect(forContentRect: NSRect(x: 0, y: 0, width: width, height: height))
        frame.origin = Self.origin(topLeft: NSPoint(x: x, y: y), height: frame.height)
        window.setFrame(Self.inside(frame), display: false)
    }

    /// A window opened from this one: 100 points right of and below it, as
    /// in MAME's Qt debugger.
    func open(_ other: DebuggerWindow) {
        Debugger.add(other)
        let top = Self.topLeft(window.frame)
        var frame = other.window.frame
        frame.origin = Self.origin(topLeft: NSPoint(x: top.x + 100, y: top.y + 100), height: frame.height)
        other.window.setFrame(Self.inside(frame), display: true)
    }

    // MARK: - The layout

    /// The window's element in the layout.
    func save() -> XMLElement {
        let element = XMLElement(name: "window")
        element.setAttribute("type", Self.layoutType)
        if !window.isMiniaturized {
            let top = Self.topLeft(window.frame)
            let content = window.contentRect(forFrameRect: window.frame)
            element.setAttribute("position_x", Int(top.x.rounded()))
            element.setAttribute("position_y", Int(top.y.rounded()))
            element.setAttribute("size_x", Int(content.width.rounded()))
            element.setAttribute("size_y", Int(content.height.rounded()))
        }
        saveDetails(element)
        selectionView?.saveSelection(element)
        saveHistory(element)
        return element
    }

    /// What the window shows, besides its place: in the layout, and back.
    /// The history goes after the cursor, as MAME's own debuggers write it.
    func saveDetails(_ element: XMLElement) {}

    func saveHistory(_ element: XMLElement) {}

    func restore(_ element: XMLElement) {}

    // MARK: - Showing and closing

    /// A CPU stopped.
    func stopped() {
        refresh()
    }

    func refresh() {
        for view in views {
            view.refresh()
        }
    }

    func hide() {
        window.orderOut(nil)
    }

    func show() {
        if !window.isVisible {
            window.orderFront(nil)
        }
    }

    /// The machine has gone: the views go first, then the window.
    func closeWithMachine() {
        guard !closing else { return }
        closing = true
        for view in views {
            view.destroy()
        }
        window.close()
    }

    /// Close Window.
    func closeWindow() {
        window.close()
    }

    func windowWillClose(_ notification: Notification) {
        guard (notification.object as? NSWindow) === window else { return }
        for view in views {
            view.destroy()
        }
        Debugger.remove(self)
    }

    // MARK: - The Debug menu

    /// The Debug menu of MAME's Qt debugger, in every window: the new
    /// windows, running, stepping, the resets, and closing.
    private func debugMenu() -> NSMenuItem {
        barMenu("Debug", [
            menuItem("New Memory Window", key: "m") { [unowned self] in openMemory() },
            menuItem("New Disassembly Window", key: "d") { [unowned self] in openDisassembly() },
            menuItem("New Error Log Window", key: "l") { [unowned self] in open(LogWindow(layout: nil)) },
            menuItem("New (Break|Watch)points Window", key: "b") { [unowned self] in open(PointsWindow(layout: nil)) },
            menuItem("New Devices Window") { [unowned self] in open(DevicesWindow(layout: nil)) },
            .separator(),
            menuItem("Run", key: Key.function(5), modifiers: []) { Debugger.command("go") },
            menuItem("Run And Hide Debugger", key: Key.function(12), modifiers: []) { Debugger.runAndHide() },
            menuItem("Run to Next CPU", key: Key.function(6), modifiers: []) { Debugger.command("next") },
            menuItem("Run to Next Interrupt on This CPU", key: Key.function(7), modifiers: []) { Debugger.command("gint") },
            menuItem("Run to Next VBlank", key: Key.function(8), modifiers: []) { Debugger.command("gvblank") },
            .separator(),
            menuItem("Step Into", key: Key.function(11), modifiers: []) { Debugger.command("step") },
            menuItem("Step Over", key: Key.function(10), modifiers: []) { Debugger.command("over") },
            menuItem("Step Out", key: Key.function(11), modifiers: [.shift]) { Debugger.command("out") },
            // Xcode's key for Pause
            menuItem("Break", key: "y", modifiers: [.control, .command]) { pinesy_debug_break() },
            .separator(),
            // a soft reset, then a step: the CPU stops at the start again
            menuItem("Soft Reset", key: Key.function(3), modifiers: []) {
                _ = pinesy_reset(0)
                Debugger.command("step")
            },
            menuItem("Hard Reset", key: Key.function(3), modifiers: [.shift]) { _ = pinesy_reset(1) },
            .separator(),
            menuItem("Close Window", key: "w") { [unowned self] in closeWindow() },
            // Command-Q is the app's Quit on macOS, where Qt also moves an
            // action named Quit into the app's menu
            menuItem("Quit") { _ = pinesy_request_exit() },
        ])
    }

    func openMemory() {
        open(MemoryWindow(layout: nil))
    }

    func openDisassembly() {
        open(DisassemblyWindow(layout: nil))
    }

    // MARK: - Parts the windows share

    /// A view in a thin frame, as the Qt debugger's views have it.
    static func framed(_ view: NSView) -> NSView {
        let box = NSBox()
        box.boxType = .custom
        box.borderColor = .separatorColor
        box.borderWidth = 1
        box.cornerRadius = 0
        box.contentViewMargins = .zero
        box.titlePosition = .noTitle
        box.contentView = view
        let margin = NSView()
        box.translatesAutoresizingMaskIntoConstraints = false
        margin.addSubview(box)
        NSLayoutConstraint.activate([
            box.leadingAnchor.constraint(equalTo: margin.leadingAnchor, constant: 4),
            box.trailingAnchor.constraint(equalTo: margin.trailingAnchor, constant: -4),
            box.topAnchor.constraint(equalTo: margin.topAnchor, constant: 4),
            box.bottomAnchor.constraint(equalTo: margin.bottomAnchor, constant: -4),
        ])
        return margin
    }

    /// A row of controls above a window's view.
    static func bar(_ views: [NSView]) -> NSView {
        let row = NSStackView(views: views)
        row.orientation = .horizontal
        row.spacing = 8
        row.edgeInsets = NSEdgeInsets(top: 6, left: 6, bottom: 2, right: 6)
        return row
    }

    /// A source list for a view: the CPUs or memory spaces it can show.
    static func sourceList(_ view: DebugView, changed: @escaping () -> Void = {}) -> NSPopUpButton {
        let list = NSPopUpButton(frame: .zero, pullsDown: false)
        let sources = Debugger.sources(view)
        list.addItems(withTitles: sources.names)
        if sources.current >= 0 {
            list.selectItem(at: sources.current)
        }
        let target = MenuAction { [weak list, weak view] in
            guard let list, let view, let handle = view.handle, list.indexOfSelectedItem >= 0 else { return }
            _ = pinesy_debug_view_set_source(handle, Int32(list.indexOfSelectedItem))
            changed()
            view.refresh()
        }
        list.target = target
        list.action = #selector(MenuAction.run(_:))
        objc_setAssociatedObject(list, &sourceListTarget, target, .OBJC_ASSOCIATION_RETAIN)
        list.widthAnchor.constraint(greaterThanOrEqualToConstant: 220).isActive = true
        return list
    }

    /// Chooses a source in a source list, as the user would.
    static func chooseSource(_ list: NSPopUpButton, _ index: Int?) {
        guard let index, index >= 0, index < list.numberOfItems else { return }
        list.selectItem(at: index)
        if let action = list.action {
            NSApp.sendAction(action, to: list.target, from: list)
        }
    }

    /// The address box of a memory or disassembly view: Return sets the
    /// view's expression and keeps it in the history; Escape gives back the
    /// expression the view has.
    static func expressionBox(_ view: DebugView, start: String) -> HistoryField {
        let box = HistoryField(placeholder: "Address")
        box.entered = { [weak box, weak view] _ in
            guard let box, let view else { return }
            submitExpression(view, box)
        }
        box.escaped = { [weak box, weak view] in
            guard let box, let view else { return }
            box.text = Debugger.expression(view)
            box.selectAll()
        }
        box.text = start
        if let handle = view.handle {
            pinesy_debug_view_set_expression(handle, start)
        }
        box.field.widthAnchor.constraint(greaterThanOrEqualToConstant: 200).isActive = true
        return box
    }

    static func submitExpression(_ view: DebugView, _ box: HistoryField) {
        let expression = box.text
        if let handle = view.handle {
            pinesy_debug_view_set_expression(handle, expression)
            view.refresh()
        }
        box.selectAll()
        if !expression.isEmpty {
            box.history.add(expression)
        }
    }

    /// The expression the layout has, as if typed and entered. MAME's
    /// configuration files put an element's text on a line of its own.
    static func restoreExpression(_ element: XMLElement, _ view: DebugView, _ box: HistoryField) {
        guard let expression = element.elements(forName: "expression").first?.stringValue else { return }
        box.text = expression.trimmingCharacters(in: .whitespacesAndNewlines)
        submitExpression(view, box)
    }

    static func saveExpression(_ element: XMLElement, _ view: DebugView) {
        element.addChild(XMLElement(name: "expression", stringValue: Debugger.expression(view)))
    }
}

nonisolated(unsafe) private var sourceListTarget: UInt8 = 0

// MARK: - The console

/// The console: registers, the disassembly at the PC, the console's output
/// and the command line.
final class ConsoleWindow: DebuggerWindow, NSSplitViewDelegate {
    override class var layoutType: Int { 1 }
    override var selectionView: DebugView? { disassembly }

    private var state: DebugView!
    private var disassembly: DebugView!
    private var console: DebugView!
    private let command = HistoryField(placeholder: "Command (help for the list)")
    private var rightColumn: Choice!
    private var breakpoints: BreakpointItems!
    private var images: [NSMenuItem] = []
    private var unmount: [NSMenuItem] = []

    // the processor dock at the left, at full height, the dasm dock above
    // the console
    private let outer = NSSplitView()
    private let inner = NSSplitView()
    private let processor = Dock(name: "processor", vertical: false, size: 240)
    private let dasm = Dock(name: "dasm", vertical: true, size: nil)
    private var docks: [Dock] { [processor, dasm] }
    private var applying = false
    /// The split views have their first layout, and the docks their sizes:
    /// a size the user drags is kept from then on.
    private var ready = false
    private var closingDocks = false
    private static let minimumSize: CGFloat = 50

    /// A console dock: a title bar over its view, in the console or
    /// floating in a window of its own, as a QDockWidget in the Qt
    /// debugger. Its size is the processor dock's width or the dasm dock's
    /// height, in points, kept while it is hidden or floating; the dasm
    /// dock takes three fifths of the height until it has one. The floating
    /// window's size is its content's, and its place its top-left corner.
    @MainActor
    private final class Dock {
        let name: String
        let vertical: Bool
        var size: CGFloat?
        var frame: NSView!
        var item: NSMenuItem!
        var float: DebuggerNSWindow?
        var floatSize: NSSize?
        var floatTopLeft: NSPoint?

        init(name: String, vertical: Bool, size: CGFloat?) {
            self.name = name
            self.vertical = vertical
            self.size = size
        }

        var shown: Bool { item.state == .on }
        var docked: Bool { shown && float == nil }
    }

    init(layout: XMLElement?) {
        super.init(title: "Debug", width: 1000, height: 600, layout: layout)
        state = view(PINESY_DEBUG_STATE)
        disassembly = view(PINESY_DEBUG_DISASSEMBLY)
        console = view(PINESY_DEBUG_CONSOLE)
        if let handle = disassembly.handle {
            pinesy_debug_view_set_expression(handle, "curpc")
        }

        breakpoints = BreakpointItems(toggle: { [unowned self] in toggleBreakpoint() },
                                      enable: { [unowned self] in enableBreakpoint() },
                                      runToCursor: { [unowned self] in runToCursor() })
        rightColumn = Choice(1) { [unowned self] column in
            guard let handle = disassembly.handle else { return }
            pinesy_debug_view_set_disassembly(handle, Int32(column))
            disassembly.refresh()
        }
        let options = barMenu("Options", breakpoints.items + [.separator()] + BreakpointItems.rightColumn(rightColumn))

        command.entered = { [unowned self] clear in execute(clear: clear) }
        command.escaped = { [unowned self] in command.text = "" }

        processor.frame = dockFrame(processor, Self.framed(state))
        dasm.frame = dockFrame(dasm, Self.framed(disassembly))
        processor.item = toggleItem("processor", on: true) { [unowned self] _ in apply(processor) }
        dasm.item = toggleItem("dasm", on: true) { [unowned self] _ in apply(dasm) }
        let dockMenu = barMenu("Docks", [processor.item, dasm.item])

        let consoleBox = NSStackView(views: [Self.framed(console), command.field])
        consoleBox.orientation = .vertical
        consoleBox.spacing = 2
        consoleBox.edgeInsets = NSEdgeInsets(top: 0, left: 0, bottom: 4, right: 4)
        command.field.setContentHuggingPriority(.required, for: .vertical)

        inner.isVertical = false
        inner.dividerStyle = .thin
        inner.delegate = self
        inner.addArrangedSubview(dasm.frame)
        inner.addArrangedSubview(consoleBox)
        inner.setHoldingPriority(NSLayoutConstraint.Priority(260), forSubviewAt: 0)
        inner.setHoldingPriority(NSLayoutConstraint.Priority(250), forSubviewAt: 1)
        outer.isVertical = true
        outer.dividerStyle = .thin
        outer.delegate = self
        outer.addArrangedSubview(processor.frame)
        outer.addArrangedSubview(inner)
        outer.setHoldingPriority(NSLayoutConstraint.Priority(260), forSubviewAt: 0)
        outer.setHoldingPriority(NSLayoutConstraint.Priority(250), forSubviewAt: 1)
        outer.setAccessibilityIdentifier("docks")

        disassembly.updated = { [unowned self] in updateBreakpointItems() }
        var menus = [options]
        if let imagesMenu = imagesMenu() {
            menus.append(imagesMenu)
        }
        menus.append(dockMenu)
        build(outer, menus: menus)
        window.makeFirstResponder(command.field)
        // after the split views' first layout, which shares the room out
        Task { @MainActor [weak self] in
            guard let self else { return }
            for dock in self.docks {
                self.apply(dock)
            }
            self.ready = true
        }
    }

    override func closeWindow() {
        _ = pinesy_request_exit()
    }

    /// The close button runs the machine and hides the debugger, which
    /// comes back at the next stop; Close Window ends the run. A floating
    /// dock's close button hides the dock.
    @objc func windowShouldClose(_ sender: NSWindow) -> Bool {
        if sender === window {
            if closing { return true }
            Debugger.runAndHide()
            return false
        }
        if closingDocks { return true }
        if let dock = docks.first(where: { $0.float === sender }) {
            dock.item.state = .off
            apply(dock)
        }
        return false
    }

    override func windowWillClose(_ notification: Notification) {
        super.windowWillClose(notification)
        guard (notification.object as? NSWindow) === window else { return }
        closingDocks = true
        for dock in docks {
            dock.float?.close()
        }
    }

    // MARK: - The docks

    private func split(_ dock: Dock) -> NSSplitView {
        dock.vertical ? inner : outer
    }

    /// The dock as it is: in the console at its size, floating in its
    /// window, which shows with the console, or hidden.
    private func apply(_ dock: Dock) {
        applying = true
        let split = split(dock)
        if dock.float == nil {
            dock.frame.isHidden = !dock.shown
            split.adjustSubviews()
            if dock.shown {
                split.layoutSubtreeIfNeeded()
                let room = dock.vertical ? split.bounds.height : split.bounds.width
                if dock.size == nil, room > 0 {
                    dock.size = (room * 0.6).rounded()
                }
                let size = dock.size ?? 0
                split.setPosition(min(size, max(Self.minimumSize, room - Self.minimumSize - split.dividerThickness)), ofDividerAt: 0)
            }
        } else if let float = dock.float {
            if dock.shown && window.isVisible {
                float.orderFront(nil)
            } else {
                float.orderOut(nil)
            }
        }
        applying = false
    }

    func splitViewDidResizeSubviews(_ notification: Notification) {
        guard ready, !applying, let split = notification.object as? NSSplitView else { return }
        for dock in docks where split === self.split(dock) && dock.docked {
            let size = dock.vertical ? dock.frame.frame.height : dock.frame.frame.width
            if size > 0 {
                dock.size = size
            }
        }
    }

    func splitView(_ splitView: NSSplitView, constrainMinCoordinate proposedMinimumPosition: CGFloat, ofSubviewAt dividerIndex: Int) -> CGFloat {
        max(proposedMinimumPosition, Self.minimumSize)
    }

    func splitView(_ splitView: NSSplitView, constrainMaxCoordinate proposedMaximumPosition: CGFloat, ofSubviewAt dividerIndex: Int) -> CGFloat {
        let room = splitView.isVertical ? splitView.bounds.width : splitView.bounds.height
        return min(proposedMaximumPosition, room - Self.minimumSize - splitView.dividerThickness)
    }

    /// The dock's frame: a title bar with its name, a Float button and a
    /// Close button, over the view. A double click on the title bar floats
    /// the dock or docks it again, as on a QDockWidget's title bar.
    private func dockFrame(_ dock: Dock, _ view: NSView) -> NSView {
        let title = NSTextField(labelWithString: dock.name)
        title.font = .systemFont(ofSize: NSFont.smallSystemFontSize)
        func button(_ symbol: String, _ name: String, _ action: @escaping () -> Void) -> NSButton {
            let target = MenuAction(action)
            let button = NSButton(image: NSImage(systemSymbolName: symbol, accessibilityDescription: name) ?? NSImage(),
                                  target: target, action: #selector(MenuAction.run(_:)))
            button.isBordered = false
            button.toolTip = name
            button.setAccessibilityLabel(name)
            button.refusesFirstResponder = true
            objc_setAssociatedObject(button, &sourceListTarget, target, .OBJC_ASSOCIATION_RETAIN)
            return button
        }
        let float = button("macwindow.on.rectangle", "Float") { [unowned self] in setFloating(dock, dock.float == nil) }
        let close = button("xmark", "Close") { [unowned self] in
            dock.item.state = .off
            apply(dock)
        }
        let bar = DockBar(views: [title, NSView(), float, close])
        bar.doubleClicked = { [unowned self] in setFloating(dock, dock.float == nil) }
        bar.orientation = .horizontal
        bar.spacing = 4
        bar.edgeInsets = NSEdgeInsets(top: 2, left: 6, bottom: 0, right: 6)
        bar.views[1].setContentHuggingPriority(.defaultLow, for: .horizontal)
        bar.setAccessibilityLabel(dock.name)

        let frame = NSStackView(views: [bar, view])
        frame.orientation = .vertical
        frame.spacing = 0
        frame.distribution = .fill
        bar.setContentHuggingPriority(.required, for: .vertical)
        view.setContentHuggingPriority(.defaultLow, for: .vertical)
        for part in [bar, view] {
            part.widthAnchor.constraint(equalTo: frame.widthAnchor).isActive = true
        }
        return frame
    }

    /// Floats the dock in a window of its own, named as the dock, with the
    /// console's menus and keys; or docks it again at its docked size.
    /// Closing the floating window hides the dock.
    private func setFloating(_ dock: Dock, _ floating: Bool) {
        guard floating != (dock.float != nil) else { return }
        let split = split(dock)
        if floating {
            let size = dock.floatSize ?? NSSize(width: max(dock.frame.frame.width, 200), height: max(dock.frame.frame.height, 200))
            split.removeArrangedSubview(dock.frame)
            dock.frame.removeFromSuperview()
            let float = DebuggerNSWindow(contentRect: NSRect(origin: .zero, size: size),
                                         styleMask: [.titled, .closable, .resizable],
                                         backing: .buffered, defer: false)
            float.title = dock.name
            float.isReleasedWhenClosed = false
            float.tabbingMode = .disallowed
            float.owner = self
            float.delegate = self
            float.contentView = dock.frame
            dock.frame.isHidden = false
            // the saved place, or 100 points right of and below the console
            let consoleTop = Self.topLeft(window.frame)
            let top = dock.floatTopLeft ?? NSPoint(x: consoleTop.x + 100, y: consoleTop.y + 100)
            var frame = float.frameRect(forContentRect: NSRect(origin: .zero, size: size))
            frame.origin = Self.origin(topLeft: top, height: frame.height)
            float.setFrame(Self.inside(frame), display: false)
            dock.float = float
            split.adjustSubviews()
        } else if let float = dock.float {
            keepFloat(dock)
            dock.float = nil
            float.contentView = NSView()
            closingDocks = true
            float.close()
            closingDocks = false
            split.insertArrangedSubview(dock.frame, at: 0)
            split.setHoldingPriority(NSLayoutConstraint.Priority(260), forSubviewAt: 0)
            split.setHoldingPriority(NSLayoutConstraint.Priority(250), forSubviewAt: 1)
        }
        apply(dock)
    }

    /// The floating window's size and place, as they are now.
    private func keepFloat(_ dock: Dock) {
        guard let float = dock.float else { return }
        dock.floatSize = float.contentRect(forFrameRect: float.frame).size
        dock.floatTopLeft = Self.topLeft(float.frame)
    }

    /// The floating docks hide and show with the console, as a floating
    /// QDockWidget does with its main window.
    override func hide() {
        super.hide()
        for dock in docks { apply(dock) }
    }

    override func show() {
        super.show()
        for dock in docks { apply(dock) }
    }

    // MARK: - The layout

    /// The docks go in attributes of Pinesy's own, which the GTK debugger and
    /// the Windows app also use, as the Qt debugger keeps its docks in its
    /// own "qtwindowstate", each named "pinesy<dock>dock<what>", <dock>
    /// "processor" or "dasm":
    ///   (nothing)            1 shown, 0 hidden
    ///   size                 the docked size, in points
    ///   floating             1 floating in a window of its own, 0 docked
    ///   floatsize_x, _y      the floating window's content size, in points
    ///   floatposition_x, _y  the floating window's top-left corner, as the
    ///                        windows' position_x and position_y
    override func saveDetails(_ element: XMLElement) {
        element.setAttribute("rightbar", rightColumn.value)
        for dock in docks {
            keepFloat(dock)
            let name = "pinesy" + dock.name + "dock"
            element.setAttribute(name, dock.shown ? 1 : 0)
            if let size = dock.size {
                element.setAttribute(name + "size", Int(size.rounded()))
            }
            element.setAttribute(name + "floating", dock.float != nil ? 1 : 0)
            if let size = dock.floatSize {
                element.setAttribute(name + "floatsize_x", Int(size.width.rounded()))
                element.setAttribute(name + "floatsize_y", Int(size.height.rounded()))
            }
            if let top = dock.floatTopLeft {
                element.setAttribute(name + "floatposition_x", Int(top.x.rounded()))
                element.setAttribute(name + "floatposition_y", Int(top.y.rounded()))
            }
        }
    }

    override func saveHistory(_ element: XMLElement) {
        command.history.save(element)
    }

    override func restore(_ element: XMLElement) {
        if let column = element.int("rightbar"), BreakpointItems.isRightColumn(column) {
            rightColumn.choose(column)
        }
        window.layoutIfNeeded()
        for dock in docks {
            let name = "pinesy" + dock.name + "dock"
            if let shown = element.int(name) {
                dock.item.state = shown != 0 ? .on : .off
            }
            if let size = element.int(name + "size"), size > 0 {
                dock.size = CGFloat(size)
            }
            if let width = element.int(name + "floatsize_x"), let height = element.int(name + "floatsize_y"), width > 0, height > 0 {
                dock.floatSize = NSSize(width: width, height: height)
            }
            if let x = element.int(name + "floatposition_x"), let y = element.int(name + "floatposition_y") {
                dock.floatTopLeft = NSPoint(x: x, y: y)
            }
            if let floating = element.int(name + "floating") {
                setFloating(dock, floating != 0)
            }
            apply(dock)
        }
        command.history.restore(element)
    }

    override func stopped() {
        // the views follow the CPU the debugger shows
        if let handle = state.handle {
            _ = pinesy_debug_view_set_source_for_cpu(handle)
        }
        if let handle = disassembly.handle {
            _ = pinesy_debug_view_set_source_for_cpu(handle)
        }
        setTitle(Debugger.consoleTitle())
        super.stopped()
    }

    /// Return runs the command and clears the line; the keypad's Enter
    /// keeps it. An empty line steps, as in MAME's own debuggers.
    private func execute(clear: Bool) {
        let text = command.text
        if text.isEmpty {
            Debugger.command("step")
            command.history.reset()
            return
        }
        Debugger.command(text)
        command.history.add(text)
        if clear {
            command.text = ""
            command.history.edit()
        }
    }

    // MARK: - The breakpoint at the cursor, on the CPU the debugger shows

    private func cursor() -> pinesy_debug_cursor_t? {
        var cursor = pinesy_debug_cursor_t()
        guard let handle = disassembly.handle, pinesy_debug_view_cursor(handle, &cursor) != 0,
              cursor.visible != 0, cursor.visible_cpu != 0 else { return nil }
        return cursor
    }

    private func updateBreakpointItems() {
        let cursor = cursor()
        breakpoints.update(haveCursor: cursor != nil, cursor: cursor ?? pinesy_debug_cursor_t())
    }

    private func toggleBreakpoint() {
        guard let cursor = cursor() else { return }
        Debugger.command(cursor.breakpoint < 0 ? "bpset 0x\(String(cursor.address, radix: 16, uppercase: true))"
                                               : "bpclear 0x\(String(cursor.breakpoint, radix: 16, uppercase: true))")
    }

    private func enableBreakpoint() {
        guard let cursor = cursor(), cursor.breakpoint >= 0 else { return }
        Debugger.command("\(cursor.breakpoint_enabled != 0 ? "bpdisable" : "bpenable") 0x\(String(cursor.breakpoint, radix: 16, uppercase: true))")
    }

    private func runToCursor() {
        guard let cursor = cursor() else { return }
        Debugger.command("go 0x\(String(cursor.address, radix: 16, uppercase: true))")
    }

    // MARK: - The Images menu: a submenu for each media device

    private func imagesJSON() -> [[String: Any]] {
        Debugger.json { pinesy_debug_images($0, $1) } as? [[String: Any]] ?? []
    }

    private func imagesMenu() -> NSMenuItem? {
        let devices = imagesJSON()
        guard !devices.isEmpty else { return nil }
        var items: [NSMenuItem] = []
        for index in devices.indices {
            let sub = NSMenu(title: "")
            sub.autoenablesItems = false
            sub.addItem(menuItem("Mount...") { [unowned self] in mount(index) })
            let unmount = menuItem("Unmount") { [unowned self] in
                _ = pinesy_debug_image_unmount(Int32(index))
                updateImages()
                console.refresh()
            }
            sub.addItem(unmount)
            let item = NSMenuItem(title: "", action: nil, keyEquivalent: "")
            item.submenu = sub
            items.append(item)
            images.append(item)
            self.unmount.append(unmount)
        }
        let menu = barMenu("Images", items)
        updateImages()
        return menu
    }

    private func updateImages() {
        let devices = imagesJSON()
        for (index, item) in images.enumerated() where index < devices.count {
            let file = devices[index]["file"] as? String
            item.title = "\(devices[index]["name"] as? String ?? "") : \(file ?? "[empty slot]")"
            unmount[index].isEnabled = file != nil
        }
    }

    /// The dialog opens in the current directory. A dismissed dialog mounts
    /// no file, and the console says so, as in MAME's own debuggers.
    private func mount(_ index: Int) {
        let panel = NSOpenPanel()
        panel.title = "Select an image file"
        panel.canChooseFiles = true
        panel.canChooseDirectories = false
        panel.directoryURL = URL(fileURLWithPath: FileManager.default.currentDirectoryPath, isDirectory: true)
        panel.beginSheetModal(for: window) { [weak self] response in
            MainActor.assumeIsolated {
                guard let self, !self.closing else { return }
                let path = response == .OK ? panel.url?.path ?? "" : ""
                _ = pinesy_debug_image_mount(Int32(index), path)
                self.updateImages()
                self.console.refresh()
            }
        }
    }
}

/// A dock's title bar: a double click on it floats or docks the dock.
private final class DockBar: NSStackView {
    var doubleClicked: () -> Void = {}

    override func mouseDown(with event: NSEvent) {
        if event.clickCount == 2 {
            doubleClicked()
        } else {
            super.mouseDown(with: event)
        }
    }
}
