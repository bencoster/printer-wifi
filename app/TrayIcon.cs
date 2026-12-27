// SPDX-License-Identifier: BSD-3-Clause
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Runtime.InteropServices;
using System.Windows.Forms;
using PrinterWifi.Core;

namespace PrinterWifi;

public sealed class TrayIcon : IDisposable
{
    readonly NotifyIcon icon = new() { Visible = true };
    readonly ToolStripMenuItem toggle = new("Start network"), add = new("Add a printer");
    readonly Controller app;
    Color drawn;

    public TrayIcon(Controller app)
    {
        this.app = app;
        var menu = new ContextMenuStrip();
        void Item(string text, Action act) => menu.Items.Add(text, null, (_, _) => act());
        Item("Open", () => app.Show());
        menu.Items[0].Font = new Font(menu.Font, FontStyle.Bold);
        Item("Show the Wi-Fi code", () => app.Show("network"));
        add.Click += (_, _) => app.AddPrinter();
        toggle.Click += (_, _) => app.Toggle();
        menu.Items.AddRange(new ToolStripItem[] { add, new ToolStripSeparator(), toggle, new ToolStripSeparator() });
        Item("Printers", () => app.Show("printers"));
        Item("Help", () => app.Show("help"));
        Item("Settings", () => app.Show("settings"));
        menu.Items.Add(new ToolStripSeparator());
        Item("Exit", app.Close);
        icon.ContextMenuStrip = menu;
        icon.MouseClick += (_, e) => { if (e.Button == MouseButtons.Left) app.Show(); };
        app.Network.PropertyChanged += (_, _) => Update();
        Update();
    }

    void Update()
    {
        var n = app.Network;
        toggle.Text = n.State is NetState.Off or NetState.Problem ? "Start network" : "Stop network";
        toggle.Enabled = n.State != NetState.Stopping;
        add.Enabled = n.State == NetState.On;
        var text = "Printer Wi-Fi: " + n.Headline;
        icon.Text = text.Length > 63 ? text[..63] : text;
        var color = n.State switch
        {
            NetState.On when n.ButtonWindowEnds == null => Color.FromArgb(0, 174, 219),
            NetState.On or NetState.Starting or NetState.Stopping => Color.FromArgb(245, 184, 0),
            NetState.Problem => Color.FromArgb(214, 36, 120),
            _ => Color.FromArgb(140, 150, 160),
        };
        if (color == drawn)
            return;
        drawn = color;
        var old = icon.Icon;
        icon.Icon = Draw(color);
        old?.Dispose();
    }

    /// <summary>A printer whose sheet has the colour of the state.</summary>
    public static Icon Draw(Color sheet)
    {
        using var b = new Bitmap(32, 32);
        using (var g = Graphics.FromImage(b))
        using (var body = new SolidBrush(Color.FromArgb(44, 55, 68)))
        using (var edge = new Pen(Color.White, 1.5f))
        using (var paper = new SolidBrush(sheet))
        {
            g.SmoothingMode = SmoothingMode.AntiAlias;
            g.FillRectangle(Brushes.White, 8, 2, 16, 10);
            g.DrawRectangle(edge, 1, 9, 29, 14);
            g.FillRectangle(body, 2, 10, 28, 13);
            g.FillRectangle(paper, 7, 17, 18, 14);
        }
        var handle = b.GetHicon();
        using var borrowed = Icon.FromHandle(handle);
        var own = (Icon)borrowed.Clone();
        DestroyIcon(handle);
        return own;
    }

    [DllImport("user32.dll")]
    static extern bool DestroyIcon(IntPtr handle);

    public void Say(string title, string text) => icon.ShowBalloonTip(5000, title, text, ToolTipIcon.None);

    public void Dispose()
    {
        icon.Visible = false;
        icon.Dispose();
    }
}
