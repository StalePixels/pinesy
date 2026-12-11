// MAME's debugger in AppKit windows: the debugger "windows", which the
// engine hands its stops to (pinesy_set_debugger_host()). The windows,
// their titles, menus, options and keys follow MAME's Qt debugger
// (src/osd/modules/debugger/qt), with the Command key where Qt has Ctrl,
// as Qt has it on macOS. The console window has the registers, the
// disassembly at the program counter, the console's output and a command
// line. Every window has the Debug menu, which opens memory, disassembly,
// log, points and devices windows, as many as are wanted, and every
// window closes with the machine. A window's menus are in the menu bar
// while it is the key window.
//
// The windows' layout goes in MAME's debugger configuration, the
// <debugger> element of the machine's .cfg file, as MAME's own debuggers
// keep theirs: a <window> element for each window, with MAME's names
// (src/osd/modules/debugger/xmlconfig.cpp). MAME saves it as the machine
// exits, and the next run with the debugger opens the same windows, at
// the same places and sizes, showing the same things.

import AppKit
import CPinesy

@MainActor
enum Debugger {
    private static var console: ConsoleWindow?
    private(set) static var windows: [DebuggerWindow] = []
    private static var lastUpdate: TimeInterval = 0
    /// The saved layout, until the first stop opens its windows.
    private static var layout: XMLElement?
    /// The text of the last layout given to the engine.
    nonisolated(unsafe) private static var savedText: UnsafeMutablePointer<CChar>?
    /// The menus in the menu bar, of the debugger window that is key.
    private static var installedMenus: [NSMenuItem] = []

    /// The debugger's host, for every run that follows.
    static func install() {
        var host = pinesy_debugger_host()
        host.stop = stopCallback
        host.pump = pumpCallback
        host.update = updateCallback
        host.end = endCallback
        host.save_layout = saveLayoutCallback
        host.restore_layout = restoreLayoutCallback
        pinesy_set_debugger_host(&host)
        NotificationCenter.default.addObserver(forName: NSWindow.didBecomeKeyNotification, object: nil, queue: .main) { note in
            let key = (note.object as? NSWindow).map(ObjectIdentifier.init)
            MainActor.assumeIsolated {
                showMenus(of: NSApp.windows.first { ObjectIdentifier($0) == key })
            }
        }
    }

    static func add(_ window: DebuggerWindow) {
        windows.append(window)
    }

    static func remove(_ window: DebuggerWindow) {
        windows.removeAll { $0 === window }
        if console === window {
            console = nil
        }
        if let first = window.menus.first, installedMenus.contains(where: { $0 === first }) {
            removeMenus()
        }
    }

    // MARK: - The host's calls

    nonisolated private static let stopCallback: @convention(c) (UnsafeMutableRawPointer?, Int32) -> Void = { _, first in
        MainActor.assumeIsolated { stopped(first: first != 0) }
    }

    nonisolated private static let pumpCallback: pinesy_pump_fn = { _ in
        MainActor.assumeIsolated { pump() }
    }

    nonisolated private static let updateCallback: pinesy_pump_fn = { _ in
        MainActor.assumeIsolated { update() }
    }

    nonisolated private static let endCallback: pinesy_pump_fn = { _ in
        MainActor.assumeIsolated { end() }
    }

    nonisolated private static let saveLayoutCallback: @convention(c) (UnsafeMutableRawPointer?) -> UnsafePointer<CChar>? = { _ in
        let text = MainActor.assumeIsolated { saveLayout() }
        free(savedText)
        savedText = strdup(text)
        return UnsafePointer(savedText)
    }

    nonisolated private static let restoreLayoutCallback: @convention(c) (UnsafeMutableRawPointer?, UnsafePointer<CChar>?) -> Void = { _, xml in
        let text = xml.map { String(cString: $0) } ?? ""
        MainActor.assumeIsolated { restoreLayout(text) }
    }

