// SPDX-License-Identifier: BSD-3-Clause
using System.Collections.ObjectModel;
using System.Net;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using PrinterWifi.Core;

namespace PrinterWifi.Views;

public sealed record InkBar(string Tip, double Height, Brush Fill);
public sealed record PrinterRow(string Name, string Detail, IReadOnlyList<InkBar> Inks, string Problem = "")
{
    public Visibility HasProblem => Problem.Length > 0 ? Visibility.Visible : Visibility.Collapsed;
}

public partial class PrintersPage : UserControl
{
    readonly Controller app;
    readonly ObservableCollection<PrinterRow> others = new();
    bool searched;

    public PrintersPage(Controller app)
    {
        this.app = app;
        InitializeComponent();
        Others.ItemsSource = others;
        app.Network.PropertyChanged += (_, _) => Update();
        Update();
        Loaded += (_, _) =>
        {
            if (!searched && !Demo.Printers)
                OnSearch(this, new());
        };
    }

    void Update()
    {
        var n = app.Network;
        OwnTitle.Text = "On " + app.Settings.NetworkName;
        var rows = n.Devices.Where(d => d.IsPrinter).Select(d => new PrinterRow(d.Title, $"{d.Status?.State ?? "Connected"}, {d.Ip}", Bars(d.Status?.Inks), d.Status?.Problem ?? "")).ToList();
        Own.ItemsSource = rows;
        OwnEmpty.Visibility = rows.Count == 0 ? Visibility.Visible : Visibility.Collapsed;
        OwnEmpty.Text = n.State != NetState.On ? "The network is off. Start it on the Network page."
            : n.Devices.Count == 0 ? "None yet. Choose Add a printer on the Network page."
            : "None of the connected devices has said that it is a printer. This can take a minute after it joins.";
    }

    async void OnSearch(object sender, RoutedEventArgs e)
    {
        searched = true;
        Search.IsEnabled = false;
        others.Clear();
        OthersEmpty.Visibility = Visibility.Visible;
        OthersEmpty.Text = "Searching. This takes up to half a minute.";
        try
        {
            using var stop = new CancellationTokenSource(TimeSpan.FromSeconds(45));
            var silent = await PrinterFinder.FindAsync(app.Settings.SearchRange, p => Dispatcher.BeginInvoke(() => Add(p.Address, p.Info)), stop.Token);
            await Dispatcher.InvokeAsync(() => { });      // after the last result
            foreach (var k in silent)
                others.Add(new(k.Name, $"Set up in Windows, but not answering at {k.Address}. Is it switched on?", Array.Empty<InkBar>()));
            OthersEmpty.Text = "No printer answered. If your printer's Wi-Fi uses other addresses than this PC, enter its range under Settings.";
        }
        catch (OperationCanceledException)
        {
            OthersEmpty.Text = "The search took too long and was stopped.";
        }
        OthersEmpty.Visibility = others.Count == 0 ? Visibility.Visible : Visibility.Collapsed;
        Search.IsEnabled = true;
    }

    public void Add(IPAddress ip, PrinterInfo i)
    {
        OthersEmpty.Visibility = Visibility.Collapsed;
        others.Add(new(i.Name, $"{i.State}, {ip}", Bars(i.Inks)));
    }

    static IReadOnlyList<InkBar> Bars(IReadOnlyList<Ink>? inks) =>
        inks?.Select(k => new InkBar($"{k.Name}: {k.Level}%", k.Level * 0.38, Fill(k))).ToList() ?? new List<InkBar>();

    /// <summary>The colour the printer gives, else one that fits the name.</summary>
    static Brush Fill(Ink k)
    {
        var name = k.Name.ToLowerInvariant();
        var text = System.Text.RegularExpressions.Regex.IsMatch(k.Color, "^#[0-9A-Fa-f]{6}$") ? k.Color
            : name.Contains("cyan") ? "#00AEDB" : name.Contains("magenta") ? "#D62478" : name.Contains("yellow") ? "#F5B800"
            : name.Contains("gray") || name.Contains("grey") ? "#8C96A0" : "#1B2430";
        return new SolidColorBrush((Color)ColorConverter.ConvertFromString(text));
    }
}
