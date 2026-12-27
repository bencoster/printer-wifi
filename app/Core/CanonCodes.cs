// SPDX-License-Identifier: BSD-3-Clause
namespace PrinterWifi.Core;

/// <summary>
/// What to do about each support code that Canon lists for the iP8700 series, in our own words.
/// https://ij.manual.canon/ij/webmanual/ErrorCode/iP8700%20series/EN/ERR/err_contents0100.html
/// Other Canon printers share many of them.
/// </summary>
public static class CanonCodes
{
    const string Go = " Then press the printer's Resume/Cancel button.";
    const string Tray = "Keep the disc tray guide as it is while printing.";

    static readonly (string Codes, string Text)[] list =
    {
        ("1000", "There is no paper in the rear tray. Load some." + Go),
        ("1001", "The disc tray is missing. Attach the one that came with the printer." + Go),
        ("1002", "There is no printable disc on the disc tray. Put one on and attach the tray." + Go),
        ("1200", "The top cover is open. Close it and wait a moment."),
        ("1250", "The front cover is closed. Open it, and printing goes on."),
        ("1300", "Paper is jammed. Pull it out slowly and load it again." + Go),
        ("1401 1403 1405", "The print head may be damaged. Contact Canon's service."),
        ("1410 1411 1412 1413 1414 1415", "An ink tank is not recognised. Open the top cover and replace the tank whose lamp is off."),
        ("1600", "An ink tank is nearly empty. Its lamp flashes. Replace it soon."),
        ("1660", "An ink tank is missing. Install it."),
        ("1680", "An ink tank is in the wrong place. Check each tank's position."),
        ("1681", "Two ink tanks have the same colour. Check each tank's position."),
        ("1683", "The ink level cannot be read. Replace the tank whose lamp flashes, and close the cover."),
        ("1684", "An ink tank is not recognised. Check that it fits this printer and is pushed in."),
        ("1688", "An ink tank is empty. Replace it. Printing without ink can damage the printer."),
        ("1700 1701", "The ink absorber is almost full. Press Resume/Cancel to go on, and contact Canon's service soon."),
        ("1830", "Printing on the disc took too long to start. Press the printer's Resume/Cancel button and try again."),
        ("1850", "The disc tray guide is closed. Open it and attach the tray." + Go),
        ("1851 1857", "The disc tray guide is open. Close it." + Go),
        ("1855", "The disc tray guide was closed during printing. Open it." + Go + " " + Tray),
        ("1856", "The disc tray guide was opened during printing. Close it." + Go + " " + Tray),
        ("1858", "The disc tray guide is open. Close it and the top cover." + Go),
        ("2100 2101", "The paper is not the size chosen for this print. Load that size, or cancel and choose the size that is loaded." + Go),
        ("2102", "The paper went in off-centre. Load it in the middle of the rear tray, with the guides against both edges."),
        ("2103", "The printer could not detect the paper size. Put the paper in straight, press Resume/Cancel and print again. If it stays, turn off paper width detection in the Canon driver."),
        ("2500", "Aligning the print head failed. Check the nozzles, then align again on plain A4 or Letter paper, away from bright light."),
        ("4100", "This cannot be printed. It needs genuine Canon ink tanks in all places."),
        ("4103", "The printer cannot print with these settings. Press Resume/Cancel, change the settings and print again."),
        ("5100", "Something blocks the ink tanks' holder. Cancel, switch off, remove jammed paper or packing material and switch on. If it comes back, contact Canon's service."),
        ("5101", "Printer error. Remove any packing material, then switch off and on. If it comes back, contact Canon's service."),
        ("6001", "Printer error. Open the front cover if it is closed. Switch off, unplug, plug in and switch on. If it comes back, contact Canon's service."),
        ("5B00 5B01", "The printer needs repair. Contact Canon's service."),
        ("B200", "The printer needs repair. Switch it off, unplug it and contact Canon's service."),
        ("5200 5400 5700 5C00 5C20 6000 6500 6502 6800 6801 6900 6901 6902 6910 6911 6930 6931 6932 6933 "
            + "6940 6941 6942 6943 6944 6945 6946 6A80 6A81 6A90 C000",
            "Printer error. Switch off, unplug, wait a moment, plug in and switch on. If it comes back, contact Canon's service."),
    };

    static readonly Dictionary<string, string> texts =
        list.SelectMany(l => l.Codes.Split(' ').Select(c => (c, l.Text))).ToDictionary(x => x.c, x => x.Text);

    public static IReadOnlyCollection<string> All => texts.Keys;

    public static string Explain(string code) => texts.TryGetValue(code.ToUpperInvariant(), out var t)
        ? $"{t} (Canon code {code})"
        : $"The printer has stopped with Canon support code {code}. Canon's website explains it.";
}
