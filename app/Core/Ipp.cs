// SPDX-License-Identifier: BSD-3-Clause
using System.Buffers.Binary;
using System.Net;
using System.Text;

namespace PrinterWifi.Core;

public sealed record Ink(string Name, int Level, string Color);
public sealed record PrinterInfo(string Name, string State, IReadOnlyList<Ink> Inks);

/// <summary>Asks a printer how it is, over IPP (RFC 8010). It only reads; nothing is printed.</summary>
public static class Ipp
{
    static readonly HttpClient Http = new(new SocketsHttpHandler
    {
        ConnectTimeout = TimeSpan.FromSeconds(2), AllowAutoRedirect = false, UseProxy = false, UseCookies = false,
    }) { Timeout = TimeSpan.FromSeconds(6), MaxResponseContentBufferSize = 1 << 20 };

    public static async Task<PrinterInfo?> AskAsync(IPAddress ip, CancellationToken stop)
    {
        try
        {
            using var body = new ByteArrayContent(Question(ip));
            body.Headers.ContentType = new("application/ipp");
            using var reply = await Http.PostAsync($"http://{ip}:631/ipp/print", body, stop);
            return reply.IsSuccessStatusCode ? Read(await reply.Content.ReadAsByteArrayAsync(stop)) : null;
        }
        catch (Exception e) when (e is HttpRequestException or OperationCanceledException or IOException)
        {
            stop.ThrowIfCancellationRequested();
            return null;
        }
    }

    public static byte[] Question(IPAddress ip)
    {
        var o = new MemoryStream();
        o.Write(new byte[] { 1, 1, 0, 0x0b, 0, 0, 0, 1, 1 });
        void Add(byte tag, string name, string value)
        {
            o.WriteByte(tag);
            foreach (var s in new[] { name, value })
            {
                var b = Encoding.UTF8.GetBytes(s);
                o.WriteByte((byte)(b.Length >> 8));
                o.WriteByte((byte)b.Length);
                o.Write(b);
            }
        }
        Add(0x47, "attributes-charset", "utf-8");
        Add(0x48, "attributes-natural-language", "en");
        Add(0x45, "printer-uri", $"ipp://{ip}/ipp/print");
        var wanted = new[] { "printer-info", "printer-make-and-model", "printer-state", "printer-state-reasons", "marker-names", "marker-levels", "marker-colors" };
        for (int i = 0; i < wanted.Length; i++)
            Add(0x44, i == 0 ? "requested-attributes" : "", wanted[i]);
        o.WriteByte(3);
        return o.ToArray();
    }

    /// <summary>Null if this is not a printer's answer. Never throws on damaged data.</summary>
    public static PrinterInfo? Read(ReadOnlySpan<byte> d)
    {
        if (d.Length < 9 || BinaryPrimitives.ReadUInt16BigEndian(d[2..]) > 0x00ff)
            return null;
        var all = new Dictionary<string, List<string>>();
        var last = "";
        int at = 8;
        while (at < d.Length && d[at] != 3)
        {
            byte tag = d[at++];
            if (tag < 0x10)
                continue;
            if (!Take(d, ref at, out var name) || !Take(d, ref at, out var value))
                return null;
            if (name.Length > 0)
                all[last = Encoding.UTF8.GetString(name)] = new();
            if (last.Length > 0)
                all[last].Add(tag is 0x21 or 0x23 && value.Length == 4
                    ? BinaryPrimitives.ReadInt32BigEndian(value).ToString()
                    : new string(Encoding.UTF8.GetString(value).Where(c => !char.IsControl(c)).ToArray()));
        }
        List<string> Get(string k) => all.TryGetValue(k, out var v) ? v : new();
        var title = Get("printer-info").Concat(Get("printer-make-and-model")).FirstOrDefault(s => s.Length > 0);
        if (title == null)
            return null;
        var (names, levels, colors) = (Get("marker-names"), Get("marker-levels"), Get("marker-colors"));
        var inks = new List<Ink>();
        for (int i = 0; i < Math.Min(names.Count, levels.Count); i++)
            if (int.TryParse(levels[i], out int level) && level is >= 0 and <= 100)
                inks.Add(new(names[i], level, i < colors.Count ? colors[i] : ""));
        return new(title, Describe(Get("printer-state").FirstOrDefault(), Get("printer-state-reasons")), inks);
    }

    static bool Take(ReadOnlySpan<byte> d, ref int at, out ReadOnlySpan<byte> field)
    {
        field = default;
        if (at + 2 > d.Length)
            return false;
        int n = BinaryPrimitives.ReadUInt16BigEndian(d[at..]);
        at += 2;
        if (n > d.Length - at)
            return false;
        field = d.Slice(at, n);
        at += n;
        return true;
    }

    static string Describe(string? state, List<string> reasons)
    {
        var known = new (string Key, string Text)[]
        {
            ("media-empty", "Out of paper"), ("media-needed", "Out of paper"), ("media-jam", "Paper jam"),
            ("cover-open", "Cover open"), ("door-open", "Cover open"), ("marker-supply-empty", "An ink tank is empty"),
            ("marker-supply-low", "Ink is low"),
        };
        var why = known.Where(k => reasons.Any(r => r.StartsWith(k.Key))).Select(k => k.Text).Distinct().ToList();
        var now = state switch { "3" => "Ready", "4" => "Printing", "5" => "Stopped", _ => "Answers" };
        return why.Count == 0 ? now : $"{now}. {string.Join(". ", why)}";
    }
}
