// SPDX-License-Identifier: BSD-3-Clause
using System.Collections.ObjectModel;
using System.ComponentModel;

namespace PrinterWifi.Core;

public enum NetState { Off, Starting, On, Stopping, Problem }

public sealed record Device(string Mac, string Ip = "", string Name = "", bool IsPrinter = false, CanonStatus? Status = null)
{
    public string Title => Name.Length > 0 ? Name : IsPrinter ? "Printer" : "Device without a name";
    public string Detail => Ip.Length == 0 ? "Joining" : Status is { Problem.Length: > 0 } ? $"{Ip}. {Status.Problem}" : Ip;
}

/// <summary>What the private network is doing, in words for the window and the tray.</summary>
public sealed class Network : INotifyPropertyChanged
{
    public event PropertyChangedEventHandler? PropertyChanged;
    public ObservableCollection<Device> Devices { get; } = new();

    public NetState State { get; private set; }
    public string Name { get; private set; } = "";
    public string Password { get; private set; } = "";
    public string Message { get; private set; } = "";
    public DateTime? ButtonWindowEnds { get; private set; }

    /// <summary>A printer has a new problem: its name, and the problem.</summary>
    public event Action<string, string>? PrinterProblem;
    readonly Dictionary<string, string> told = new();

    public bool HasPassword => Password.Length > 0;
    public string Headline => State switch
    {
        NetState.Off => "The network is off",
        NetState.Starting => "Starting the network",
        NetState.Stopping => "Switching off",
        NetState.Problem => "The network could not run",
        _ when ButtonWindowEnds != null => "Press the printer's Wi-Fi button",
        _ when Devices.Count == 0 => "Ready for your printer and phone",
        _ => Devices.Count == 1 ? "1 device is connected" : $"{Devices.Count} devices are connected",
    };

    void Changed() => PropertyChanged?.Invoke(this, new(null));

    public void Starting() => Set(NetState.Starting, "");
    public void Stopping() => Set(NetState.Stopping, "");
    public void Fail(string message) => Set(NetState.Problem, message);

    void Set(NetState s, string message)
    {
        (State, Message, ButtonWindowEnds) = (s, message, null);
        if (s != NetState.On)
            Devices.Clear();
        Changed();
    }

    public void Handle(EngineEvent e, DateTime now)
    {
        var part = e.Who.Split(' ', 3);
        var mac = part[0];
        switch (e.Name)
        {
            case "network":
                (Name, Password) = (e.Who, e.Password ?? "");
                break;
            case "on-air":
                Set(NetState.On, "");
                return;
            case "joined":
                Update(mac, d => d);
                Message = "";
                break;
            case "address" when part.Length >= 2:
                Update(mac, d => d with { Ip = part[1], Name = d.IsPrinter || part.Length < 3 || part[2].Length == 0 ? d.Name : part[2] });
                break;
            case "printer" when part.Length == 3:
                Update(mac, d => d with { Ip = part[1], Name = part[2], IsPrinter = true });
                break;
            case "status" when part.Length == 3 && CanonStatus.Parse(e.Who[(mac.Length + 1)..]) is { } status:
                Update(mac, d => d with { Status = status });
                // Not again when it only left and came back.
                if (told.GetValueOrDefault(mac, "") != status.Problem && status.Problem.Length > 0)
                    PrinterProblem?.Invoke(Devices.First(d => d.Mac == mac).Title, status.Problem);
                told[mac] = status.Problem;
                break;
            case "left":
                if (Devices.FirstOrDefault(d => d.Mac == mac) is { } gone)
                {
                    Devices.Remove(gone);
                    Message = $"{gone.Title} left the network.";
                }
                break;
            case "wrong-password":
                Message = "A device tried a wrong password. Scanning the code avoids typing mistakes.";
                break;
            case "wps-open":
                ButtonWindowEnds = now.AddSeconds(120);
                Message = "";
                break;
            case "wps-device":
                Message = $"{e.Who} is asking to join.";
                break;
            case "wps-failed":
                Message = "That try did not work. Hold the printer's button again.";
                break;
            case "wps-closed":
                ButtonWindowEnds = null;
                Message = e.Who.Length > 0 ? $"{e.Who} has the network's details and will join in a moment."
                    : "No printer pressed its button in time. Choose Add a printer to try again.";
                break;
            case "ended":
                var why = e.Who switch
                {
                    "stopped" => "",
                    "adapter" => "The Wi-Fi adapter is missing, in use by another program, or still set to Windows. Plug it in again, then check it under Settings.",
                    "password-file" => "The saved password cannot be read. Make a new one under Settings.",
                    "settings" => "These settings do not work. Check the network's name under Settings.",
                    _ => "The engine stopped unexpectedly. Unplug the adapter, plug it in and start again.",
                };
                Set(why.Length == 0 ? NetState.Off : NetState.Problem, why);
                return;
        }
        Changed();
    }

    void Update(string mac, Func<Device, Device> change)
    {
        for (int i = 0; i < Devices.Count; i++)
            if (Devices[i].Mac == mac)
            {
                Devices[i] = change(Devices[i]);
                return;
            }
        Devices.Add(change(new(mac)));
    }
}
