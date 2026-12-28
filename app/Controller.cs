// SPDX-License-Identifier: BSD-3-Clause
using System.Diagnostics;
using System.Windows;
using PrinterWifi.Core;

namespace PrinterWifi;

/// <summary>Joins the engine, the window and the tray icon. All of it on the window's thread.</summary>
public sealed class Controller
{
    readonly Engine engine = new();
    TrayIcon? tray;
    MainWindow? window;
    bool restart, closing;

    public Settings Settings { get; } = Settings.Load();
    public Network Network { get; } = new();

    public void Begin(bool showWindow)
    {
        Log(new("app", "started"));
        tray = new TrayIcon(this);
        Network.PrinterProblem += (name, problem) => tray.Say(name, problem);
        engine.Event += e => Application.Current.Dispatcher.BeginInvoke(() => OnEvent(e));
        if (Settings.StartNetwork)
            Start();
        if (showWindow)
            Show();
        WatchWindows();
    }

    /// <summary>Tells once about each printer that Windows cannot reach. Asks only printers found before.</summary>
    async void WatchWindows()
    {
        var told = new HashSet<string>();
        for (var pause = TimeSpan.FromSeconds(15); ; pause = TimeSpan.FromMinutes(10))
        {
            await Task.Delay(pause);
            if (closing)
                return;
            var there = new List<FoundPrinter>();
            foreach (var (name, address) in Settings.WifiPrinters.ToList())
                if (PrinterFinder.AddressIn(address) is { } ip && await Ipp.AskAsync(ip, default) is { } info && info.Name == name)
                    there.Add(new(ip, info));
            var all = there.Select(p => p.Address).ToList();
            foreach (var p in there)
                if (PrintQueues.Check(p.Info.Name, p.Address, all, PrintQueues.Read(), Settings.Connection) is { } fix && told.Add(p.Info.Name + fix.Problem))
                    tray?.Say(p.Info.Name, fix.Problem + " Open Printers to change it.");
        }
    }

    /// <summary>Where printers answered, for WatchWindows.</summary>
    public void Remember(IEnumerable<FoundPrinter> found)
    {
        foreach (var p in found)
            Settings.WifiPrinters[p.Info.Name] = p.Address.ToString();
        Settings.Save();
    }

    void OnEvent(EngineEvent e)
    {
        Network.Handle(e, DateTime.Now);
        Log(e);
        if (e.Name == "ended" && restart && !closing)
        {
            restart = false;
            Start();
        }
    }

    /// <summary>Never writes the password.</summary>
    static void Log(EngineEvent e)
    {
        try
        {
            if (new FileInfo(Paths.Log) is { Exists: true, Length: > 1_000_000 })
                File.Move(Paths.Log, Paths.Log + ".old", true);
            File.AppendAllText(Paths.Log, $"{DateTime.Now:yyyy-MM-dd HH:mm:ss}  {e.Name} {e.Who}\n");
        }
        catch (Exception x) when (x is IOException or UnauthorizedAccessException)
        {
            // The log is a convenience.
        }
    }

    public void Start()
    {
        if (engine.Running)
            return;
        if (!File.Exists(Paths.Firmware))
        {
            Network.Fail("The adapter's firmware file is missing. Settings shows where to get it and where to put it.");
            return;
        }
        Network.Starting();
        try
        {
            engine.Start(Settings);
        }
        catch (Exception e) when (e is System.ComponentModel.Win32Exception or IOException or UnauthorizedAccessException)
        {
            Network.Fail($"The engine could not be started: {e.Message}");
        }
    }

    public void Stop()
    {
        if (!engine.Running)
            return;
        Network.Stopping();
        engine.Stop();
    }

    public void Toggle()
    {
        if (engine.Running)
            Stop();
        else
            Start();
    }

    /// <summary>Puts changed settings to use.</summary>
    public void Restart()
    {
        if (!engine.Running)
            return;
        restart = true;
        Stop();
    }

    public void AddPrinter()
    {
        Show("network");
        if (Network.State == NetState.On)
            engine.OpenButtonWindow();
    }

    /// <summary>Everything has to join again afterwards.</summary>
    public void NewPassword()
    {
        engine.StopAndWait();
        File.Delete(Paths.Password);
        Network.Handle(new("ended", "stopped"), DateTime.Now);
        restart = false;
        Application.Current.Dispatcher.BeginInvoke(Start, System.Windows.Threading.DispatcherPriority.Background);
    }

    public void Show(string page = "")
    {
        if (window == null)
        {
            window = new MainWindow(this);
            window.Closing += (_, e) =>
            {
                if (closing)
                    return;
                e.Cancel = true;
                window.Hide();
                if (Settings.TrayHintShown)
                    return;
                tray?.Say("Still running", "Printer Wi-Fi stays here by the clock. Right-click it to exit.");
                Settings.TrayHintShown = true;
                Settings.Save();
            };
        }
        window.Go(page);
        window.Show();
        if (window.WindowState == WindowState.Minimized)
            window.WindowState = WindowState.Normal;
        window.Activate();
    }

    public void Close()
    {
        closing = true;
        engine.StopAndWait();
        tray?.Dispose();
        Log(new("app", "closed"));      // missing from the log: something else ended it
        Application.Current.Shutdown();
    }

    public static void Open(string address) => Process.Start(new ProcessStartInfo(address) { UseShellExecute = true })?.Dispose();
}
