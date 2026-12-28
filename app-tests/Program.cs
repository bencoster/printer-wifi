// SPDX-License-Identifier: BSD-3-Clause
using System.IO;
using System.Net;
using System.Text;
using PrinterWifi.Core;

int failures = 0;
void Check(bool ok, string what)
{
    if (ok)
        return;
    failures++;
    Console.WriteLine("FAIL " + what);
}

// Searches the networks this PC can reach, as the Printers page does.
if (args is ["find", ..])
{
    using var stop = new CancellationTokenSource(45000);
    var silent = await PrinterFinder.FindAsync(args.Length > 1 ? args[1] : "", p => Console.WriteLine($"{p.Address}  {p.Info.Name}  {p.Info.State}  " + string.Join(", ", p.Info.Inks.Select(k => $"{k.Name} {k.Level}%"))), stop.Token);
    foreach (var k in silent)
        Console.WriteLine($"{k.Address}  {k.Name}  does not answer");
    return 0;
}

// For checking the QR codes with another program: writes them as text pictures.
if (args.Length == 1)
{
    for (int n = 1; n <= 210; n += 8)
    {
        var text = QrCode.WifiText("N;" + new string('a', n % 20), new string('k', n)).PadRight(3);
        if (Encoding.UTF8.GetByteCount(text) > 213)
            break;
        var q = new QrCode(text);
        var rows = Enumerable.Range(0, q.Size).Select(y => string.Concat(Enumerable.Range(0, q.Size).Select(x => q[x, y] ? '1' : '0')));
        File.WriteAllLines(Path.Combine(args[0], $"{n}.txt"), rows.Prepend(text));
    }
    return 0;
}

// QR code
Check(QrCode.WifiText("a;b", "p\\\"x:,") == "WIFI:T:WPA;S:a\\;b;P:p\\\\\\\"x\\:\\,;;", "wifi text escapes");
var qr = new QrCode(QrCode.WifiText("Canon-Print", new string('a', 20)));
Check(qr.Version == 4 && qr.Size == 33 && qr[0, 0] && !qr[7, 7] && qr[8, 25], "qr size and corners");
try { _ = new QrCode(new string('x', 400)); Check(false, "too long"); } catch (ArgumentException) { }

// Events
Check(EngineEvent.Parse("{\"event\":\"joined\",\"who\":\"aa\"}") == new EngineEvent("joined", "aa"), "event");
foreach (var bad in new[] { "", "x", "[]", "{}", "{\"event\":1,\"who\":\"\"}", "{\"event\":\"a\"" })
    Check(EngineEvent.Parse(bad) == null, "bad event " + bad);

// Network
var net = new Network();
var now = new DateTime(2026, 1, 1);
void Say(string name, string who, string? password = null) => net.Handle(new(name, who, password), now);
net.Starting();
Say("network", "Canon-Print", "secret");
Check(net.State == NetState.Starting && net.Password == "secret", "starting");
Say("on-air", "");
Check(net.State == NetState.On && net.Headline.StartsWith("Ready"), "on air");
Say("joined", "02:00:00:00:00:01");
Say("address", "02:00:00:00:00:01 192.168.77.11 ");
Say("printer", "02:00:00:00:00:01 192.168.77.11 Canon iP8700 series");
Say("address", "02:00:00:00:00:01 192.168.77.11 other name");
Say("joined", "02:00:00:00:00:02");
Say("address", "02:00:00:00:00:02 192.168.77.12 My phone");
Check(net.Devices.Count == 2 && net.Devices[0] is { IsPrinter: true, Name: "Canon iP8700 series", Ip: "192.168.77.11" }, "printer");
Check(net.Devices[1].Title == "My phone" && net.Headline.StartsWith("2 devices"), "phone");
Say("wps-open", "");
Check(net.ButtonWindowEnds == now.AddSeconds(120), "button window");
Say("wps-closed", "");
Check(net.ButtonWindowEnds == null && net.Message.Contains("Add a printer"), "nobody pressed");
Say("left", "02:00:00:00:00:02 it said goodbye");
Check(net.Devices.Count == 1 && net.Message == "My phone left the network.", "left");
var problems = new List<string>();
net.PrinterProblem += (name, problem) => problems.Add($"{name}: {problem}");
const string empty = "02:00:00:00:00:01 idle MarkerSupplyAttention 1570 PBK=100,GY=090,Y=070,BK=090,C=000,M=090 -";
Say("status", empty);
Check(net.Devices[0].Status is { State: "Ready", Problem: "Cyan ink is empty. Replace the tank.", Inks.Count: 6 } st
    && st.Inks[4] == new Ink("Cyan", 0, "") && st.Inks[0].Name == "Photo black", "ink");
