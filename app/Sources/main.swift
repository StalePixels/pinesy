// Entry point. With arguments, Pinesy runs MAME headless with that
// command line and exits with MAME's exit code; the core takes
// Pinesy's own switches from before "--" (pinesy_core_headless()).
// Without arguments, it starts the app, which keeps its stderr for the
// Error Viewer.

import AppKit

let arguments = Array(CommandLine.arguments.dropFirst())

// MAME's debugger windows, for every run that asks for them
Debugger.install()

if arguments.isEmpty {
    ErrorViewer.start()
    RecentConfigurations.takeLaunchEvents()
    PinesyApp.main()
} else {
    exit(Headless.run(arguments))
}
