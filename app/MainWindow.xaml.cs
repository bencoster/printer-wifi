// SPDX-License-Identifier: BSD-3-Clause
using System.Windows;
using System.Windows.Controls;
using PrinterWifi.Views;

namespace PrinterWifi;

public partial class MainWindow : Window
{
    readonly Dictionary<string, UserControl> pages;

    public MainWindow(Controller app)
    {
        InitializeComponent();
        using var icon = TrayIcon.Draw(System.Drawing.Color.FromArgb(0, 174, 219));
        Icon = System.Windows.Interop.Imaging.CreateBitmapSourceFromHIcon(icon.Handle, Int32Rect.Empty,
            System.Windows.Media.Imaging.BitmapSizeOptions.FromEmptyOptions());
        pages = new()
        {
            ["network"] = new NetworkPage(app), ["printers"] = new PrintersPage(app),
            ["help"] = new HelpPage(), ["settings"] = new SettingsPage(app),
        };
        Go("network");
    }

    public void Go(string page)
    {
        var nav = page switch { "network" => NavNetwork, "printers" => NavPrinters, "help" => NavHelp, "settings" => NavSettings, _ => null };
        if (nav != null)
            nav.IsChecked = true;
    }

    void OnNav(object sender, RoutedEventArgs e) => Page.Content = pages[(string)((RadioButton)sender).Tag];
}