Check(net.Devices[0].Detail == "192.168.77.11. Cyan ink is empty. Replace the tank.", "problem on the network page");
Say("left", "02:00:00:00:00:01 it said goodbye");
Say("joined", "02:00:00:00:00:01");
Say("status", empty);
Check(problems.SequenceEqual(new[] { "Canon iP8700 series: Cyan ink is empty. Replace the tank." }), "told once");
Say("printer", "02:00:00:00:00:01 192.168.77.11 Canon iP8700 series");
Check(net.Devices[0].Status != null, "state kept");
Say("status", "02:00:00:00:00:01 idle - - C=100 -");
Say("status", empty);
Check(problems.Count == 2, "told again after it was solved");
Say("status", "02:00:00:00:00:01 idle");
Check(net.Devices[0].Status!.Inks.Count == 6, "damaged status");
string Problem(string s) => CanonStatus.Parse(s)!.Problem;
Check(Problem("idle MarkerSupplyLow - C=020 -") == "" && Problem("idle None - - -") == "" && Problem("processing - NO - -") == "", "no problem");
Check(Problem("stopped AttentionRequired NO C=100 2103") is var size && size.StartsWith("The printer could not detect the paper size.") && !size.Contains("attention"), "paper size");
Check(Problem("stopped AttentionRequired NO C=100 1234") .Contains("code 1234."), "other code");
Check(CanonCodes.All.Count == 74 && CanonCodes.All.All(c => c.Length == 4), "all codes of the iP8700");
Check(CanonCodes.All.All(c => CanonCodes.Explain(c).Length <= 255), "fits a note by the clock");
Check(CanonCodes.Explain("6a80").StartsWith("Printer error.") && CanonCodes.Explain("1000").Contains("rear tray"), "right text");
Check(CanonStatus.Parse("notready AttentionRequired NO C=100 -")!.State == "Not ready", "not ready");
Check(Problem("stopped MarkerSupplyEmpty NO C=000 1688") == "Cyan ink is empty. Replace the tank.", "empty tank with its code");
Check(Problem("stopped MediaJam - C=020 -") == "The printer says: media jam.", "jam");
Check(Problem("stopped - - C=020 -").Contains("lights") && Problem("idle - - C=000,M=000,Y=0 -").StartsWith("Cyan, magenta and yellow ink"), "stopped, three empty");
Check(CanonStatus.Parse("- - - C=x,M=101,=,Y=5 -")!.Inks.Count == 1, "bad levels");
Say("printer", "damaged");
Say("address", "damaged");
Say("something new", "x");
Check(net.Devices.Count == 1, "unknown events change nothing");
Say("ended", "adapter");
Check(net.State == NetState.Problem && net.Devices.Count == 0 && net.Message.Contains("adapter"), "adapter gone");
net.Starting();
Say("ended", "stopped");
Check(net.State == NetState.Off && net.Message == "", "stopped");

// IPP
static byte[] Attribute(byte tag, string name, byte[] value) =>
    new[] { tag, (byte)0, (byte)name.Length }.Concat(Encoding.UTF8.GetBytes(name)).Append((byte)0).Append((byte)value.Length).Concat(value).ToArray();
static byte[] S(string s) => Encoding.UTF8.GetBytes(s);
var answer = new byte[] { 1, 1, 0, 0, 0, 0, 0, 1, 4 }
    .Concat(Attribute(0x41, "printer-info", S("Canon iP8700 series"))).Concat(Attribute(0x23, "printer-state", new byte[] { 0, 0, 0, 3 }))
    .Concat(Attribute(0x44, "printer-state-reasons", S("marker-supply-low-warning")))
    .Concat(Attribute(0x42, "marker-names", S("Gray"))).Concat(Attribute(0x42, "", S("Cyan")))
    .Concat(Attribute(0x21, "marker-levels", new byte[] { 0, 0, 0, 100 })).Concat(Attribute(0x21, "", new byte[] { 0, 0, 0, 10 }))
    .Append((byte)3).ToArray();
var info = Ipp.Read(answer);
Check(info is { Name: "Canon iP8700 series", State: "Ready. Ink is low", Inks.Count: 2 } && info.Inks[1].Level == 10, "ipp");
var random = new Random(5);
for (int i = 0; i < 100000; i++)
{
    var b = answer[..random.Next(answer.Length + 1)];
    for (int j = 0; j < 3 && b.Length > 0; j++)
        b[random.Next(b.Length)] = (byte)random.Next(256);
    Ipp.Read(b);
}
Check(Ipp.Read(S("<html>")) == null, "a web page is not a printer");
Check(Ipp.Question(IPAddress.Loopback)[^1] == 3, "question");

