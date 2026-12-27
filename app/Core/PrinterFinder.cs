// SPDX-License-Identifier: BSD-3-Clause
using System.Net;
using System.Net.NetworkInformation;
using System.Net.Sockets;
using System.Text.RegularExpressions;
using Microsoft.Win32;

namespace PrinterWifi.Core;

public sealed record FoundPrinter(IPAddress Address, PrinterInfo Info);
/// <summary>A printer that is set up in Windows.</summary>
public sealed record KnownPrinter(IPAddress Address, string Name);

/// <summary>
/// Finds printers this PC can reach. A broadcast question reaches only the PC's own
/// networks. If the Wi-Fi is a different one, its addresses have to be tried one by one:
/// those near printers Windows already knows, and the range from the settings.
/// </summary>
public static class PrinterFinder
{
    /// <returns>Printers set up in Windows that did not answer.</returns>
    public static async Task<IReadOnlyList<KnownPrinter>> FindAsync(string range, Action<FoundPrinter> found, CancellationToken stop)
    {
        var known = Installed();
        var seen = new HashSet<IPAddress>();
        var answered = new HashSet<IPAddress>();
        using var limit = new SemaphoreSlim(64);

        async Task Try(IPAddress ip)
        {
            lock (seen)
                if (!seen.Add(ip))
                    return;
            await limit.WaitAsync(stop);
            try
            {
                if (await Answers(ip, stop) && await Ipp.AskAsync(ip, stop) is { } info)
                {
                    lock (answered)
                        answered.Add(ip);
                    found(new(ip, info));
                }
            }
            finally
            {
                limit.Release();
            }
        }

        var tasks = new List<Task> { Ask(ip => Try(ip), stop) };
        var bases = known.Select(k => Base(k.Address)).ToList();
        if (ParseRange(range) is { } typed)
            bases.Add(typed);
        tasks.AddRange(known.Select(k => Try(k.Address)));
        foreach (var b in bases.Distinct().Take(4))
            for (int i = 1; i < 255; i++)
                tasks.Add(Try(new IPAddress(new[] { b.A, b.B, b.C, (byte)i })));
        await Task.WhenAll(tasks);
        return known.Where(k => !answered.Contains(k.Address)).ToList();
    }

    static async Task<bool> Answers(IPAddress ip, CancellationToken stop)
    {
        using var s = new TcpClient();
        using var time = CancellationTokenSource.CreateLinkedTokenSource(stop);
        time.CancelAfter(1500);
        try
        {
            await s.ConnectAsync(ip, 631, time.Token);
            return true;
        }
        catch (Exception e) when (e is SocketException or OperationCanceledException)
        {
            stop.ThrowIfCancellationRequested();
            return false;
        }
    }

    /// <summary>"Is there a printer?" by multicast DNS on each network. Whoever answers is then asked directly.</summary>
    static async Task Ask(Func<IPAddress, Task> answered, CancellationToken stop)
    {
        var question = new byte[] { 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0 }
            .Concat("\u0004_ipp\u0004_tcp\u0005local\0"u8.ToArray()).Concat(new byte[] { 0, 12, 0x80, 1 }).ToArray();
        var mine = NetworkInterface.GetAllNetworkInterfaces()
            .Where(n => n.OperationalStatus == OperationalStatus.Up && n.NetworkInterfaceType != NetworkInterfaceType.Loopback)
            .SelectMany(n => n.GetIPProperties().UnicastAddresses).Select(u => u.Address)
            .Where(a => a.AddressFamily == AddressFamily.InterNetwork && IsPrivate(a)).ToList();

        await Task.WhenAll(mine.Select(async local =>
        {
            var tries = new List<Task>();
            using var time = CancellationTokenSource.CreateLinkedTokenSource(stop);
            time.CancelAfter(3000);
            try
            {
                using var u = new UdpClient(new IPEndPoint(local, 0));
                u.Client.SetSocketOption(SocketOptionLevel.IP, SocketOptionName.MulticastTimeToLive, 255);
                await u.SendAsync(question, new IPEndPoint(IPAddress.Parse("224.0.0.251"), 5353), time.Token);
                while (true)
                {
                    var from = (await u.ReceiveAsync(time.Token)).RemoteEndPoint.Address;
                    if (IsPrivate(from))
                        tries.Add(answered(from));
                }
            }
            catch (Exception e) when (e is SocketException or OperationCanceledException)
            {
                stop.ThrowIfCancellationRequested();
            }
            await Task.WhenAll(tries);
        }));
    }

    /// <summary>The network printers that Windows knows, by the address in their port.</summary>
    static List<KnownPrinter> Installed()
    {
        const string print = @"SYSTEM\CurrentControlSet\Control\Print\";
        using var printers = Registry.LocalMachine.OpenSubKey(print + "Printers");
        var all = new List<KnownPrinter>();
        foreach (var name in printers?.GetSubKeyNames() ?? Array.Empty<string>())
        {
            using var k = printers!.OpenSubKey(name);
            var port = k?.GetValue("Port") as string ?? "";
            using var tcp = Registry.LocalMachine.OpenSubKey(print + @"Monitors\Standard TCP/IP Port\Ports\" + port);
            var text = $"{port} {tcp?.GetValue("IPAddress")} {tcp?.GetValue("HostName")}";
            if (AddressIn(text) is { } ip && all.All(a => !a.Address.Equals(ip)))
                all.Add(new(ip, name));
        }
        return all;
    }

    /// <summary>The first private address in a text such as "EPSON_RAW_10.0.0.5".</summary>
    public static IPAddress? AddressIn(string text) =>
        Regex.Matches(text, @"(?<![\d.])\d{1,3}(\.\d{1,3}){3}(?![\d.])")
            .Select(m => IPAddress.TryParse(m.Value, out var ip) ? ip : null).FirstOrDefault(ip => ip != null && IsPrivate(ip));

    static (byte A, byte B, byte C) Base(IPAddress ip)
    {
        var b = ip.GetAddressBytes();
        return (b[0], b[1], b[2]);
    }

    /// <summary>Takes "10.0.0.x", "10.0.0" or any address in it. Private addresses only.</summary>
    public static (byte A, byte B, byte C)? ParseRange(string text)
    {
        var m = Regex.Match(text.Trim(), @"^(\d{1,3})\.(\d{1,3})\.(\d{1,3})(\.(\d{1,3}|x|\*))?$", RegexOptions.IgnoreCase);
        if (!m.Success || !IPAddress.TryParse($"{m.Groups[1]}.{m.Groups[2]}.{m.Groups[3]}.1", out var ip) || !IsPrivate(ip))
            return null;
        return Base(ip);
    }

    public static bool IsPrivate(IPAddress ip)
    {
        var b = ip.GetAddressBytes();
        return b.Length == 4 && (b[0] == 10 || b[0] == 172 && b[1] is >= 16 and < 32 || b[0] == 192 && b[1] == 168);
    }
}
