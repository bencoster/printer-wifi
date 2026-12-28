// SPDX-License-Identifier: BSD-3-Clause
using System.Net;
using System.Windows;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Threading;
using PrinterWifi.Core;
using PrinterWifi.Views;

namespace PrinterWifi;

/// <summary>
/// PrinterWifi.exe --picture page file.png: a picture of a page with made-up devices and
/// a made-up password, for the documentation. Touches neither adapter nor network.
/// </summary>
static class Demo
{
    public static void Picture(string page, string file)
    {
        var app = new Controller();
        void Say(string name, string who, string? password = null) => app.Network.Handle(new(name, who, password), DateTime.Now);
        Say("network", "Canon-Print", "exampleexampleexampl");
        Say("on-air", "");
        if (page == "add")
            Say("wps-open", "");
        else if (page != "empty")
        {
            Say("joined", "02:00:00:00:00:01");
            Say("printer", "02:00:00:00:00:01 192.168.77.11 Canon iP8700 series");
            if (page == "printers")
                Say("status", "02:00:00:00:00:01 idle MarkerSupplyAttention 1570 PBK=100,GY=090,Y=070,BK=090,C=000,M=090 -");
            Say("joined", "02:00:00:00:00:02");
            Say("address", "02:00:00:00:00:02 192.168.77.12 My phone");
        }
        if (page == "problem")
            Say("ended", "adapter");
        var w = new MainWindow(app) { ShowInTaskbar = false, WindowStartupLocation = WindowStartupLocation.Manual, Left = -4000, Top = 0, ShowActivated = false };
        if (page == "printers")
            Demo.Printers = true;
        w.Go(page.StartsWith("help") ? "help" : page is "printers" or "settings" ? page : "network");
        w.Show();
        Wait(300);
        if (page.StartsWith("help") && w.Page.Content is HelpPage h)
            h.Pose(page[^1] - '1', page[^1] == '3' ? 5.1 : page[^1] == '2' ? 1.6 : 2.6);
        if (w.Page.Content is PrintersPage p)
        {
            p.Add(IPAddress.Parse("192.168.1.20"), new("Office printer", "Ready", new Ink[] { new("Black", 80, ""), new("Cyan", 65, ""), new("Magenta", 70, ""), new("Yellow", 35, "") }));
            p.CheckWindows(new PrintQueue[] { new("Office printer", "Office printer", "USB001", null, false) });
        }
        Wait(2600);
        var root = w.Root;
        var b = new RenderTargetBitmap((int)root.ActualWidth * 2, (int)root.ActualHeight * 2, 192, 192, PixelFormats.Pbgra32);
        b.Render(root);
        var png = new PngBitmapEncoder { Frames = { BitmapFrame.Create(b) } };
        using var f = File.Create(file);
        png.Save(f);
    }

    /// <summary>Keeps the page from searching the real network.</summary>
    public static bool Printers { get; private set; }

    static void Wait(int ms)
    {
        var frame = new DispatcherFrame();
        var t = new DispatcherTimer(TimeSpan.FromMilliseconds(ms), DispatcherPriority.Background, (_, _) => frame.Continue = false, Dispatcher.CurrentDispatcher);
        Dispatcher.PushFrame(frame);
        t.Stop();
    }
}