// The same over HTTP, from a stand-in for a printer on this PC
try
{
    var stand = new System.Net.Sockets.TcpListener(IPAddress.Loopback, 631);
    stand.Start();
    var served = Task.Run(async () =>
    {
        using var c = await stand.AcceptTcpClientAsync();
        var s = c.GetStream();
        var got = new byte[4096];
        int n = 0;
        for (var question = Ipp.Question(IPAddress.Loopback); n < question.Length || !got.AsSpan(0, n).EndsWith(question);)
            n += await s.ReadAsync(got.AsMemory(n));
        await s.WriteAsync(S($"HTTP/1.1 200 OK\r\nContent-Type: application/ipp\r\nContent-Length: {answer.Length}\r\n\r\n").Concat(answer).ToArray());
        return Encoding.ASCII.GetString(got, 0, 24);
    });
    var over = await Ipp.AskAsync(IPAddress.Loopback, default);
    Check(over?.Name == "Canon iP8700 series" && (await served).StartsWith("POST /ipp/print HTTP/1.1"), "ipp over http");
    stand.Stop();
    Check(await Ipp.AskAsync(IPAddress.Loopback, default) == null, "nobody there");
}
catch (System.Net.Sockets.SocketException)
{
    Console.WriteLine("skipped: port 631 is in use on this PC");
}

Check(PrinterFinder.AddressIn("EPSON_RAW_10.0.0.5")?.ToString() == "10.0.0.5" && PrinterFinder.AddressIn("USB001 8.8.8.8") == null, "address in a port");

// Where Windows sends prints, against where the printer is
var at = IPAddress.Parse("10.0.0.36");
var old = IPAddress.Parse("10.0.0.30");
PrintQueue Queue(string port, IPAddress? a = null, bool offline = false, string name = "Canon iP8700 series") => new(name, "Canon iP8700 series", port, a, offline);
QueueFix? Wrong(Connection c, params PrintQueue[] q) => PrintQueues.Check("Canon iP8700 series", at, new[] { at }, q, c);
Check(Wrong(Connection.Wifi, Queue("USB001")) is { NewQueue: "", Button: "Print over Wi-Fi" }, "still on usb");
Check(Wrong(Connection.Both, Queue("USB001"))?.NewQueue == "Canon iP8700 series (Wi-Fi)", "both: adds a second");
Check(Wrong(Connection.Both, Queue("USB001"), Queue("x", at, name: "Canon iP8700 series (Wi-Fi)")) == null, "both: there already");
Check(Wrong(Connection.Usb, Queue("USB001")) == null && Wrong(Connection.Wifi, Queue("x", at)) == null && Wrong(Connection.Wifi) == null, "nothing wrong");
Check(Wrong(Connection.Wifi, Queue("x", old))!.Problem.Contains("10.0.0.30") && Wrong(Connection.Wifi, Queue("x", at, true))!.Problem.Contains("offline"), "old address, offline");
Check(PrintQueues.Check("Canon iP8700 series", at, new[] { at, old }, new[] { Queue("x", old) }, Connection.Wifi) == null, "two of the same model");
Check(Wrong(Connection.Wifi, Queue("WSD-1"), Queue("USB001")) == null, "a port that finds the printer itself");
Check(PrintQueues.Check("EPSON ET-1", at, new[] { at }, new[] { Queue("USB001") }, Connection.Wifi) == null, "another model");
var lpr = PrintQueues.Script(Wrong(Connection.Wifi, Queue("USB001"))!, 515)!;
Check(lpr.Contains("-LprHostAddress '10.0.0.36'") && lpr.Contains("Set-Printer -Name 'Canon iP8700 series' -PortName 'PrinterWifi_10.0.0.36_515'") && lpr.Contains("-WorkOffline"), "lpr script");
Check(!PrintQueues.Script(Wrong(Connection.Wifi, Queue("x", at, true))!, 515)!.Contains("PrinterPort"), "offline: port stays");
Check(PrintQueues.Script(Wrong(Connection.Both, Queue("USB001"))!, 9100)!.Contains("Add-Printer -Name 'Canon iP8700 series (Wi-Fi)' -DriverName 'Canon iP8700 series'"), "second queue script");
Check(PrintQueues.Script(new(Queue("USB001", name: "a'; exit"), at, "", ""), 515)!.Contains("'a''; exit'"), "a quote stays text");
foreach (var c in "\"\\\u2019\n")
    Check(PrintQueues.Script(new(Queue("USB001", name: "a" + c), at, "", ""), 515) == null, "unsafe name");

// Search range: private addresses only
Check(PrinterFinder.ParseRange("10.0.0.x") == (10, 0, 0) && PrinterFinder.ParseRange(" 192.168.4 ") == (192, 168, 4), "range");
foreach (var bad in new[] { "", "8.8.8.x", "172.32.0.x", "10.0.0.0/8", "10.0.300.x", "x" })
    Check(PrinterFinder.ParseRange(bad) == null, "range " + bad);

// Settings
Check(Settings.NameProblem("Canon-Print") == null && Settings.NameProblem(" ") != null && Settings.NameProblem(new string('ä', 17)) != null, "names");

Console.WriteLine(failures == 0 ? "app: all passed" : $"app: {failures} failed");
return failures;
