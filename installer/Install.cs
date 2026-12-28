// SPDX-License-Identifier: BSD-3-Clause
// C# 5: built with the compiler that is part of Windows. See build-installer.ps1.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Reflection;
using System.Threading;
using Microsoft.Win32;

/// <summary>A problem to show to the user in these words.</summary>
class SetupException : Exception
{
    public SetupException(string message) : base(message) { }
}

/// <summary>Puts the app in a folder of this user, and takes it out again. Needs no administrator.</summary>
class Install
{
    const string RunKey = @"Software\Microsoft\Windows\CurrentVersion\Run";
    const string FileList = "installed-files.txt";
    public const string Uninstaller = "Uninstall.exe";

    readonly string id;     // "PrinterWifi"; the test uses another, to leave a real installation alone
    public readonly string Folder;

    public Install(string id, string folder)
    {
        this.id = id;
        Folder = Path.GetFullPath(folder ?? Path.Combine(
            Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "Programs", id));
    }

    public string App { get { return Path.Combine(Folder, "PrinterWifi.exe"); } }
    string UninstallKey { get { return @"Software\Microsoft\Windows\CurrentVersion\Uninstall\" + id; } }
    string Shortcut
    {
        get
        {
            return Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.Programs),
                id == "PrinterWifi" ? "Printer Wi-Fi.lnk" : id + ".lnk");
        }
    }

    public static bool HasRuntime
    {
        get
        {
            var d = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFiles),
                "dotnet", "shared", "Microsoft.WindowsDesktop.App");
            return Directory.Exists(d) && Directory.GetDirectories(d, "8.*").Length > 0;
        }
    }

    public bool IsInstalled { get { return File.Exists(App); } }

    /// <param name="connection">wifi, usb or both; null leaves the app's setting as it is.</param>
    public void Add(bool startWithWindows, string connection)
    {
        // Never spread files over a folder that holds something else.
        if (Directory.Exists(Folder) && Directory.EnumerateFileSystemEntries(Folder).Any() && !File.Exists(App))
            throw new SetupException("The folder " + Folder + " holds other files. Choose an empty one.");
        CloseApp();
        Directory.CreateDirectory(Folder);
        var files = new List<string>();
        using (var s = Assembly.GetExecutingAssembly().GetManifestResourceStream("app.zip"))
        using (var zip = new ZipArchive(s))
            foreach (var e in zip.Entries.Where(e => e.Name != ""))
            {
                var to = Path.Combine(Folder, e.FullName.Replace('/', '\\'));
                Directory.CreateDirectory(Path.GetDirectoryName(to));
                e.ExtractToFile(to, true);
                files.Add(e.FullName);
            }
        File.WriteAllLines(Path.Combine(Folder, FileList), files);
        var self = Assembly.GetExecutingAssembly().Location;
        var uninstaller = Path.Combine(Folder, Uninstaller);
        if (!string.Equals(self, uninstaller, StringComparison.OrdinalIgnoreCase))
            File.Copy(self, uninstaller, true);
        if (connection != null)
        {
            Directory.CreateDirectory(Path.Combine(Folder, "data"));
            File.WriteAllText(Path.Combine(Folder, "data", "connection.txt"), connection);
        }
        AddShortcut();
        using (var k = Registry.CurrentUser.CreateSubKey(UninstallKey))
        {
            k.SetValue("DisplayName", "Printer Wi-Fi");
            k.SetValue("DisplayVersion", FileVersionInfo.GetVersionInfo(self).ProductVersion);
            k.SetValue("DisplayIcon", App);
            k.SetValue("Publisher", "The Printer Wi-Fi authors");
            k.SetValue("InstallLocation", Folder);
            k.SetValue("UninstallString", "\"" + uninstaller + "\" /uninstall" + Switches());
            k.SetValue("QuietUninstallString", "\"" + uninstaller + "\" /uninstall /quiet" + Switches());
            k.SetValue("NoModify", 1);
            k.SetValue("NoRepair", 1);
        }
        if (startWithWindows)
            using (var k = Registry.CurrentUser.CreateSubKey(RunKey))
                k.SetValue(id, "\"" + App + "\" --tray");
    }

    /// <summary>What the uninstaller must be told to find this installation again.</summary>
    string Switches()
    {
        return " \"/dir:" + Folder + "\"" + (id == "PrinterWifi" ? "" : " /id:" + id);
    }

    void AddShortcut()
    {
        dynamic shell = Activator.CreateInstance(Type.GetTypeFromProgID("WScript.Shell"));
        var link = shell.CreateShortcut(Shortcut);
        link.TargetPath = App;
        link.WorkingDirectory = Folder;
        link.Description = "A small Wi-Fi network for your printer";
        link.Save();
    }

    public void Remove(bool withData)
    {
        var list = Path.Combine(Folder, FileList);
        if (!File.Exists(list))
            throw new SetupException("Printer Wi-Fi is not installed in " + Folder + ".");
        CloseApp();
        // Only what was installed: anything else in the folder belongs to the user.
        foreach (var f in File.ReadAllLines(list))
        {
            var path = Path.GetFullPath(Path.Combine(Folder, f));
            if (path.StartsWith(Folder + "\\", StringComparison.OrdinalIgnoreCase))
                File.Delete(path);
        }
        File.Delete(list);
        if (withData)
            foreach (var f in new[] { "settings.json", "connection.txt", "log.txt", "log.txt.old", "private_net.key" })
                if (File.Exists(Path.Combine(Folder, "data", f)))
                    File.Delete(Path.Combine(Folder, "data", f));
        foreach (var d in new[] { "firmware", "licenses", "data" })
            RemoveIfEmpty(Path.Combine(Folder, d));
        File.Delete(Shortcut);
        Registry.CurrentUser.DeleteSubKeyTree(UninstallKey, false);
        using (var k = Registry.CurrentUser.CreateSubKey(RunKey))
        {
            var run = k.GetValue(id) as string;
            if (run != null && run.IndexOf(App, StringComparison.OrdinalIgnoreCase) >= 0)
                k.DeleteValue(id, false);
        }
        RemoveSelf();
    }

    static void RemoveIfEmpty(string d)
    {
        if (Directory.Exists(d) && !Directory.EnumerateFileSystemEntries(d).Any())
            Directory.Delete(d);
    }

    /// <summary>A running program cannot delete its own file, so a hidden command does it just after.</summary>
    void RemoveSelf()
    {
        var file = Path.Combine(Folder, Uninstaller);
        Process.Start(new ProcessStartInfo("cmd.exe",
            "/d /c \"ping -n 3 127.0.0.1 >nul & del \"" + file + "\" & rmdir \"" + Folder + "\"\"")
        { CreateNoWindow = true, UseShellExecute = false, WorkingDirectory = Path.GetTempPath() }).Dispose();
    }

    void CloseApp()
    {
        if (id != "PrinterWifi")
            return;
        for (int i = 0; i < 100; i++)
        {
            Mutex running;
            if (!Mutex.TryOpenExisting(@"Local\PrinterWifi.Single", out running))
                return;
            running.Dispose();
            EventWaitHandle close;
            if (EventWaitHandle.TryOpenExisting(@"Local\PrinterWifi.Close", out close))
                using (close)
                    close.Set();
            Thread.Sleep(100);
        }
        throw new SetupException("Printer Wi-Fi is still running. Right-click its icon by the clock, choose Exit and try again.");
    }
}
