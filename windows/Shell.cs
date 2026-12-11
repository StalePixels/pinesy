// license:BSD-3-Clause
// copyright-holders:D. Rimron-Soutter
//
// The Windows shell: the common file dialogs, recent documents, the
// clipboard, message boxes, and the size a window opens at.
//
// The file dialogs are the system's own (IFileOpenDialog,
// IFileSaveDialog), with named filters, as other Windows apps have. A
// dialog runs on a thread of its own, so a machine that runs goes on
// running while it is open.

using System.Runtime.InteropServices;
using Microsoft.UI.Windowing;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Pinesy.Native;
using Windows.ApplicationModel.DataTransfer;

namespace Pinesy;

internal static class Shell
{
	// A file dialog's filter: its name and its extensions, without dots.
	internal readonly record struct Filter(string Name, IReadOnlyList<string> Extensions);

	public static readonly Filter[] ConfigurationFilter = [new("Pinesy configurations", ["pinesy"])];

	private static nint Handle(Window window) => WinRT.Interop.WindowNative.GetWindowHandle(window);

	// A window's size as it opens: width x height at the window's scale,
	// or less where the screen's work area is smaller, and moved where
	// needed so the whole window is in the work area. A window that runs
	// past the screen's edge has controls no one can click.
	public static void OpenSize(Window window, double width, double height)
	{
		AppWindow appWindow = window.AppWindow;
		double scale = Win32.GetDpiForWindow(Handle(window)) / 96.0;
		Windows.Graphics.RectInt32 work = DisplayArea.GetFromWindowId(appWindow.Id, DisplayAreaFallback.Nearest).WorkArea;
		int w = Math.Min((int)Math.Round(width * scale), work.Width);
		int h = Math.Min((int)Math.Round(height * scale), work.Height);
		Windows.Graphics.PointInt32 at = appWindow.Position;
		int x = Math.Clamp(at.X, work.X, work.X + work.Width - w);
		int y = Math.Clamp(at.Y, work.Y, work.Y + work.Height - h);
		appWindow.MoveAndResize(new Windows.Graphics.RectInt32(x, y, w, h));
	}

	// folder: the folder the dialog opens in. Without one, it opens in the
	// folder the system keeps for this app: the last one used.
	public static Task<string?> PickFile(Window owner, string title, IReadOnlyList<Filter> filters, string? folder = null) =>
		RunDialog(Handle(owner), open: true, folder: false, title, filters, null, folder);

	public static Task<string?> PickFolder(Window owner, string title) =>
		RunDialog(Handle(owner), open: true, folder: true, title, [], null, null);

	public static Task<string?> PickSaveFile(Window owner, string title, IReadOnlyList<Filter> filters, string name) =>
		RunDialog(Handle(owner), open: false, folder: false, title, filters, name, null);

	private static Task<string?> RunDialog(nint owner, bool open, bool folder, string title, IReadOnlyList<Filter> filters,
		string? name, string? start)
	{
		var result = new TaskCompletionSource<string?>();
		var thread = new Thread(() =>
		{
			try
			{
				result.SetResult(ShowDialog(owner, open, folder, title, filters, name, start));
			}
			catch (Exception e)
			{
				result.SetException(e);
			}
		});
		thread.SetApartmentState(ApartmentState.STA);
		thread.IsBackground = true;
		thread.Start();
		return result.Task;
	}

	private const uint FOS_OVERWRITEPROMPT = 0x2;
	private const uint FOS_NOCHANGEDIR = 0x8;
	private const uint FOS_PICKFOLDERS = 0x20;
	private const uint FOS_FORCEFILESYSTEM = 0x40;
	private const uint FOS_PATHMUSTEXIST = 0x800;
	private const uint FOS_FILEMUSTEXIST = 0x1000;
	private const uint SIGDN_FILESYSPATH = 0x80058000;
	private const int ERROR_CANCELLED = unchecked((int)0x800704C7);

	private static unsafe string? ShowDialog(nint owner, bool open, bool folder, string title, IReadOnlyList<Filter> filters,
		string? name, string? start)
	{
		Guid clsid = open ? new Guid("DC1C5A9C-E88A-4dde-A5A1-60F82A20AEF7") : new Guid("C0B4E2F3-BA21-4773-8DBA-335EC946EB8B");
		var dialog = (IFileDialog)Activator.CreateInstance(Type.GetTypeFromCLSID(clsid)!)!;
		var strings = new List<nint>();
		try
		{
			dialog.GetOptions(out uint options);
			options |= FOS_FORCEFILESYSTEM | FOS_NOCHANGEDIR | FOS_PATHMUSTEXIST;
			options |= open ? FOS_FILEMUSTEXIST : FOS_OVERWRITEPROMPT;
			if (folder)
				options = (options & ~FOS_FILEMUSTEXIST) | FOS_PICKFOLDERS;
			dialog.SetOptions(options);
			dialog.SetTitle(title);
			if (filters.Count > 0)
			{
				var specs = new COMDLG_FILTERSPEC[filters.Count];
				for (int i = 0; i < filters.Count; i++)
				{
					string pattern = filters[i].Extensions.Count == 0 ? "*.*"
						: string.Join(";", filters[i].Extensions.Select(e => "*." + e));
					nint specName = Marshal.StringToCoTaskMemUni(filters[i].Name);
					nint specPattern = Marshal.StringToCoTaskMemUni(pattern);
					strings.Add(specName);
					strings.Add(specPattern);
					specs[i] = new COMDLG_FILTERSPEC { Name = specName, Spec = specPattern };
				}
				fixed (COMDLG_FILTERSPEC* first = specs)
					dialog.SetFileTypes((uint)specs.Length, (nint)first);
				dialog.SetFileTypeIndex(1);
				if (!open && filters[0].Extensions.Count > 0)
					dialog.SetDefaultExtension(filters[0].Extensions[0]);
			}
			if (name != null)
				dialog.SetFileName(name);
			if (start != null && SHCreateItemFromParsingName(start, 0, typeof(IShellItem).GUID, out IShellItem? startItem) == 0)
			{
				dialog.SetFolder(startItem!);
				Marshal.ReleaseComObject(startItem!);
			}
			int shown = dialog.Show(owner);
			if (shown == ERROR_CANCELLED)
				return null;
			Marshal.ThrowExceptionForHR(shown);
			dialog.GetResult(out IShellItem item);
			item.GetDisplayName(SIGDN_FILESYSPATH, out nint path);
			try
			{
				return Marshal.PtrToStringUni(path);
			}
			finally
			{
				Marshal.FreeCoTaskMem(path);
			}
		}
		finally
		{
			foreach (nint text in strings)
				Marshal.FreeCoTaskMem(text);
			Marshal.ReleaseComObject(dialog);
		}
	}

