// Command-line mode: MAME runs with the given command line, as `mame`
// would, through the core's headless mode (pinesy_core_headless()),
// which puts the app's own paths first, so the caller's options
// override them. A run that starts a machine without -video none gets a
// machine window, and closing it stops the machine. Any other run, such
// as -video none or a MAME command like -listxml, has no machine window.

import AppKit

enum Headless {
    @MainActor
    static func run(_ arguments: [String]) -> Int32 {
        // MAME pumps AppKit events while it runs, so NSApp must exist.
        let app = NSApplication.shared

        if !Core.headlessWindow(arguments) {
            // The prohibited policy keeps the process out of the Dock and
            // stops it taking focus. A process with that policy cannot show
            // windows, so a run with MAME's debugger windows is a regular app.
            let hidden = !Core.opensDebuggerWindows(arguments)
            app.setActivationPolicy(hidden ? .prohibited : .regular)
            app.finishLaunching()
            if hidden { LaunchForwarder.install() }
            return Core.headless(arguments, host: nil)
        }

        app.setActivationPolicy(.regular)
        app.finishLaunching()
        let view = MachineView(frame: NSRect(x: 0, y: 0, width: 640, height: 480))
        let window = NSWindow(contentRect: view.frame,
                              styleMask: [.titled, .closable, .miniaturizable, .resizable],
                              backing: .buffered, defer: false)
        window.title = arguments.first { !$0.hasPrefix("-") } ?? "Pinesy"
        window.contentView = view
        let continueButton = ContinueAccessory()
        window.addTitlebarAccessoryViewController(continueButton)
        continueButton.isHidden = true
        window.isReleasedWhenClosed = false
        let closer = WindowCloser()
        window.delegate = closer
        window.center()
        window.makeKeyAndOrderFront(nil)
        window.makeFirstResponder(view)
        app.activate()

        let host = RunHost()
        host.onAspect = { ratio in
            if let ratio {
                window.contentAspectRatio = ratio
            } else {
                window.resizeIncrements = NSSize(width: 1, height: 1)
            }
        }
        var sized = false
        host.onSize = { frame in
            MachineRunner.fit(window, frame: frame, windowSize: Core.windowFit)
            if !sized {
                sized = true
                window.center()
            }
        }
        host.onPointer = { hide, capture in
            view.setPointer(hide: hide, capture: capture)
        }
        host.onStopped = { stopped in
            continueButton.isHidden = !stopped
        }
        // the OSD prints MAME's output itself, as usual
        let code = MAME.withHost(view: view, receiver: host) { Core.headless(arguments, host: $0) }
        withExtendedLifetime(closer) {}
        return code
    }
}

/// Closing the machine window stops the machine.
private final class WindowCloser: NSObject, NSWindowDelegate {
    func windowShouldClose(_ sender: NSWindow) -> Bool {
        _ = MAME.requestExit()
        return false
    }
}

/// A hidden run is still a running Pinesy to Launch Services, so opening
/// Pinesy (Finder, the Dock, `open`) while it runs can send the launch to
/// it, and it cannot show a window. It passes each launch on: to a Pinesy
/// that is already open, or else to a new one, with the documents to open.
@MainActor
private final class LaunchForwarder: NSObject {
    private static let shared = LaunchForwarder()
    private var launching = false

    /// Only reopen and open-documents: a launch from a shell gets an
    /// open-application event from AppKit itself, and a running app gets
    /// reopen, not open-application, when it is opened again.
    static func install() {
        let events = NSAppleEventManager.shared()
        for id in [kAEReopenApplication, kAEOpenDocuments] {
            events.setEventHandler(shared, andSelector: #selector(handle(_:withReply:)),
                                   forEventClass: AEEventClass(kCoreEventClass), andEventID: AEEventID(id))
        }
    }

    @objc private func handle(_ event: NSAppleEventDescriptor, withReply reply: NSAppleEventDescriptor) {
        let documents = event.eventID == AEEventID(kAEOpenDocuments)
        if let open = openPinesy() {
            // The open Pinesy gets the event as if Launch Services had sent it.
            let id = documents ? kAEOpenDocuments : kAEReopenApplication
            let forward = NSAppleEventDescriptor(eventClass: AEEventClass(kCoreEventClass), eventID: AEEventID(id),
                                                 targetDescriptor: NSAppleEventDescriptor(processIdentifier: open.processIdentifier),
                                                 returnID: AEReturnID(kAutoGenerateReturnID),
                                                 transactionID: AETransactionID(kAnyTransactionID))
            if documents, let list = event.paramDescriptor(forKeyword: keyDirectObject) {
                forward.setParam(list, forKeyword: keyDirectObject)
            }
            _ = try? forward.sendEvent(options: [.noReply], timeout: 10)
            open.activate()
            return
        }
        // A launch in progress gets the open's documents later; a second
        // launch event would start a second Pinesy.
        if launching && !documents { return }
        var urls: [URL] = []
        if documents, let list = event.paramDescriptor(forKeyword: keyDirectObject)?.coerce(toDescriptorType: typeAEList),
           list.numberOfItems > 0 {
            for index in 1...list.numberOfItems {
                if let url = list.atIndex(index)?.fileURLValue { urls.append(url) }
            }
        }
        let configuration = NSWorkspace.OpenConfiguration()
        configuration.createsNewApplicationInstance = true
        let app = Bundle.main.bundleURL
        launching = true
        let done: @Sendable (NSRunningApplication?, Error?) -> Void = { _, _ in
            Task { @MainActor in LaunchForwarder.shared.launching = false }
        }
        if urls.isEmpty {
            NSWorkspace.shared.openApplication(at: app, configuration: configuration, completionHandler: done)
        } else {
            NSWorkspace.shared.open(urls, withApplicationAt: app, configuration: configuration, completionHandler: done)
        }
    }

    /// A Pinesy with a Dock icon, other than this process.
    private func openPinesy() -> NSRunningApplication? {
        guard let id = Bundle.main.bundleIdentifier else { return nil }
        let me = ProcessInfo.processInfo.processIdentifier
        return NSRunningApplication.runningApplications(withBundleIdentifier: id)
            .first { $0.processIdentifier != me && $0.activationPolicy == .regular && !$0.isTerminated }
    }
}
