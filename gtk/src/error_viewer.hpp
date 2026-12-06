// The Error Viewer: a window with everything the app writes to stderr,
// from its start (pinesy_stderr_capture in pinesy.h). MAME's messages,
// the nextpi card's and its Pi's (QEMU's) all go there. The window is
// read-only; its text can be selected and copied. It shows new text as
// it comes, and scrolls to the end.

#ifndef PINESY_GTK_ERROR_VIEWER_HPP
#define PINESY_GTK_ERROR_VIEWER_HPP

#include <gtkmm/application.h>

namespace pinesy::gtk::error_viewer {

// Starts keeping stderr, at the start of the app. A headless run does
// not call it, and keeps stderr as it is.
void start();

// Opens the window, or brings it to the front.
void show(Gtk::Application &app);

} // namespace pinesy::gtk::error_viewer

#endif
