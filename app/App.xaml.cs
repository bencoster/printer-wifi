// SPDX-License-Identifier: BSD-3-Clause
using System.Windows;
using PrinterWifi.Core;

namespace PrinterWifi;

public partial class App : Application
{
    const string OpenSignal = @"Local\PrinterWifi.Open";
    Mutex? single;
    Controller? controller;

    [STAThread]
    public static void Main(string[] args)
    {
        var app = new App();
        app.InitializeComponent();
        if (args is ["--picture", var page, var file])
        {
            Demo.Picture(page, file);
            return;
        }
        app.single = new Mutex(true, @"Local\PrinterWifi.Single", out bool first);
        using var open = new EventWaitHandle(false, EventResetMode.AutoReset, OpenSignal);
        if (!first)
        {
            open.Set();             // the running one shows its window
            return;
        }
        app.controller = new Controller();
        ThreadPool.RegisterWaitForSingleObject(open, (_, _) => app.Dispatcher.BeginInvoke(() => app.controller.Show()), null, -1, false);
        app.SessionEnding += (_, _) => app.controller.Close();
        app.controller.Begin(showWindow: !args.Contains("--tray"));
        app.Run();
        GC.KeepAlive(app.single);
    }
}