    /// A CPU stopped: at the first stop the saved windows open, and the
    /// windows hidden by Run And Hide Debugger come back.
    private static func stopped(first: Bool) {
        if console == nil {
            let saved = layout?.elements(forName: "window") ?? []
            layout = nil
            let opened = ConsoleWindow(layout: saved.first { DebuggerWindow.layoutType(of: $0) == ConsoleWindow.layoutType })
            add(opened)
            console = opened
            for element in saved {
                let window: DebuggerWindow? = switch DebuggerWindow.layoutType(of: element) {
                case MemoryWindow.layoutType: MemoryWindow(layout: element)
                case DisassemblyWindow.layoutType: DisassemblyWindow(layout: element)
                case LogWindow.layoutType: LogWindow(layout: element)
                case PointsWindow.layoutType: PointsWindow(layout: element)
                case DevicesWindow.layoutType: DevicesWindow(layout: element)
                case DeviceWindow.layoutType: DeviceWindow(layout: element, tag: nil)
                default: nil
                }
                if let window {
                    add(window)
                }
            }
        }
        for window in windows {
            window.show()
            window.stopped()
        }
        if first, let console {
            NSApp.activate()
            console.window.makeKeyAndOrderFront(nil)
        }
    }

    /// The app's pending events, while a CPU is stopped; the engine then
    /// waits for more.
    private static func pump() {
        while let event = NSApp.nextEvent(matching: .any, until: .distantPast, inMode: .default, dequeue: true) {
            NSApp.sendEvent(event)
        }
        NSApp.updateWindows()
        showMenus(of: NSApp.keyWindow)
    }

    /// While the machine runs: the windows' views, about 20 times a second.
    private static func update() {
        let now = ProcessInfo.processInfo.systemUptime
        guard now - lastUpdate >= 0.05 else { return }
        lastUpdate = now
        refreshAll()
        pump()
    }

    private static func end() {
        for window in windows {
            window.closeWithMachine()
        }
        windows.removeAll()
        console = nil
        layout = nil
        removeMenus()
    }

    /// The saved layout, as MAME's configuration holds it: the windows open
    /// at the first stop. A layout that cannot be read opens the console
    /// alone.
    private static func restoreLayout(_ text: String) {
        layout = nil
        guard !text.isEmpty, let document = try? XMLDocument(xmlString: text) else { return }
        layout = document.rootElement()
    }

    /// The open windows' layout, the console first, for MAME to save.
    private static func saveLayout() -> String {
        let root = XMLElement(name: "debugger")
        for window in windows where window is ConsoleWindow {
            root.addChild(window.save())
        }
        for window in windows where !(window is ConsoleWindow) {
            root.addChild(window.save())
        }
        return root.xmlString
    }

    // MARK: - Menus in the menu bar

    /// The key window's debugger menus go in the menu bar after the app's
    /// menu; another key window takes them out, and no key window leaves
    /// them as they are. A sheet, such as the Images menu's open panel,
    /// keeps its window's menus. SwiftUI builds the app's menu bar again
    /// when it likes, without them, so each pump of the app's events puts
    /// them back.
    private static func showMenus(of window: NSWindow?) {
        guard let window else { return }
        let owner = ((window.sheetParent ?? window) as? DebuggerNSWindow)?.owner
        if let owner, let mainMenu = NSApp.mainMenu, installedMenus.first === owner.menus.first,
           owner.menus.allSatisfy({ $0.menu === mainMenu }) {
            return
        }
        removeMenus()
        guard let owner else { return }
        // the command line's app has no menu bar of its own: an app's menu,
        // with Quit, which ends the run and so the app, then the debugger's
        if NSApp.mainMenu == nil {
            let mainMenu = NSMenu(title: "")
            let app = NSMenuItem(title: "", action: nil, keyEquivalent: "")
            app.submenu = NSMenu(title: "")
            mainMenu.addItem(app)
            NSApp.mainMenu = mainMenu
        }
        guard let mainMenu = NSApp.mainMenu else { return }
        if let appMenu = mainMenu.items.first?.submenu,
           !appMenu.items.contains(where: { $0.keyEquivalent == "q" && $0.keyEquivalentModifierMask == .command }) {
            appMenu.addItem(menuItem("Quit Pinesy", key: "q") { _ = pinesy_request_exit() })
        }
        for (offset, item) in owner.menus.enumerated() {
            item.menu?.removeItem(item)
            mainMenu.insertItem(item, at: min(1 + offset, mainMenu.numberOfItems))
        }
        installedMenus = owner.menus
    }

