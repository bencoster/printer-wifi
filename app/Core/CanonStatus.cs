// SPDX-License-Identifier: BSD-3-Clause
using System.Text.RegularExpressions;

namespace PrinterWifi.Core;

/// <summary>
/// What a Canon on the private network says about itself. Problem is empty when it can print.
/// </summary>
public sealed record CanonStatus(string State, string Problem, IReadOnlyList<Ink> Inks)
{
    public string Text => Problem.Length > 0 ? Problem : State;

    /// <summary>Takes the engine's five words: state, detail, warning codes, ink levels, support code.</summary>
    public static CanonStatus? Parse(string text)
    {
        var w = text.Split(' ');
        if (w.Length != 5)
            return null;
        var inks = new List<Ink>();
        foreach (var part in w[3].Split(','))
            if (part.Split('=') is [var code, var level] && int.TryParse(level, out var l) && l is >= 0 and <= 100)
                inks.Add(new(ColorName(code), l, ""));
        var state = w[0].ToLowerInvariant() switch
        {
            "idle" => "Ready",
            "processing" or "printing" => "Printing",
            "stopped" => "Stopped",
            "notready" => "Not ready",
            "-" => "Connected",
            var other => Words(other),
        };
        return new(state, ProblemOf(w[0].ToLowerInvariant(), w[1], w[4], inks), inks);
    }

    static string ProblemOf(string state, string detail, string code, List<Ink> inks)
    {
        var empty = inks.Where(i => i.Level == 0).Select(i => i.Name.ToLowerInvariant()).ToList();
        var said = new List<string>();
        if (empty.Count > 0)
        {
            var names = empty.Count == 1 ? empty[0] : string.Join(", ", empty.SkipLast(1)) + " and " + empty[^1];
            said.Add($"{char.ToUpperInvariant(names[0])}{names[1..]} ink is empty. Replace the tank.");
        }
        if (code != "-" && !(empty.Count > 0 && code is ("1600" or "1688")))
            said.Add(CanonCodes.Explain(code));
        // About ink, the levels say it better.
        else if (detail is not ("-" or "None" or "none") && !(detail.StartsWith("MarkerSupply") && (empty.Count > 0 || state != "stopped")))
            said.Add($"The printer says: {Words(detail).ToLowerInvariant()}.");
        else if (state == "stopped" && said.Count == 0)
            said.Add("The printer has stopped. Look at its lights.");
        return string.Join(" ", said);
    }

    /// <summary>"MediaJam" to "Media jam".</summary>
    static string Words(string s)
    {
        s = Regex.Replace(s.Replace('_', ' '), "(?<=[a-z])(?=[A-Z])", " ").ToLowerInvariant();
        return s.Length > 0 ? char.ToUpperInvariant(s[0]) + s[1..] : s;
    }

    static string ColorName(string code) => code switch
    {
        "C" => "Cyan", "M" => "Magenta", "Y" => "Yellow", "BK" => "Black", "GY" => "Grey",
        "PBK" => "Photo black", "PGBK" => "Pigment black", _ => code,
    };
}