	[StructLayout(LayoutKind.Sequential)]
	private struct COMDLG_FILTERSPEC
	{
		public nint Name;
		public nint Spec;
	}

	[ComImport, Guid("42f85136-db7e-439c-85f1-e4075d135fc8"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
	private interface IFileDialog
	{
		[PreserveSig] int Show(nint owner);
		void SetFileTypes(uint count, nint specs);
		void SetFileTypeIndex(uint index);
		void GetFileTypeIndex(out uint index);
		void Advise(nint events, out uint cookie);
		void Unadvise(uint cookie);
		void SetOptions(uint options);
		void GetOptions(out uint options);
		void SetDefaultFolder(IShellItem item);
		void SetFolder(IShellItem item);
		void GetFolder(out IShellItem item);
		void GetCurrentSelection(out IShellItem item);
		void SetFileName([MarshalAs(UnmanagedType.LPWStr)] string name);
		void GetFileName([MarshalAs(UnmanagedType.LPWStr)] out string name);
		void SetTitle([MarshalAs(UnmanagedType.LPWStr)] string title);
		void SetOkButtonLabel([MarshalAs(UnmanagedType.LPWStr)] string text);
		void SetFileNameLabel([MarshalAs(UnmanagedType.LPWStr)] string label);
		void GetResult(out IShellItem item);
		void AddPlace(IShellItem item, int place);
		void SetDefaultExtension([MarshalAs(UnmanagedType.LPWStr)] string extension);
		void Close(int result);
		void SetClientGuid(in Guid guid);
		void ClearClientData();
		void SetFilter(nint filter);
	}

	[ComImport, Guid("43826d1e-e718-42ee-bc55-a1e261c37bfe"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
	private interface IShellItem
	{
		void BindToHandler(nint context, in Guid handler, in Guid iid, out nint result);
		void GetParent(out IShellItem parent);
		void GetDisplayName(uint form, out nint name);
		void GetAttributes(uint mask, out uint attributes);
		void Compare(IShellItem other, uint hint, out int order);
	}

	[DllImport("shell32.dll", CharSet = CharSet.Unicode)]
	private static extern int SHCreateItemFromParsingName(string path, nint context, in Guid iid,
		[MarshalAs(UnmanagedType.Interface)] out IShellItem? item);

	//------------------------------------------------------------

	// The shell's recent documents, which the taskbar's jump list shows.
	public static void AddToRecentDocuments(string path)
	{
		const uint SHARD_PATHW = 3;
		Win32.SHAddToRecentDocs(SHARD_PATHW, path);
	}

	public static void CopyText(string text)
	{
		var package = new DataPackage();
		package.SetText(text);
		Clipboard.SetContent(package);
	}

	public static bool HasText() => Clipboard.GetContent().Contains(StandardDataFormats.Text);

	// The clipboard's text, when it has some, to an action on this thread.
	public static async void PasteText(Action<string> action)
	{
		DataPackageView content = Clipboard.GetContent();
		if (content.Contains(StandardDataFormats.Text))
			action(await content.GetTextAsync());
	}

	public static void MessageBox(string heading, string body) => MessageBoxW(0, body, heading, 0x30 /* MB_ICONWARNING */);

	[DllImport("user32.dll", CharSet = CharSet.Unicode)]
	private static extern int MessageBoxW(nint owner, string text, string caption, uint type);

	private static readonly Dictionary<XamlRoot, SemaphoreSlim> s_dialogs = [];

	// Shows a dialog when no other dialog is open on its window.
	public static async Task<ContentDialogResult> ShowDialog(ContentDialog dialog)
	{
		if (!s_dialogs.TryGetValue(dialog.XamlRoot, out SemaphoreSlim? gate))
			s_dialogs[dialog.XamlRoot] = gate = new SemaphoreSlim(1, 1);
		await gate.WaitAsync();
		try
		{
			return await dialog.ShowAsync();
		}
		finally
		{
			gate.Release();
		}
	}
}