    private static func removeMenus() {
        for item in installedMenus {
            item.menu?.removeItem(item)
        }
        installedMenus = []
    }

    // MARK: - Calls the windows share

    static func refreshAll() {
        for window in windows {
            window.refresh()
        }
    }

    /// A console command, then every view brought up to date.
    static func command(_ command: String) {
        _ = pinesy_debug_command(command)
        refreshAll()
    }

    /// Run And Hide Debugger: the windows come back at the next stop.
    static func runAndHide() {
        command("go")
        for window in windows {
            window.hide()
        }
    }

    static func cpuName() -> String {
        text { pinesy_debug_cpu_name($0, $1) }
    }

    /// The console's title, as MAME's Qt debugger gives it: the system's
    /// short name, then the name and tag of the CPU the debugger shows.
    static func consoleTitle() -> String {
        let tag = cpuName()
        let system = json { pinesy_debug_device(":", $0, $1) } as? [String: Any]
        let cpu = json { pinesy_debug_device(tag, $0, $1) } as? [String: Any]
        return "Debug: \(system?["shortname"] as? String ?? "") - \(cpu?["name"] as? String ?? "") '\(tag)'"
    }

    static func expression(_ view: DebugView) -> String {
        guard let handle = view.handle else { return "" }
        return text { pinesy_debug_view_expression(handle, $0, $1) }
    }

    /// The view's sources (the CPUs of a disassembly, the memory spaces of a
    /// memory view) and the one shown.
    static func sources(_ view: DebugView) -> (names: [String], current: Int) {
        guard let handle = view.handle else { return ([], -1) }
        var current: Int32 = -1
        let names = json { current = pinesy_debug_view_sources(handle, $0, $1) } as? [String] ?? []
        return (names, Int(current))
    }

    /// The text a call gives through a pinesy_text_fn.
    static func text(_ call: (pinesy_text_fn, UnsafeMutableRawPointer) -> Void) -> String {
        let box = TextBox()
        withExtendedLifetime(box) {
            call(receiveText, Unmanaged.passUnretained(box).toOpaque())
        }
        return box.text
    }

    static func json(_ call: (pinesy_text_fn, UnsafeMutableRawPointer) -> Void) -> Any? {
        let text = text(call)
        guard !text.isEmpty else { return nil }
        return try? JSONSerialization.jsonObject(with: Data(text.utf8))
    }

    nonisolated private static let receiveText: pinesy_text_fn = { context, text in
        guard let context, let text else { return }
        Unmanaged<TextBox>.fromOpaque(context).takeUnretainedValue().text = String(cString: text)
    }
}

private final class TextBox: @unchecked Sendable {
    var text = ""
}

// MARK: - The command history

/// The commands or expressions typed before, newest first, as MAME's Qt
/// debugger keeps them: at most 100, and never the newest twice in a row.
/// Up and Down go through them, and Down past the newest gives back what
/// was typed before Up.
@MainActor
final class CommandHistory {
    private static let capacity = 100
    private var history: [String] = []   // the newest first
    private var current: String?
    private var position = -1

    func add(_ entry: String) {
        if history.first != entry {
            while history.count >= Self.capacity {
                history.removeLast()
            }
            history.insert(entry, at: 0)
        }
        position = 0
    }

    func previous(_ typed: String) -> String? {
        guard position + 1 < history.count else { return nil }
        if position < 0 {
            current = typed
        }
        position += 1
        return history[position]
    }

    func next() -> String? {
        if position > 0 {
            position -= 1
            return history[position]
        }
        if position == 0, let current, history[0] != current {
            position -= 1
            return current
        }
        return nil
    }

