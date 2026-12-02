// The window a launch with no document to open, or a click on the Dock
// icon with no window, shows when there are recent configurations: the
// recent .pinesy files, Edit, Run, Run with Debugger, and a button to
// create a new machine. With no recent configuration that still exists,
// the launch opens a new configuration, which asks for the machine.
// The core decides which files show and what the launch opens
// (pinesy_core_recent_configurations(), pinesy_core_launch()); the list
// is AppKit's, the one File > Open Recent shows.

import AppKit
import SwiftUI

@MainActor
enum RecentConfigurations {
    private static var window: NSWindow?
    private static let handler = OpenApplicationHandler()

    /// The recent configurations to show, from AppKit's Open Recent
    /// list, newest first.
    static var entries: [Core.RecentEntry] {
        Core.recentConfigurations(NSDocumentController.shared.recentDocumentURLs.map { $0.path(percentEncoded: false) })
    }

    /// A launch with no document to open gets the Open Application Apple
    /// event, and a click on the Dock icon gets the Reopen Application
    /// event. With no window to show, AppKit's handlers for both open a
    /// new document. SwiftUI does not pass applicationShouldOpenUntitledFile(_:)
    /// on to the app's delegate, so Pinesy takes both events itself.
    /// AppKit installs its handlers before it posts
    /// willFinishLaunchingNotification.
    static func takeLaunchEvents() {
        _ = NotificationCenter.default.addObserver(forName: NSApplication.willFinishLaunchingNotification,
                                                   object: nil, queue: nil) { _ in
            MainActor.assumeIsolated {
                let events = NSAppleEventManager.shared()
                events.setEventHandler(handler,
                                       andSelector: #selector(OpenApplicationHandler.openApplication(_:reply:)),
                                       forEventClass: AEEventClass(kCoreEventClass),
                                       andEventID: AEEventID(kAEOpenApplication))
                events.setEventHandler(handler,
                                       andSelector: #selector(OpenApplicationHandler.reopenApplication(_:reply:)),
                                       forEventClass: AEEventClass(kCoreEventClass),
                                       andEventID: AEEventID(kAEReopenApplication))
            }
        }
    }

    final class OpenApplicationHandler: NSObject {
        @objc func openApplication(_ event: NSAppleEventDescriptor, reply: NSAppleEventDescriptor) {
            MainActor.assumeIsolated {
                RecentConfigurations.launch()
            }
        }

        @objc func reopenApplication(_ event: NSAppleEventDescriptor, reply: NSAppleEventDescriptor) {
            MainActor.assumeIsolated {
                RecentConfigurations.reopen()
            }
        }
    }

    /// A click on the Dock icon: with a visible window, nothing more
    /// than the activation the click already gave; with only minimised
    /// windows, the newest comes back; with no window, the same as a
    /// launch with no document to open.
    static func reopen() {
        let windows = NSApp.orderedWindows
        if windows.contains(where: \.isVisible) {
            return
        }
        if let minimised = windows.first(where: \.isMiniaturized) {
            minimised.deminiaturize(nil)
            return
        }
        launch()
    }

    /// A launch with no document to open: the recent configurations, or
    /// a new configuration when there is none.
    static func launch() {
        let entries = entries
        switch Core.launch(filesToOpen: false, recentCount: entries.count) {
        case .recent: show(entries)
        default: NSDocumentController.shared.newDocument(nil)
        }
    }

    static func show(_ entries: [Core.RecentEntry]) {
        let content = NSHostingController(rootView: RecentConfigurationsView(entries: entries))
        if let window {
            window.contentViewController = content
        } else {
            let window = NSWindow(contentViewController: content)
            window.title = "Recent Configurations"
            window.styleMask = [.titled, .closable]
            window.isReleasedWhenClosed = false
            window.setContentSize(content.view.fittingSize)
            window.center()
            self.window = window
        }
        window?.makeKeyAndOrderFront(nil)
    }

    /// Opens a recent configuration. With `.run` or `.debug`, its window
    /// runs it as soon as it is open, with the debugger for `.debug`. A
    /// configuration that cannot run stays open, so its window shows why.
    static func open(_ url: URL, start: RecentRun.Start = .edit) {
        window?.close()
        RecentRun.shared.ask(url, start)
        NSDocumentController.shared.openDocument(withContentsOf: url, display: true) { _, _, error in
            if let error {
                RecentRun.shared.ask(url, .edit)
                NSApp.presentError(error)
            }
        }
    }

    static func newMachine() {
        window?.close()
        NSDocumentController.shared.newDocument(nil)
    }
}

/// A run asked for from the recent configurations. The configuration's
/// window takes it when the window shows the file, and runs it.
@MainActor
final class RecentRun: ObservableObject {
    static let shared = RecentRun()

    enum Start {
        case edit, run, debug
    }

    struct Request: Equatable {
        let path: String
        let debug: Bool
    }

    @Published private(set) var request: Request?

    /// Asks for a run of the file at `url`; `.edit` asks for none.
    func ask(_ url: URL, _ start: Start) {
        request = start == .edit ? nil : Request(path: Self.path(url), debug: start == .debug)
    }

    /// Takes the request when it is for the file at `url`.
    func take(_ url: URL?) -> Request? {
        guard let url, let request, request.path == Self.path(url) else { return nil }
        self.request = nil
        return request
    }

    private static func path(_ url: URL) -> String {
        url.standardizedFileURL.resolvingSymlinksInPath().path(percentEncoded: false)
    }
}

private struct RecentConfigurationsView: View {
    let entries: [Core.RecentEntry]

    @State private var selection: URL?

    var body: some View {
        VStack(spacing: 0) {
            List(entries, id: \.self, selection: $selection) { entry in
                RecentRow(entry: entry)
                    .tag(URL(filePath: entry.path))
            }
            .contextMenu(forSelectionType: URL.self, menu: { _ in EmptyView() }) { urls in
                if let url = urls.first {
                    RecentConfigurations.open(url, start: .run)
                }
            }

            Divider()

            HStack {
                Button("Create a New Machine…") { RecentConfigurations.newMachine() }
                Spacer()
                Button("Edit") {
                    if let selection { RecentConfigurations.open(selection) }
                }
                .disabled(selection == nil)
                Button("Run with Debugger") {
                    if let selection { RecentConfigurations.open(selection, start: .debug) }
                }
                .disabled(selection == nil)
                Button("Run") {
                    if let selection { RecentConfigurations.open(selection, start: .run) }
                }
                .keyboardShortcut(.defaultAction)
                .disabled(selection == nil)
            }
            .padding()
        }
        .frame(width: 560, height: 400)
        .onAppear {
            selection = entries.first.map { URL(filePath: $0.path) }
        }
    }
}

private struct RecentRow: View {
    let entry: Core.RecentEntry

    var body: some View {
        HStack {
            Image(nsImage: NSWorkspace.shared.icon(forFile: entry.path))
                .resizable()
                .frame(width: 32, height: 32)
            VStack(alignment: .leading, spacing: 2) {
                Text(entry.name)
                Text(entry.folder)
                    .font(.caption)
                    .foregroundStyle(.secondary)
                    .lineLimit(1)
                    .truncationMode(.middle)
            }
        }
        .padding(.vertical, 2)
    }
}
