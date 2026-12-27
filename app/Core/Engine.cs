// SPDX-License-Identifier: BSD-3-Clause
using System.Diagnostics;
using System.Text;
using System.Text.Json;

namespace PrinterWifi.Core;

public sealed record EngineEvent(string Name, string Who, string? Password = null)
{
    /// <summary>Null for a line that is not an event.</summary>
    public static EngineEvent? Parse(string line)
    {
        try
        {
            using var d = JsonDocument.Parse(line);
            var r = d.RootElement;
            return new(r.GetProperty("event").GetString()!, r.GetProperty("who").GetString()!,
                r.TryGetProperty("password", out var p) ? p.GetString() : null);
        }
        catch (Exception e) when (e is JsonException or KeyNotFoundException or InvalidOperationException)
        {
            return null;
        }
    }
}

/// <summary>Runs the native engine as a hidden child. It ends by itself when this app goes away.</summary>
public sealed class Engine
{
    Process? process;

    /// <summary>Raised on a worker thread. The last one is always "ended".</summary>
    public event Action<EngineEvent>? Event;
    public bool Running => process != null;

    public void Start(Settings s)
    {
        if (process != null)
            return;
        Directory.CreateDirectory(Paths.Data);
        var info = new ProcessStartInfo(Paths.Engine)
        {
            UseShellExecute = false, CreateNoWindow = true, RedirectStandardInput = true, RedirectStandardOutput = true,
            StandardOutputEncoding = Encoding.UTF8,
        };
        foreach (var a in new[] { Paths.Firmware, Paths.Password, s.NetworkName, s.Channel.ToString() })
            info.ArgumentList.Add(a);
        var p = process = Process.Start(info)!;
        _ = Task.Run(() => Read(p));
    }

    void Read(Process p)
    {
        var ended = false;
        while (p.StandardOutput.ReadLine() is { } line)
        {
            if (EngineEvent.Parse(line) is not { } e)
                continue;
            if (e.Name == "ended")
            {
                ended = true;
                p.WaitForExit(5000);
                process = null;
            }
            Event?.Invoke(e);
        }
        if (ended)
            return;
        process = null;
        Event?.Invoke(new("ended", "crash"));
    }

    public void OpenButtonWindow() => Send("wps");
    public void Stop() => Send("stop");

    /// <summary>For when the app closes: gives the engine time to switch the radio off.</summary>
    public void StopAndWait()
    {
        var p = process;
        Stop();
        p?.WaitForExit(4000);
    }

    void Send(string command)
    {
        try
        {
            process?.StandardInput.Write(command + "\n");
            process?.StandardInput.Flush();
        }
        catch (Exception e) when (e is IOException or InvalidOperationException)
        {
            // It has just ended, and says so by itself.
        }
    }
}