    /// The text was edited: Up starts again from the newest.
    func edit() {
        if position == 0 {
            position -= 1
        }
    }

    func reset() {
        position = -1
        current = nil
    }

    /// In the layout, oldest first. MAME's configuration files put each item
    /// on a line of its own, indented.
    func save(_ element: XMLElement) {
        let node = XMLElement(name: "history")
        for entry in history.reversed() {
            node.addChild(XMLElement(name: "item", stringValue: entry))
        }
        element.addChild(node)
    }

    func restore(_ element: XMLElement) {
        reset()
        history.removeAll()
        let items = element.elements(forName: "history").first?.elements(forName: "item") ?? []
        for item in items {
            let entry = (item.stringValue ?? "").trimmingCharacters(in: .whitespacesAndNewlines)
            guard !entry.isEmpty else { continue }
            while history.count >= Self.capacity {
                history.removeLast()
            }
            history.insert(entry, at: 0)
        }
    }
}

/// A one-line text field with a history: Return gives its text, Up and Down
/// go through the history, Escape does what the window says.
@MainActor
final class HistoryField: NSObject, NSTextFieldDelegate {
    let field: NSTextField
    let history = CommandHistory()
    private var setting = false

    /// Return, with true for the main keyboard's Return, false for the
    /// keypad's Enter.
    var entered: (Bool) -> Void = { _ in }
    var escaped: () -> Void = {}

    init(placeholder: String) {
        field = NSTextField(string: "")
        field.placeholderString = placeholder
        field.font = .systemFont(ofSize: NSFont.systemFontSize)
        super.init()
        field.delegate = self
        field.setAccessibilityLabel(placeholder)
    }

    /// The text, also while the field is being edited: the field editor
    /// holds the text then.
    var text: String {
        get { field.currentEditor()?.string ?? field.stringValue }
        set {
            setting = true
            field.stringValue = newValue
            if let editor = field.currentEditor() {
                editor.string = newValue
            }
            setting = false
        }
    }

    func selectAll() {
        field.currentEditor()?.selectAll(nil)
    }

    private func recall(_ entry: String?) {
        guard let entry else { return }
        text = entry
        if let editor = field.currentEditor() {
            editor.selectedRange = NSRange(location: (entry as NSString).length, length: 0)
        }
    }

    func controlTextDidChange(_ obj: Notification) {
        if !setting {
            history.edit()
        }
    }

    func control(_ control: NSControl, textView: NSTextView, doCommandBy selector: Selector) -> Bool {
        switch selector {
        case #selector(NSResponder.insertNewline(_:)):
            // the keypad's Enter has key code 76
            let keypad = NSApp.currentEvent?.keyCode == 76
            entered(!keypad)
        case #selector(NSResponder.cancelOperation(_:)):
            escaped()
            history.reset()
        case #selector(NSResponder.moveUp(_:)):
            recall(history.previous(text))
        case #selector(NSResponder.moveDown(_:)):
            recall(history.next())
        default:
            return false
        }
        return true
    }
}

// MARK: - Menus

/// A menu item's action, which the item keeps.
@MainActor
final class MenuAction: NSObject {
    private let action: () -> Void

    init(_ action: @escaping () -> Void) {
        self.action = action
    }

    @objc func run(_ sender: Any?) {
        action()
    }
}

/// The keys of MAME's Qt debugger, as macOS has them: Qt's Ctrl is the
/// Command key, as Qt makes it on macOS.
enum Key {
    static func function(_ number: Int) -> String {
        String(Character(UnicodeScalar(UInt32(NSF1FunctionKey + number - 1))!))
    }
}

