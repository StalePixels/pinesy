// The Error Viewer: a window with everything the app writes to stderr,
// from its start (pinesy_stderr_capture in pinesy.h). MAME's messages,
// the nextpi card's and its Pi's (QEMU's) all go there. The window is
// read-only; its text can be selected and copied. It shows new text as
// it comes, and scrolls to the end.

import AppKit
import CPinesy

@MainActor
final class ErrorViewer: NSObject, NSWindowDelegate {
    static let shared = ErrorViewer()

    private var window: NSWindow?
    private var textView: NSTextView?
    /// The engine's total at the end of the text the window shows.
    private var shown: UInt64 = 0

    private let attributes: [NSAttributedString.Key: Any] = [
        .font: NSFont.monospacedSystemFont(ofSize: NSFont.smallSystemFontSize, weight: .regular),
        .foregroundColor: NSColor.textColor,
    ]

    /// Starts keeping stderr, at the start of the app. A headless run
    /// does not call it, and keeps stderr as it is.
    static func start() {
        guard pinesy_stderr_capture() != 0 else { return }
        pinesy_stderr_listen(listener, nil)
    }

    /// Opens the window, or brings it to the front.
    func show() {
        if window == nil {
            makeWindow()
            reload()
        }
        window?.makeKeyAndOrderFront(nil)
    }

    // The engine calls on its capture thread.
    nonisolated private static let listener: pinesy_stderr_fn = { _, text, length, total in
        guard let text, length > 0 else { return }
        let piece = Data(bytes: text, count: Int(length))
        DispatchQueue.main.async {
            MainActor.assumeIsolated { ErrorViewer.shared.add(piece, total: total) }
        }
    }

    nonisolated private static let textCallback: pinesy_text_fn = { context, text in
        guard let context, let text else { return }
        context.assumingMemoryBound(to: String.self).pointee = String(cString: text)
    }

    private func makeWindow() {
        let scroll = NSTextView.scrollableTextView()
        let textView = scroll.documentView as! NSTextView
        textView.isEditable = false
        textView.isSelectable = true
        textView.isRichText = false
        textView.usesFindBar = true
        textView.isIncrementalSearchingEnabled = true
        textView.textContainerInset = NSSize(width: 4, height: 4)

        let window = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 720, height: 420),
                              styleMask: [.titled, .closable, .miniaturizable, .resizable],
                              backing: .buffered, defer: false)
        window.title = "Error Viewer"
        window.contentView = scroll
        window.isReleasedWhenClosed = false
        window.delegate = self
        window.center()
        window.setFrameAutosaveName("ErrorViewer")
        self.window = window
        self.textView = textView
    }

    /// Shows the engine's kept text, in place of what the window has.
    private func reload() {
        guard let textView else { return }
        var text = ""
        shown = withUnsafeMutablePointer(to: &text) { pinesy_stderr_text(Self.textCallback, $0) }
        textView.textStorage?.setAttributedString(NSAttributedString(string: text, attributes: attributes))
        textView.scrollToEndOfDocument(nil)
    }

    /// New text from the listener. A piece the window's text already
    /// has, from a reload after the piece came, is left out. When the
    /// window's text grows past the engine's limit, it reloads, so it
    /// keeps no more than the engine does.
    private func add(_ piece: Data, total: UInt64) {
        guard let textView, let storage = textView.textStorage, total > shown else { return }
        let count = Int(min(UInt64(piece.count), total - shown))
        shown = total
        storage.append(NSAttributedString(string: String(decoding: piece.suffix(count), as: UTF8.self),
                                          attributes: attributes))
        if storage.length > Int(PINESY_STDERR_LIMIT) {
            reload()
        } else {
            textView.scrollToEndOfDocument(nil)
        }
    }

    // A closed window frees its text; the engine still keeps it.
    func windowWillClose(_ notification: Notification) {
        window?.delegate = nil
        window = nil
        textView = nil
    }
}
