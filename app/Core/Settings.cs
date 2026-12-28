// SPDX-License-Identifier: BSD-3-Clause
using System.Text;
using System.Text.Json;
using Microsoft.Win32;

namespace PrinterWifi.Core;

/// <summary>Kept in data\settings.json next to the program. The password is not in here.</summary>
public sealed class Settings
{
    public string NetworkName { get; set; } = "Canon-Print";
    public int Channel { get; set; } = 6;
    public bool StartNetwork { get; set; } = true;
    public string SearchRange { get; set; } = "";
    public bool TrayHintShown { get; set; }
    public Connection Connection { get; set; }
    /// <summary>Where each printer last answered on the home network.</summary>
    public Dictionary<string, string> WifiPrinters { get; set; } = new();

    static string FilePath => Path.Combine(Paths.Data, "settings.json");

    public static Settings Load()
    {
        var s = Read();
        try
        {
            // Setup leaves the user's answer here on the first installation.
            if (File.Exists(Paths.Answer))
            {
                if (Enum.TryParse<Connection>(File.ReadAllText(Paths.Answer).Trim(), true, out var c) && Enum.IsDefined(c))
                    s.Connection = c;
                s.Save();
                File.Delete(Paths.Answer);
            }
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException)
        {
            // Asked again in Settings.
        }
        return s;
    }

    static Settings Read()
    {
        try
        {
            var s = JsonSerializer.Deserialize<Settings>(File.ReadAllText(FilePath)) ?? new();
            if (NameProblem(s.NetworkName) != null)
                s.NetworkName = "Canon-Print";
            s.Channel = Math.Clamp(s.Channel, 1, 11);
            s.SearchRange ??= "";
            s.WifiPrinters ??= new();
            if (!Enum.IsDefined(s.Connection))
                s.Connection = Connection.Wifi;
            return s;
        }
        catch (Exception e) when (e is IOException or JsonException or UnauthorizedAccessException)
        {
            return new();
        }
    }

    public void Save()
    {
        Directory.CreateDirectory(Paths.Data);
        File.WriteAllText(FilePath, JsonSerializer.Serialize(this, new JsonSerializerOptions { WriteIndented = true }));
    }

    public static string? NameProblem(string? name) =>
        string.IsNullOrWhiteSpace(name) ? "The network needs a name."
        : Encoding.UTF8.GetByteCount(name) > 32 ? "That name is too long. Use up to 32 letters."
        : name.Any(char.IsControl) ? "That name has a character that cannot be used." : null;

    const string RunKey = @"Software\Microsoft\Windows\CurrentVersion\Run";

    public static bool StartWithWindows
    {
        get
        {
            using var k = Registry.CurrentUser.OpenSubKey(RunKey);
            return k?.GetValue("PrinterWifi") is string s && s.Contains(Environment.ProcessPath ?? "?", StringComparison.OrdinalIgnoreCase);
        }
        set
        {
            using var k = Registry.CurrentUser.CreateSubKey(RunKey);
            if (value)
                k.SetValue("PrinterWifi", $"\"{Environment.ProcessPath}\" --tray");
            else
                k.DeleteValue("PrinterWifi", false);
        }
    }
}

public static class Paths
{
    public static string Root => AppContext.BaseDirectory;
    public static string Data => Path.Combine(Root, "data");
    public static string Answer => Path.Combine(Data, "connection.txt");
    public static string Log => Path.Combine(Data, "log.txt");
    public static string Password => Path.Combine(Data, "private_net.key");
    public static string Firmware => Path.Combine(Root, "firmware", "rtw8821a_fw.bin");
    public static string Engine => Path.Combine(Root, "printerwifi-engine.exe");
    public static string DriverTool => Path.Combine(Root, "driverctl.exe");
}