@MainActor
func menuItem(_ title: String, key: String = "", modifiers: NSEvent.ModifierFlags = [.command],
              action: @escaping () -> Void) -> NSMenuItem {
    let target = MenuAction(action)
    let item = NSMenuItem(title: title, action: #selector(MenuAction.run(_:)), keyEquivalent: key)
    item.keyEquivalentModifierMask = key.isEmpty ? [] : modifiers
    item.target = target
    item.representedObject = target
    return item
}

/// A menu item that is on or off.
@MainActor
func toggleItem(_ title: String, on: Bool, key: String = "", modifiers: NSEvent.ModifierFlags = [.command],
                changed: @escaping (Bool) -> Void) -> NSMenuItem {
    var item: NSMenuItem?
    let made = menuItem(title, key: key, modifiers: modifiers) {
        guard let item else { return }
        let state = item.state != .on
        item.state = state ? .on : .off
        changed(state)
    }
    made.state = on ? .on : .off
    item = made
    return made
}

/// A menu bar menu with its items.
@MainActor
func barMenu(_ title: String, _ items: [NSMenuItem]) -> NSMenuItem {
    let menu = NSMenu(title: title)
    for item in items {
        menu.addItem(item)
    }
    let top = NSMenuItem(title: title, action: nil, keyEquivalent: "")
    top.submenu = menu
    return top
}

/// A radio group of menu items: one value of several, as a menu shows it.
@MainActor
final class Choice {
    private var items: [(value: Int, item: NSMenuItem)] = []
    private let changed: (Int) -> Void
    private(set) var value: Int

    init(_ initial: Int, changed: @escaping (Int) -> Void) {
        value = initial
        self.changed = changed
    }

    func item(_ title: String, _ value: Int, key: String = "", modifiers: NSEvent.ModifierFlags = [.command]) -> NSMenuItem {
        let item = menuItem(title, key: key, modifiers: modifiers) { [unowned self] in choose(value) }
        item.state = value == self.value ? .on : .off
        items.append((value, item))
        return item
    }

    /// As a click on the item: the window acts on the new value.
    func choose(_ value: Int) {
        show(value)
        changed(value)
    }

    /// The value checked, and nothing more.
    func show(_ value: Int) {
        self.value = value
        for (v, item) in items {
            item.state = v == value ? .on : .off
        }
    }
}

// MARK: - The breakpoint items

/// The Options menu's breakpoint items, for a disassembly view: their text
/// and whether they can be used follow the line at the cursor.
@MainActor
final class BreakpointItems {
    let toggle: NSMenuItem
    let enable: NSMenuItem
    let runToCursor: NSMenuItem

    init(toggle: @escaping () -> Void, enable: @escaping () -> Void, runToCursor: @escaping () -> Void) {
        self.toggle = menuItem("Toggle Breakpoint at Cursor", key: Key.function(9), modifiers: [], action: toggle)
        self.enable = menuItem("Disable Breakpoint at Cursor", key: Key.function(9), modifiers: [.shift], action: enable)
        self.runToCursor = menuItem("Run to Cursor", key: Key.function(4), modifiers: [], action: runToCursor)
    }

    /// haveCursor: the cursor is on a line the items act on.
    func update(haveCursor: Bool, cursor: pinesy_debug_cursor_t) {
        let haveBreakpoint = haveCursor && cursor.breakpoint >= 0
        toggle.title = haveBreakpoint ? "Clear Breakpoint at Cursor" : haveCursor ? "Set Breakpoint at Cursor" : "Toggle Breakpoint at Cursor"
        enable.title = !haveBreakpoint || cursor.breakpoint_enabled != 0 ? "Disable Breakpoint at Cursor" : "Enable Breakpoint at Cursor"
        toggle.isEnabled = haveCursor
        enable.isEnabled = haveBreakpoint
        runToCursor.isEnabled = haveCursor
    }

    var items: [NSMenuItem] { [toggle, enable, runToCursor] }

    /// The right column of a disassembly (MAME's disasm_right_column), as
    /// MAME's debuggers offer it.
    static func rightColumn(_ column: Choice) -> [NSMenuItem] {
        [
            column.item("Raw Opcodes", 1, key: "r"),
            column.item("Encrypted Opcodes", 2, key: "e"),
            column.item("Comments", 3, key: "n"),
        ]
    }

    static func isRightColumn(_ column: Int?) -> Bool {
        if let column { return (1...3).contains(column) }
        return false
    }
}
