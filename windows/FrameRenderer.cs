// license:BSD-3-Clause
// copyright-holders:D. Rimron-Soutter
//
// Draws the machine's frames on the machine window's Win2D swap chain,
// on a thread of its own, so the machine never waits for the display.
// MAME hands each frame over on the UI thread, which copies it and goes
// on. The render thread draws the newest frame it has; a frame the
// display could not take in time is dropped. Present waits for the
// display's vertical blank, on the render thread only.
//
// The frame keeps its shape, centred, with black bars where the view's
// shape differs: sharp where the drawn size is a whole multiple of the
// frame, smoothed at any other size (pinesy_frame_rect()).

using Microsoft.Graphics.Canvas;
using Microsoft.Graphics.Canvas.UI.Xaml;
using Microsoft.UI;
using Pinesy.Native;
using Windows.Foundation;
using Windows.Graphics.DirectX;

namespace Pinesy;

internal sealed unsafe class FrameRenderer : IDisposable
{
	private readonly CanvasSwapChainPanel m_panel;
	private readonly Thread m_thread;
	private readonly AutoResetEvent m_wake = new(false);
	private readonly object m_lock = new();
	private bool m_stop;

	// the newest frame from MAME, and whether the render thread has it yet
	private byte[] m_pending = [];
	private int m_pendingWidth;
	private int m_pendingHeight;
	private bool m_fresh;

	// the view: its size in logical units and its pixels per unit
	private double m_viewWidth;
	private double m_viewHeight;
	private float m_scale = 1;
	private bool m_viewChanged;

	// the render thread's own
	private CanvasSwapChain? m_swapChain;
	private CanvasBitmap? m_bitmap;
	private byte[] m_pixels = [];
	private int m_frameWidth;
	private int m_frameHeight;

	public FrameRenderer(CanvasSwapChainPanel panel)
	{
		m_panel = panel;
		m_thread = new Thread(Run) { IsBackground = true, Name = "Pinesy frames" };
		m_thread.Start();
	}

	// UI thread: a frame, BGRX, pitch bytes per row, valid only during
	// the call
	public void Frame(byte* pixels, int width, int height, int pitch)
	{
		if (pixels == null || width <= 0 || height <= 0)
			return;
		int row = width * 4;
		lock (m_lock)
		{
			if (m_pending.Length != row * height)
				m_pending = new byte[row * height];
			fixed (byte* target = m_pending)
				for (int y = 0; y < height; y++)
					Buffer.MemoryCopy(pixels + (long)y * pitch, target + (long)y * row, row, row);
			m_pendingWidth = width;
			m_pendingHeight = height;
			m_fresh = true;
		}
		m_wake.Set();
	}

	// UI thread: the view's size changed. The swap chain is made here the
	// first time, as the panel takes it only on its own thread.
	public void ViewChanged()
	{
		double width = m_panel.ActualWidth;
		double height = m_panel.ActualHeight;
		float scale = m_panel.CompositionScaleX;
		if (width <= 0 || height <= 0 || scale <= 0)
			return;
		lock (m_lock)
		{
			m_viewWidth = width;
			m_viewHeight = height;
			m_scale = scale;
			m_viewChanged = true;
			if (m_swapChain == null)
			{
				m_swapChain = new CanvasSwapChain(CanvasDevice.GetSharedDevice(), (float)width, (float)height, 96 * scale);
				m_panel.SwapChain = m_swapChain;
				m_viewChanged = false;
			}
		}
		m_wake.Set();
	}

	public void Dispose()
	{
		lock (m_lock)
			m_stop = true;
		m_wake.Set();
		m_thread.Join();
		m_wake.Dispose();
		m_bitmap?.Dispose();
		m_swapChain?.Dispose();
	}

	private void Run()
	{
		while (true)
		{
			m_wake.WaitOne();
			CanvasSwapChain? swapChain;
			lock (m_lock)
			{
				if (m_stop)
					return;
				swapChain = m_swapChain;
				if (swapChain == null)
					continue;
				if (m_viewChanged)
				{
					m_viewChanged = false;
					swapChain.ResizeBuffers((float)m_viewWidth, (float)m_viewHeight, 96 * m_scale);
				}
				if (m_fresh)
				{
					m_fresh = false;
					(m_pixels, m_pending) = (m_pending, m_pixels);
					m_frameWidth = m_pendingWidth;
					m_frameHeight = m_pendingHeight;
				}
			}
			try
			{
				Draw(swapChain);
			}
			catch (Exception e) when (CanvasDevice.GetSharedDevice().IsDeviceLost(e.HResult))
			{
				// the GPU was reset: a new device and swap chain take over
				CanvasDevice.GetSharedDevice().RaiseDeviceLost();
				m_bitmap = null;
				m_panel.DispatcherQueue.TryEnqueue(() =>
				{
					lock (m_lock)
						m_swapChain = null;
					ViewChanged();
				});
			}
		}
	}

	private void Draw(CanvasSwapChain swapChain)
	{
		CanvasDevice device = swapChain.Device;
		if (m_frameWidth > 0 && m_pixels.Length == m_frameWidth * m_frameHeight * 4)
		{
			if (m_bitmap == null || m_bitmap.Device != device || m_bitmap.SizeInPixels.Width != m_frameWidth
				|| m_bitmap.SizeInPixels.Height != m_frameHeight)
			{
				m_bitmap?.Dispose();
				m_bitmap = CanvasBitmap.CreateFromBytes(device, m_pixels, m_frameWidth, m_frameHeight,
					DirectXPixelFormat.B8G8R8A8UIntNormalized, 96, CanvasAlphaMode.Ignore);
			}
			else
			{
				m_bitmap.SetPixelBytes(m_pixels);
			}
		}
		using (CanvasDrawingSession session = swapChain.CreateDrawingSession(Colors.Black))
		{
			if (m_bitmap != null)
			{
				session.Units = CanvasUnits.Pixels;
				int width = (int)swapChain.SizeInPixels.Width;
				int height = (int)swapChain.SizeInPixels.Height;
				int frameWidth = (int)m_bitmap.SizeInPixels.Width;
				int frameHeight = (int)m_bitmap.SizeInPixels.Height;
				bool whole = Engine.FrameRect(frameWidth, frameHeight, width, height, out int x, out int y, out int w, out int h) != 0;
				session.DrawImage(m_bitmap, new Rect(x, y, w, h), new Rect(0, 0, frameWidth, frameHeight), 1,
					whole ? CanvasImageInterpolation.NearestNeighbor : CanvasImageInterpolation.Linear);
			}
		}
		swapChain.Present(1);
	}
}
