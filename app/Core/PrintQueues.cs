// SPDX-License-Identifier: BSD-3-Clause
using System.ComponentModel;
using System.Diagnostics;
using System.Net;
using System.Net.Sockets;
using Microsoft.Win32;

namespace PrinterWifi.Core;

/// <summary>How the user wants to print from this PC. Setup asks; Settings can change it.</summary>
public enum Connection { Wifi, Usb, Both }

/// <summary>A printer as Windows has it set up. Address is null if its port names none.</summary>
public sealed record PrintQueue(string Name, string Driver, string Port, IPAddress? Address, bool Offline)
{
    public bool IsUsb => Port.StartsWith("USB", StringComparison.OrdinalIgnoreCase);
}

/// <param name="NewQueue">A second printer to add, or empty to change the one there is.</param>
public sealed record QueueFix(PrintQueue Queue, IPAddress Address, string Problem, string Button, string NewQueue = "");

/// <summary>
/// Compares where Windows sends its prints with where the printer really is. A printer that
/// moved from USB to Wi-Fi, or got another address, otherwise keeps its jobs waiting for ever.
/// </summary>
public static class PrintQueues
{
    const string Print = @"SYSTEM\CurrentControlSet\Control\Print\";
    const int WorkOffline = 0x400;

    public static IReadOnlyList<PrintQueue> Read()
    {
        using var printers = Registry.LocalMachine.OpenSubKey(Print + "Printers");
        var all = new List<PrintQueue>();
        foreach (var name in printers?.GetSubKeyNames() ?? Array.Empty<string>())
        {
            using var k = printers!.OpenSubKey(name);
            var port = k?.GetValue("Port") as string ?? "";
            using var tcp = Registry.LocalMachine.OpenSubKey(Print + @"Monitors\Standard TCP/IP Port\Ports\" + port);
            var address = PrinterFinder.AddressIn($"{tcp?.GetValue("IPAddress")} {tcp?.GetValue("HostName")} {port}");
            all.Add(new(name, k?.GetValue("Printer Driver") as string ?? "", port, address, ((k?.GetValue("Attributes") as int? ?? 0) & WorkOffline) != 0));
        }
        return all;
    }

    /// <param name="answering">All printers that answered: a queue that points at one of them is right.</param>
    /// <returns>What is wrong, or null.</returns>
    public static QueueFix? Check(string printer, IPAddress ip, IReadOnlyCollection<IPAddress> answering, IReadOnlyList<PrintQueue> queues, Connection wanted)
    {
        var mine = queues.Where(q => Same(q.Driver, printer) || Same(q.Name, printer)).ToList();
        if (wanted == Connection.Usb || mine.Count == 0)
            return null;
        if (mine.FirstOrDefault(q => ip.Equals(q.Address)) is { } right)
            return right.Offline ? new(right, ip, "Windows is set to print to it offline, so prints wait.", "Print again") : null;
        if (mine.FirstOrDefault(q => q.Address != null && !answering.Contains(q.Address)) is { } moved)
            return new(moved, ip, $"Windows still sends prints to its old address, {moved.Address}.", "Use the new address");
        // Other kinds of ports, such as WSD, find the printer by themselves.
        if (mine.Any(q => q.Address == null && !q.IsUsb) || mine.FirstOrDefault(q => q.IsUsb) is not { } usb)
            return null;
        return wanted == Connection.Both
            ? new(usb, ip, "Windows prints to it by USB only.", "Add it over Wi-Fi", usb.Name + " (Wi-Fi)")
            : new(usb, ip, "Windows still sends prints to the USB cable.", "Print over Wi-Fi");
    }

    static bool Same(string a, string b) => a.Length > 3 && b.Length > 3
        && (a.StartsWith(b, StringComparison.OrdinalIgnoreCase) || b.StartsWith(a, StringComparison.OrdinalIgnoreCase));

    /// <summary>Asks for an administrator's approval, then changes Windows' printer.</summary>
    /// <returns>Null when done, else why not.</returns>
    public static async Task<string?> Apply(QueueFix fix)
    {
        int port = await Open(fix.Address, 9100) ? 9100 : await Open(fix.Address, 515) ? 515 : 0;
        if (port == 0)
            return "The printer takes no prints that way. Add it in Windows under Bluetooth & devices, Printers & scanners.";
        if (Script(fix, port) is not { } script)
            return "This printer's name has a character that cannot be used.";
        var shell = Path.Combine(Environment.SystemDirectory, @"WindowsPowerShell\v1.0\powershell.exe");
        var start = new ProcessStartInfo(shell) { UseShellExecute = true, Verb = "runas", WindowStyle = ProcessWindowStyle.Hidden };
        foreach (var a in new[] { "-NoProfile", "-NonInteractive", "-Command", script })
            start.ArgumentList.Add(a);
        try
        {
            using var p = Process.Start(start)!;
            await p.WaitForExitAsync();
            return p.ExitCode == 0 ? null : "Windows could not change the printer.";
        }
        catch (Win32Exception)
        {
            return "Nothing was changed.";      // the user said no
        }
    }

    /// <summary>Names go in as quoted text only. Null if one cannot be quoted safely.</summary>
    public static string? Script(QueueFix fix, int tcp)
    {
        var names = new[] { fix.Queue.Name, fix.Queue.Driver, fix.NewQueue };
        if (names.Any(n => n.Any(c => c is '"' or '\\' or '\u2018' or '\u2019' or '\u201A' or '\u201B' || char.IsControl(c))))
            return null;
        static string Q(string s) => "'" + s.Replace("'", "''") + "'";
        var port = Q($"PrinterWifi_{fix.Address}_{tcp}");
        var how = tcp == 515 ? $"-LprHostAddress '{fix.Address}' -LprQueueName 'lp' -LprByteCounting" : $"-PrinterHostAddress '{fix.Address}' -PortNumber {tcp}";
        var queue = Q(fix.Queue.Name);
        var change = fix.NewQueue.Length > 0 ? $"Add-Printer -Name {Q(fix.NewQueue)} -DriverName {Q(fix.Queue.Driver)} -PortName {port}"
            : (fix.Address.Equals(fix.Queue.Address) ? "" : $"Set-Printer -Name {queue} -PortName {port}; ")
                + $"rundll32.exe printui.dll,PrintUIEntry /Xs /q /n {queue} attributes -WorkOffline | Out-Null";
        var add = fix.Address.Equals(fix.Queue.Address) ? ""
            : $"if (-not (Get-PrinterPort -Name {port} -ErrorAction SilentlyContinue)) {{ Add-PrinterPort -Name {port} {how} }}; ";
        return $"$ErrorActionPreference = 'Stop'; try {{ {add}{change}; exit 0 }} catch {{ exit 1 }}";
    }

    static async Task<bool> Open(IPAddress ip, int port)
    {
        using var s = new TcpClient();
        using var time = new CancellationTokenSource(1500);
        try
        {
            await s.ConnectAsync(ip, port, time.Token);
            return true;
        }
        catch (Exception e) when (e is SocketException or OperationCanceledException)
        {
            return false;
        }
    }
}
