// SPDX-License-Identifier: BSD-3-Clause
using System;
using System.Diagnostics;
using System.Drawing;
using System.Linq;
using System.Reflection;
using System.Windows.Forms;

/// <summary>
/// Printer Wi-Fi's installer, and its uninstaller.
/// [/uninstall] [/quiet] [/dir:folder] [/startup] [/connection:wifi|usb|both] [/removedata] [/id:name, for the test]
/// </summary>
class Setup : Form
{
    const string RuntimePage = "https://dotnet.microsoft.com/download/dotnet/8.0/runtime";

    readonly Install install;
    readonly bool remove;
    readonly Label text = new Label { Location = new Point(20, 58), Size = new Size(440, 92) };
    readonly CheckBox option = new CheckBox { Location = new Point(22, 154), Size = new Size(436, 24) };
    readonly LinkLabel link = new LinkLabel { Location = new Point(20, 156), Size = new Size(440, 20), Visible = false,
        Text = "Get the .NET 8 Desktop Runtime" };
    readonly Button go = new Button { Location = new Point(262, 192), Size = new Size(96, 30) };
    readonly Button cancel = new Button { Location = new Point(364, 192), Size = new Size(96, 30), Text = "Cancel" };
    readonly Label question = new Label { Location = new Point(20, 148), Size = new Size(440, 20), Text = "How is your printer connected to this PC?" };
    readonly RadioButton[] how =
    {
        new RadioButton { Text = "&Wi-Fi", Location = new Point(22, 170), Size = new Size(90, 24), Checked = true },
        new RadioButton { Text = "&USB cable", Location = new Point(122, 170), Size = new Size(110, 24) },
        new RadioButton { Text = "&Both", Location = new Point(242, 170), Size = new Size(90, 24) },
    };
    static readonly string[] Choices = { "wifi", "usb", "both" };
    readonly bool asks;         // an update keeps the answer from the first time
    bool done;

    static string Known(string c)
    {
        if (c != null && !Choices.Contains(c))
            throw new SetupException("Use /connection:wifi, usb or both.");
        return c;
    }

    [STAThread]
    static int Main(string[] args)
    {
        Func<string, bool> has = a => args.Contains(a, StringComparer.OrdinalIgnoreCase);
        Func<string, string> value = a => args.Where(x => x.StartsWith(a, StringComparison.OrdinalIgnoreCase))
            .Select(x => x.Substring(a.Length)).FirstOrDefault();
        var install = new Install(value("/id:") ?? "PrinterWifi", value("/dir:"));
        if (has("/quiet"))
        {
            try
            {
                if (has("/uninstall"))
                    install.Remove(has("/removedata"));
                else
                    install.Add(has("/startup"), Known(value("/connection:")));
                return 0;
            }
            catch (Exception e)
            {
                Console.Error.WriteLine(e.Message);
                return 1;
            }
        }
        Application.EnableVisualStyles();
        Application.Run(new Setup(install, has("/uninstall")));
        return 0;
    }

    Setup(Install install, bool remove)
    {
        this.install = install;
        this.remove = remove;
        AutoScaleDimensions = new SizeF(96, 96);
        AutoScaleMode = AutoScaleMode.Dpi;
        asks = !remove && !install.IsInstalled;
        int more = asks ? 56 : 0;
        option.Top += more;
        link.Top += more;
        go.Top += more;
        cancel.Top += more;
        ClientSize = new Size(480, 238 + more);
        Font = new Font("Segoe UI", 9);
        BackColor = Color.White;
        FormBorderStyle = FormBorderStyle.FixedDialog;
        MaximizeBox = false;
        StartPosition = FormStartPosition.CenterScreen;
        Icon = Icon.ExtractAssociatedIcon(Assembly.GetExecutingAssembly().Location);
        Text = "Printer Wi-Fi";
        var title = new Label
        {
            Location = new Point(18, 16), Size = new Size(440, 32), Font = new Font("Segoe UI Semibold", 14),
            Text = remove ? "Remove Printer Wi-Fi" : "Install Printer Wi-Fi",
        };
        text.Text = remove
            ? "This removes the program. Your network's password and settings stay, so that your printer and phone still fit if you install it again."
            : "Turns a small USB Wi-Fi adapter into a network for your printer, from an icon by the clock."
                + "\n\nIt goes into " + install.Folder + ", for you only. No administrator is needed.";
        option.Text = remove ? "Also remove the password and settings" : "Start with Windows";
        go.Text = remove ? "Remove" : "Install";
        go.Click += delegate { if (done) Finish(); else Work(); };
        cancel.Click += delegate { Close(); };
        link.LinkClicked += delegate { Process.Start(RuntimePage); };
        AcceptButton = go;
        CancelButton = cancel;
        Controls.AddRange(new Control[] { title, text, option, link, go, cancel });
        if (asks)
        {
            Controls.Add(question);
            Controls.AddRange(how);
        }
        ActiveControl = go;
    }

    void Work()
    {
        go.Enabled = cancel.Enabled = false;
        Cursor = Cursors.WaitCursor;
        Refresh();
        try
        {
            if (remove)
                install.Remove(option.Checked);
            else
                install.Add(option.Checked, asks ? Choices[Array.FindIndex(how, h => h.Checked)] : null);
            done = true;
            Say();
        }
        catch (Exception e)
        {
            MessageBox.Show(this, e.Message, Text, MessageBoxButtons.OK, MessageBoxIcon.Warning);
        }
        Cursor = Cursors.Default;
        go.Enabled = cancel.Enabled = true;
    }

    /// <summary>What was done, and the one thing that may still be missing.</summary>
    void Say()
    {
        option.Visible = question.Visible = false;
        foreach (var h in how)
            h.Visible = false;
        cancel.Visible = false;
        go.Location = cancel.Location;
        go.Text = "Close";
        if (remove)
        {
            text.Text = "Printer Wi-Fi is removed.";
            return;
        }
        if (!Install.HasRuntime)
        {
            text.Text = "Installed. One part is missing: Microsoft's .NET 8 Desktop Runtime (x64). Install it, then start Printer Wi-Fi from the Start menu.";
            link.Visible = true;
            return;
        }
        go.Text = "Start";
        text.Text = "Installed. Printer Wi-Fi is in the Start menu, and its icon appears by the clock.\n\nWindows may hide the icon behind the small arrow there. Drag it out to keep it in view.";
    }

    void Finish()
    {
        if (!remove && Install.HasRuntime)
            Process.Start(new ProcessStartInfo(install.App) { WorkingDirectory = install.Folder });
        Close();
    }
}
