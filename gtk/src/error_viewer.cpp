#include "error_viewer.hpp"

#include "pinesy.h"

#include <adwaita.h>

#include <string>

namespace pinesy::gtk::error_viewer {

namespace {

// The open window; all null while it is closed.
struct Viewer
{
	GtkWindow *window = nullptr;
	GtkTextView *view = nullptr;
	GtkTextBuffer *buffer = nullptr;
	GtkTextMark *end = nullptr;
	// the engine's total at the end of the text the window shows
	unsigned long long shown = 0;
};

Viewer s_viewer;

// New text from the engine, on its way to the main thread.
struct Piece
{
	std::string text;
	unsigned long long total;
};

// GtkTextBuffer takes valid UTF-8 only.
void insert_end(const char *text, gssize length)
{
	gchar *valid = g_utf8_make_valid(text, length);
	GtkTextIter end;
	gtk_text_buffer_get_end_iter(s_viewer.buffer, &end);
	gtk_text_buffer_insert(s_viewer.buffer, &end, valid, -1);
	g_free(valid);
	gtk_text_view_scroll_to_mark(s_viewer.view, s_viewer.end, 0.0, FALSE, 0.0, 1.0);
}

// Shows the engine's kept text, in place of what the window has.
void reload()
{
	std::string text;
	s_viewer.shown = pinesy_stderr_text(
			[](void *context, const char *kept) { *static_cast<std::string *>(context) = kept; }, &text);
	gtk_text_buffer_set_text(s_viewer.buffer, "", 0);
	insert_end(text.data(), gssize(text.size()));
}

// A piece the window's text already has, from a reload after the piece
// came, is left out. When the window's text grows past the engine's
// limit, it reloads, so it keeps no more than the engine does.
void add(const Piece &piece)
{
	if (s_viewer.window == nullptr || piece.total <= s_viewer.shown)
		return;
	const unsigned long long fresh = piece.total - s_viewer.shown;
	const size_t count = fresh < piece.text.size() ? size_t(fresh) : piece.text.size();
	s_viewer.shown = piece.total;
	insert_end(piece.text.data() + piece.text.size() - count, gssize(count));
	if (gtk_text_buffer_get_char_count(s_viewer.buffer) > PINESY_STDERR_LIMIT)
		reload();
}

// The engine calls on its capture thread; the piece goes to the main
// loop, which MAME's pump also runs while a machine runs.
void listener(void *, const char *text, int length, unsigned long long total)
{
	auto *piece = new Piece{ std::string(text, size_t(length)), total };
	g_idle_add_full(G_PRIORITY_DEFAULT_IDLE,
			[](gpointer data) -> gboolean {
				add(*static_cast<Piece *>(data));
				return G_SOURCE_REMOVE;
			},
			piece, [](gpointer data) { delete static_cast<Piece *>(data); });
}

} // namespace

void start()
{
	if (pinesy_stderr_capture())
		pinesy_stderr_listen(listener, nullptr);
}

void show(Gtk::Application &app)
{
	if (s_viewer.window != nullptr)
	{
		gtk_window_present(s_viewer.window);
		return;
	}

	GtkWidget *window = adw_application_window_new(app.gobj());
	gtk_window_set_title(GTK_WINDOW(window), "Error Viewer");
	gtk_window_set_default_size(GTK_WINDOW(window), 720, 420);

	GtkWidget *view = gtk_text_view_new();
	gtk_text_view_set_editable(GTK_TEXT_VIEW(view), FALSE);
	gtk_text_view_set_cursor_visible(GTK_TEXT_VIEW(view), FALSE);
	gtk_text_view_set_monospace(GTK_TEXT_VIEW(view), TRUE);
	gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(view), GTK_WRAP_WORD_CHAR);
	gtk_text_view_set_left_margin(GTK_TEXT_VIEW(view), 6);
	gtk_text_view_set_right_margin(GTK_TEXT_VIEW(view), 6);
	gtk_text_view_set_top_margin(GTK_TEXT_VIEW(view), 6);
	gtk_text_view_set_bottom_margin(GTK_TEXT_VIEW(view), 6);
	GtkWidget *scrolled = gtk_scrolled_window_new();
	gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scrolled), view);
	gtk_widget_set_vexpand(scrolled, TRUE);

	GtkWidget *toolbar = adw_toolbar_view_new();
	adw_toolbar_view_add_top_bar(ADW_TOOLBAR_VIEW(toolbar), adw_header_bar_new());
	adw_toolbar_view_set_content(ADW_TOOLBAR_VIEW(toolbar), scrolled);
	adw_application_window_set_content(ADW_APPLICATION_WINDOW(window), toolbar);

	s_viewer.window = GTK_WINDOW(window);
	s_viewer.view = GTK_TEXT_VIEW(view);
	s_viewer.buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(view));
	GtkTextIter end;
	gtk_text_buffer_get_end_iter(s_viewer.buffer, &end);
	s_viewer.end = gtk_text_buffer_create_mark(s_viewer.buffer, nullptr, &end, FALSE);

	// a closed window frees its text; the engine still keeps it
	g_signal_connect(window, "destroy", G_CALLBACK(+[](GtkWidget *, gpointer) { s_viewer = Viewer(); }), nullptr);

	reload();
	gtk_window_present(GTK_WINDOW(window));
}

} // namespace pinesy::gtk::error_viewer
