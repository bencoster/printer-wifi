// SPDX-License-Identifier: BSD-3-Clause
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Media.Animation;
using PrinterWifi.Core;

namespace PrinterWifi.Views;

/// <summary>Three short scenes that follow each other. Still pictures if Windows' animations are off.</summary>
public partial class HelpPage : UserControl
{
    static readonly string[] Texts =
    {
        "Choose Add a printer on the Network page. Within 2 minutes, hold the printer's Wi-Fi button until its power light flashes, then let go. The printer joins by itself.",
        "Open your phone's camera and point it at the code on the Network page. Tap the message that appears to join. If the phone says there is no internet, stay connected.",
        "Open a photo or page on the phone, choose Print and pick the printer. This PC has to stay on, with the adapter plugged in.",
    };

    // A storyboard finds a transform only through the element that has it.
    const string X = "(UIElement.RenderTransform).(TranslateTransform.X)", Y = "(UIElement.RenderTransform).(TranslateTransform.Y)";

    readonly bool moving = SystemParameters.ClientAreaAnimation;
    Storyboard? board;
    int step;
    bool paused;

    public HelpPage()
    {
        InitializeComponent();
        SampleCode.Source = NetworkPage.Draw(new QrCode("https://github.com/bencoster/printer-wifi"));
        Play.Visibility = moving ? Visibility.Visible : Visibility.Collapsed;
        IsVisibleChanged += (_, _) =>
        {
            if (IsVisible)
                Run();
            else
                board?.Stop(this);
        };
        Step1.IsChecked = true;
    }

    void OnStep(object sender, RoutedEventArgs e)
    {
        step = sender == Step1 ? 0 : sender == Step2 ? 1 : 2;
        StepText.Text = Texts[step];
        Run();
    }

    void OnPlay(object sender, RoutedEventArgs e)
    {
        paused = !paused;
        Play.Content = paused ? "Play" : "Pause";
        if (paused)
            board?.Pause(this);
        else
            board?.Resume(this);
    }

    public void Pose(int which, double seconds)
    {
        (which == 0 ? Step1 : which == 1 ? Step2 : Step3).IsChecked = true;
        Run();
        board?.Pause(this);
        board?.SeekAlignedToLastTick(this, TimeSpan.FromSeconds(seconds), TimeSeekOrigin.BeginTime);
    }

    void Run()
    {
        board?.Stop(this);
        static Visibility If(bool b) => b ? Visibility.Visible : Visibility.Hidden;
        Stick.Visibility = Hand.Visibility = If(step == 0);
        Phone.Visibility = If(step > 0);
        Camera.Visibility = Joined.Visibility = Screen.Visibility = If(step == 1);
        Photo.Visibility = If(step == 2);
        Printer.Visibility = Waves.Visibility = If(step != 1);

        board = new Storyboard { Duration = TimeSpan.FromSeconds(7) };
        switch (step)
        {
            case 0:
                Move(Hand, X, (0, 26), (0.8, 0), (3.4, 0), (4, 26));
                Move(Hand, Y, (0, 44), (0.8, 0), (3.4, 0), (4, 44));
                Blink(Power, 1, 2.2, 5);
                Blink(StickLight, 0.15, 0, 5);
                Move(Waves, "Opacity", (0, 0), (3.9, 0), (4.3, 1), (7, 1));
                break;
            case 1:
                Move(ScanLine, "(Canvas.Top)", (0, 4), (1, 54), (2, 4), (3, 54));
                Move(Camera, "Opacity", (0, 1), (3, 1), (3.2, 0), (7, 0));
                Move(Joined, "Opacity", (0, 0), (3, 0), (3.3, 1), (7, 1));
                break;
            default:
                Move(Waves, "Opacity", (0, 0), (0.8, 0), (1.2, 1), (2.8, 1), (3.2, 0), (7, 0));
                Blink(Power, 1, 1.5, 5.5);
                Move(OutPage, Y, (0, -92), (2.8, -92), (3.4, -70), (3.6, -70), (4.2, -45), (4.4, -45), (5, -20), (5.2, -20), (5.8, 0), (7, 0));
                break;
        }
        if (!moving)
        {
            Still();
            return;
        }
        var mine = board;
        board.Completed += (_, _) =>
        {
            if (IsVisible && !paused && mine == board)
                (step == 0 ? Step2 : step == 1 ? Step3 : Step1).IsChecked = true;
        };
        if (!IsVisible)
            return;
        board.Begin(this, true);
        if (paused)
            board.Pause(this);
    }

    void Still()
    {
        HandMove.X = HandMove.Y = 0;
        Camera.Opacity = 0;
        Joined.Opacity = 1;
        OutMove.Y = 0;
    }

    void Move(DependencyObject what, string property, params (double At, double Value)[] keys)
    {
        var a = new DoubleAnimationUsingKeyFrames();
        foreach (var (at, value) in keys)
            a.KeyFrames.Add(new EasingDoubleKeyFrame(value, KeyTime.FromTimeSpan(TimeSpan.FromSeconds(at)), new SineEase { EasingMode = EasingMode.EaseInOut }));
        Storyboard.SetTarget(a, what);
        Storyboard.SetTargetProperty(a, new PropertyPath(property));
        board!.Children.Add(a);
    }

    void Blink(UIElement what, double before, double from, double to)
    {
        var a = new DoubleAnimationUsingKeyFrames();
        void Key(double at, double v) => a.KeyFrames.Add(new DiscreteDoubleKeyFrame(v, KeyTime.FromTimeSpan(TimeSpan.FromSeconds(at))));
        Key(0, before);
        bool on = false;
        for (double t = from; t < to; t += 0.35, on = !on)
            Key(t, on ? 1 : 0.15);
        Key(to, 1);
        Storyboard.SetTarget(a, what);
        Storyboard.SetTargetProperty(a, new PropertyPath("Opacity"));
        board!.Children.Add(a);
    }
}
