// SPDX-License-Identifier: BSD-3-Clause
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Media.Animation;
using System.Windows.Media.Imaging;
using System.Windows.Threading;
using PrinterWifi.Core;

namespace PrinterWifi.Views;

public partial class NetworkPage : UserControl
{
    readonly Controller app;
    readonly DispatcherTimer second = new() { Interval = TimeSpan.FromSeconds(1) };
    bool shown, sheetOut;
    string coded = "";

    public NetworkPage(Controller app)
    {
        this.app = app;
        InitializeComponent();
        List.ItemsSource = app.Network.Devices;
        app.Network.PropertyChanged += (_, _) => Update();
        second.Tick += (_, _) => Update();
        Update();
    }

    Brush Look(string name) => (Brush)FindResource(name);

    void Update()
    {
        var n = app.Network;
        bool on = n.State == NetState.On, window = n.ButtonWindowEnds != null;
        NameText.Text = n.Name.Length > 0 ? n.Name : app.Settings.NetworkName;
        Headline.Text = n.Headline;
        Message.Text = n.Message.Length > 0 || window ? n.Message : n.State switch
        {
            NetState.Off => "Start it to let a printer and phones connect to each other through this PC's adapter.",
            NetState.On when n.Devices.Count == 0 => "Add your printer with its Wi-Fi button. Then scan the code with your phone.",
            _ => "",
        };
        Message.Visibility = Message.Text.Length > 0 ? Visibility.Visible : Visibility.Collapsed;
        Light.Fill = Lamp.Fill = Look(n.State switch
        {
            NetState.Problem => "Magenta", NetState.Off => "Quiet", NetState.On when !window => "Cyan", _ => "Yellow",
        });
        Countdown.Visibility = window ? Visibility.Visible : Visibility.Collapsed;
        if (n.ButtonWindowEnds is { } ends)
        {
            var left = Math.Max(0, (int)Math.Ceiling((ends - DateTime.Now).TotalSeconds));
            Left.Value = left;
            LeftText.Text = $"{left / 60}:{left % 60:00} left";
        }
        second.IsEnabled = window;
        Add.IsEnabled = on && !window;
        Toggle.Content = n.State is NetState.Off or NetState.Problem ? "Start network" : "Stop network";
        Toggle.IsEnabled = n.State != NetState.Stopping;
        ListTitle.Visibility = n.Devices.Count > 0 ? Visibility.Visible : Visibility.Hidden;
        SlotText.Text = on ? "" : n.State == NetState.Starting ? "Warming up" : "The Wi-Fi code appears here";

        if (n.HasPassword && coded != n.Name + "\n" + n.Password)
        {
            coded = n.Name + "\n" + n.Password;
            Code.Source = Draw(new QrCode(QrCode.WifiText(n.Name, n.Password)));
        }
        Password.Text = shown ? n.Password : new string('•', n.Password.Length);
        Slide(on && n.HasPassword);
    }

    void Slide(bool to)
    {
        if (to == sheetOut)
            return;
        sheetOut = to;
        Reveal.IsEnabled = Copy.IsEnabled = to;
        double y = to ? 0 : -470;
        if (!SystemParameters.ClientAreaAnimation || !IsLoaded)
        {
            Feed.BeginAnimation(TranslateTransform.YProperty, null);
            Feed.Y = y;
            return;
        }
        // Like a printer: line by line, not in one smooth move.
        var feed = new DoubleAnimationUsingKeyFrames();
        const int steps = 14;
        double from = Feed.Y;
        for (int i = 1; i <= steps; i++)
            feed.KeyFrames.Add(new EasingDoubleKeyFrame(from + (y - from) * i / steps, KeyTime.FromTimeSpan(TimeSpan.FromMilliseconds(i * (to ? 110 : 30))),
                new CubicEase { EasingMode = EasingMode.EaseOut }));
        Feed.BeginAnimation(TranslateTransform.YProperty, feed);
    }

    /// <summary>One pixel a cell, with the empty border that cameras need.</summary>
    public static BitmapSource Draw(QrCode q)
    {
        int n = q.Size + 8;
        var pixels = Enumerable.Repeat((byte)255, n * n).ToArray();
        for (int y = 0; y < q.Size; y++)
            for (int x = 0; x < q.Size; x++)
                if (q[x, y])
                    pixels[(y + 4) * n + x + 4] = 0;
        var b = BitmapSource.Create(n, n, 96, 96, PixelFormats.Gray8, null, pixels, n);
        b.Freeze();
        return b;
    }

    void OnAdd(object sender, RoutedEventArgs e) => app.AddPrinter();
    void OnToggle(object sender, RoutedEventArgs e) => app.Toggle();

    void OnReveal(object sender, RoutedEventArgs e)
    {
        shown = !shown;
        Reveal.Content = shown ? "Hide" : "Show";
        Update();
    }

    void OnCopy(object sender, RoutedEventArgs e)
    {
        try
        {
            // Not kept in the clipboard history, nor sent to other devices.
            var data = new DataObject(DataFormats.UnicodeText, app.Network.Password);
            data.SetData("ExcludeClipboardContentFromMonitorProcessing", new MemoryStream(new byte[4]));
            Clipboard.SetDataObject(data, true);
            Copy.Content = "Copied";
        }
        catch (System.Runtime.InteropServices.COMException)
        {
            Copy.Content = "Try again";
        }
    }
}
