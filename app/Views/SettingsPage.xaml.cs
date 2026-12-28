// SPDX-License-Identifier: BSD-3-Clause
using System.ComponentModel;
using System.Diagnostics;
using System.Windows;
using System.Windows.Controls;
using PrinterWifi.Core;

namespace PrinterWifi.Views;

public partial class SettingsPage : UserControl
{
    const string FirmwarePage = "https://gitlab.com/kernel-firmware/linux-firmware/-/blob/main/rtw88/rtw8821a_fw.bin";
    readonly Controller app;

    public SettingsPage(Controller app)
    {
        this.app = app;
        InitializeComponent();
        Channel.ItemsSource = Enumerable.Range(1, 11);
        Loaded += async (_, _) => await Fill();
    }

    async Task Fill()
    {
        var s = app.Settings;
        WithWindows.IsChecked = Settings.StartWithWindows;
        StartNet.IsChecked = s.StartNetwork;
        NetName.Text = s.NetworkName;
        Channel.SelectedItem = s.Channel;
        Range.Text = s.SearchRange;
        How.SelectedIndex = (int)s.Connection;
        bool there = File.Exists(Paths.Firmware);
        Firmware.Text = there ? "Firmware file: found." : $"The firmware file is missing. Download rtw8821a_fw.bin and put it in {Path.GetDirectoryName(Paths.Firmware)}.";
        GetFirmware.Visibility = there ? Visibility.Collapsed : Visibility.Visible;
        await ShowAdapter();
    }

    async Task ShowAdapter()
    {
        Adapter.Text = "Looking for the adapter.";
        Use.IsEnabled = GiveBack.IsEnabled = false;
        var text = await Task.Run(AdapterStatus);
        bool found = text.Contains("driver service"), ours = text.Contains("WINUSB", StringComparison.OrdinalIgnoreCase);
        Adapter.Text = !found ? "No supported adapter is plugged in (Realtek RTL8811AU, 0BDA:A811)."
            : ours ? "Plugged in and set to Printer Wi-Fi." : "Plugged in, but Windows is using it. Switch it over to run the network.";
        Use.IsEnabled = found && !ours;
        GiveBack.IsEnabled = found && ours;
    }

    static string AdapterStatus()
    {
        try
        {
            using var p = Process.Start(new ProcessStartInfo(Paths.DriverTool, "status") { UseShellExecute = false, CreateNoWindow = true, RedirectStandardOutput = true })!;
            var text = p.StandardOutput.ReadToEnd();
            p.WaitForExit();
            return text;
        }
        catch (Win32Exception)
        {
            return "";
        }
    }

    async Task Switch(string how)
    {
        app.Stop();
        Use.IsEnabled = GiveBack.IsEnabled = false;
        Adapter.Text = "Windows asks for your approval, then changes the adapter's driver.";
        var ok = await Task.Run(() =>
        {
            for (int i = 0; i < 50 && app.Network.State == NetState.Stopping; i++)
                Thread.Sleep(100);
            try
            {
                using var p = Process.Start(new ProcessStartInfo(Paths.DriverTool, how) { UseShellExecute = true, Verb = "runas", WindowStyle = ProcessWindowStyle.Hidden })!;
                p.WaitForExit();
                return p.ExitCode == 0;
            }
            catch (Win32Exception)
            {
                return false;           // the user said no
            }
        });
        await ShowAdapter();
        if (!ok)
            Adapter.Text += " Nothing was changed.";
    }

    async void OnUse(object sender, RoutedEventArgs e) => await Switch("switch");
    async void OnGiveBack(object sender, RoutedEventArgs e) => await Switch("restore");
    void OnGetFirmware(object sender, RoutedEventArgs e) => Controller.Open(FirmwarePage);

    void OnWithWindows(object sender, RoutedEventArgs e) => Settings.StartWithWindows = WithWindows.IsChecked == true;

    void OnStartNet(object sender, RoutedEventArgs e)
    {
        app.Settings.StartNetwork = StartNet.IsChecked == true;
        app.Settings.Save();
    }

    void OnHow(object sender, SelectionChangedEventArgs e)
    {
        if (How.SelectedIndex < 0 || app.Settings.Connection == (Connection)How.SelectedIndex)
            return;
        app.Settings.Connection = (Connection)How.SelectedIndex;
        app.Settings.Save();
    }

    void OnSaveNetwork(object sender, RoutedEventArgs e)
    {
        var name = NetName.Text.Trim();
        if (Settings.NameProblem(name) is { } problem)
        {
            NetNote.Text = problem;
            return;
        }
        app.Settings.NetworkName = name;
        app.Settings.Channel = (int)Channel.SelectedItem;
        app.Settings.Save();
        app.Restart();
        NetNote.Text = "Saved. The network restarts with these settings if it was on.";
    }

    void OnNewPassword(object sender, RoutedEventArgs e)
    {
        var sure = MessageBox.Show("Make a new password? Every printer and phone then has to join again.", "Printer Wi-Fi",
            MessageBoxButton.OKCancel, MessageBoxImage.Question, MessageBoxResult.Cancel);
        if (sure != MessageBoxResult.OK)
            return;
        app.NewPassword();
        PasswordNote.Text = "The new password is on the Network page.";
    }

    void OnSaveRange(object sender, RoutedEventArgs e)
    {
        var text = Range.Text.Trim();
        if (text.Length > 0 && PrinterFinder.ParseRange(text) == null)
        {
            RangeNote.Text = "Enter a home address range such as 10.0.0.x or 192.168.1.x.";
            return;
        }
        app.Settings.SearchRange = text;
        app.Settings.Save();
        RangeNote.Text = "Saved. Choose Search again on the Printers page.";
    }

    void OnLog(object sender, RoutedEventArgs e)
    {
        if (File.Exists(Paths.Log))
            Controller.Open(Paths.Log);
    }
}
