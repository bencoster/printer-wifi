// SPDX-License-Identifier: BSD-3-Clause
using System.Text;

namespace PrinterWifi.Core;

/// <summary>QR codes (ISO/IEC 18004): bytes, error correction M, versions 1 to 10.</summary>
public sealed class QrCode
{
    static readonly int[] Total = { 26, 44, 70, 100, 134, 172, 196, 242, 292, 346 };
    static readonly int[] EccPerBlock = { 10, 16, 26, 18, 24, 16, 18, 22, 22, 26 };
    static readonly int[] Blocks = { 1, 1, 1, 2, 2, 4, 4, 4, 5, 5 };
    static readonly int[][] Align =
    {
        Array.Empty<int>(), new[] { 6, 18 }, new[] { 6, 22 }, new[] { 6, 26 }, new[] { 6, 30 }, new[] { 6, 34 },
        new[] { 6, 22, 38 }, new[] { 6, 24, 42 }, new[] { 6, 26, 46 }, new[] { 6, 28, 50 },
    };

    readonly bool[,] dark, fixedCell;
    public int Size { get; }
    public int Version { get; }
    public bool this[int x, int y] => dark[y, x];

    /// <summary>The text a phone's camera understands as "join this Wi-Fi".</summary>
    public static string WifiText(string name, string password)
    {
        static string Escape(string s) =>
            string.Concat(s.Select(c => "\\;,:\"".Contains(c) ? "\\" + c : c.ToString()));
        return $"WIFI:T:WPA;S:{Escape(name)};P:{Escape(password)};;";
    }

    public QrCode(string text)
    {
        var bytes = Encoding.UTF8.GetBytes(text);
        for (Version = 1; Version <= 10 && bytes.Length > Capacity(Version); Version++) { }
        if (Version > 10)
            throw new ArgumentException("Too long for this QR code.");
        Size = 17 + 4 * Version;
        dark = new bool[Size, Size];
        fixedCell = new bool[Size, Size];
        DrawPatterns();
        PlaceData(Interleave(Encode(bytes)));

        int best = 0, lowest = int.MaxValue;
        for (int mask = 0; mask < 8; mask++)
        {
            Apply(mask);
            DrawFormat(mask);
            int p = Penalty();
            if (p < lowest)
                (best, lowest) = (mask, p);
            Apply(mask);            // applying it again undoes it
        }
        Apply(best);
        DrawFormat(best);
    }

    static int DataBytes(int v) => Total[v - 1] - EccPerBlock[v - 1] * Blocks[v - 1];
    static int Capacity(int v) => DataBytes(v) - (v < 10 ? 2 : 3);

    byte[] Encode(byte[] bytes)
    {
        var bits = new List<bool>();
        void Add(int value, int count)
        {
            for (int i = count - 1; i >= 0; i--)
                bits.Add((value >> i & 1) != 0);
        }
        Add(4, 4);
        Add(bytes.Length, Version < 10 ? 8 : 16);
        foreach (var b in bytes)
            Add(b, 8);
        int room = DataBytes(Version) * 8;
        Add(0, Math.Min(4, room - bits.Count));
        while (bits.Count % 8 != 0)
            bits.Add(false);
        for (int pad = 0xec; bits.Count < room; pad ^= 0xec ^ 0x11)
            Add(pad, 8);
        var data = new byte[room / 8];
        for (int i = 0; i < room; i++)
            if (bits[i])
                data[i / 8] |= (byte)(0x80 >> i % 8);
        return data;
    }

    byte[] Interleave(byte[] data)
    {
        int n = Blocks[Version - 1], ecc = EccPerBlock[Version - 1], shorter = data.Length / n;
        int longOnes = data.Length % n, at = 0;
        var parts = new byte[n][];
        var checks = new byte[n][];
        for (int i = 0; i < n; i++)
        {
            int len = shorter + (i >= n - longOnes ? 1 : 0);
            parts[i] = data[at..(at + len)];
            checks[i] = ReedSolomon(parts[i], ecc);
            at += len;
        }
        var all = new List<byte>();
        for (int i = 0; i <= shorter; i++)
            all.AddRange(parts.Where(p => i < p.Length).Select(p => p[i]));
        for (int i = 0; i < ecc; i++)
            all.AddRange(checks.Select(c => c[i]));
        return all.ToArray();
    }

    static int Multiply(int a, int b)
    {
        int r = 0;
        for (; b != 0; b >>= 1)
        {
            if ((b & 1) != 0)
                r ^= a;
            a <<= 1;
            if (a > 255)
                a ^= 0x11d;
        }
        return r;
    }

    static byte[] ReedSolomon(byte[] data, int count)
    {
        var generator = new int[count];
        generator[count - 1] = 1;
        for (int i = 0, root = 1; i < count; i++, root = Multiply(root, 2))
            for (int j = 0; j < count; j++)
                generator[j] = Multiply(generator[j], root) ^ (j + 1 < count ? generator[j + 1] : 0);
        var rest = new byte[count];
        foreach (var b in data)
        {
            int f = b ^ rest[0];
            Array.Copy(rest, 1, rest, 0, count - 1);
            rest[count - 1] = 0;
            for (int j = 0; j < count; j++)
                rest[j] ^= (byte)Multiply(generator[j], f);
        }
        return rest;
    }

    void Set(int x, int y, bool on)
    {
        dark[y, x] = on;
        fixedCell[y, x] = true;
    }

    void DrawPatterns()
    {
        for (int i = 0; i < Size; i++)
        {
            Set(6, i, i % 2 == 0);
            Set(i, 6, i % 2 == 0);
        }
        foreach (var (cx, cy) in new[] { (3, 3), (Size - 4, 3), (3, Size - 4) })
            for (int dy = -4; dy <= 4; dy++)
                for (int dx = -4; dx <= 4; dx++)
                {
                    int x = cx + dx, y = cy + dy, ring = Math.Max(Math.Abs(dx), Math.Abs(dy));
                    if (x >= 0 && x < Size && y >= 0 && y < Size)
                        Set(x, y, ring != 2 && ring != 4);
                }
        var a = Align[Version - 1];
        foreach (int cx in a)
            foreach (int cy in a)
                if (!(cx == 6 && cy == 6 || cx == 6 && cy == a[^1] || cx == a[^1] && cy == 6))
                    for (int dy = -2; dy <= 2; dy++)
                        for (int dx = -2; dx <= 2; dx++)
                            Set(cx + dx, cy + dy, Math.Max(Math.Abs(dx), Math.Abs(dy)) != 1);
        DrawFormat(0);
        if (Version < 7)
            return;
        int rest = Version;
        for (int i = 0; i < 12; i++)
            rest = rest << 1 ^ (rest >> 11) * 0x1f25;
        int info = Version << 12 | rest;
        for (int i = 0; i < 18; i++)
        {
            bool on = (info >> i & 1) != 0;
            Set(Size - 11 + i % 3, i / 3, on);
            Set(i / 3, Size - 11 + i % 3, on);
        }
    }

    void DrawFormat(int mask)
    {
        int rest = mask;                    // level M is 00
        for (int i = 0; i < 10; i++)
            rest = rest << 1 ^ (rest >> 9) * 0x537;
        int info = (mask << 10 | rest) ^ 0x5412;
        bool Bit(int i) => (info >> i & 1) != 0;
        for (int i = 0; i <= 5; i++)
            Set(8, i, Bit(i));
        Set(8, 7, Bit(6));
        Set(8, 8, Bit(7));
        Set(7, 8, Bit(8));
        for (int i = 9; i < 15; i++)
            Set(14 - i, 8, Bit(i));
        for (int i = 0; i < 8; i++)
            Set(Size - 1 - i, 8, Bit(i));
        for (int i = 8; i < 15; i++)
            Set(8, Size - 15 + i, Bit(i));
        Set(8, Size - 8, true);
    }

    void PlaceData(byte[] all)
    {
        int i = 0;
        for (int right = Size - 1; right >= 1; right -= 2)
        {
            if (right == 6)
                right = 5;
            for (int step = 0; step < Size; step++)
                for (int j = 0; j < 2; j++)
                {
                    int x = right - j, y = (right + 1 & 2) == 0 ? Size - 1 - step : step;
                    if (fixedCell[y, x])
                        continue;
                    dark[y, x] = i < all.Length * 8 && (all[i / 8] >> 7 - i % 8 & 1) != 0;
                    i++;
                }
        }
    }

    void Apply(int mask)
    {
        for (int y = 0; y < Size; y++)
            for (int x = 0; x < Size; x++)
                dark[y, x] ^= !fixedCell[y, x] && mask switch
                {
                    0 => (x + y) % 2 == 0,
                    1 => y % 2 == 0,
                    2 => x % 3 == 0,
                    3 => (x + y) % 3 == 0,
                    4 => (x / 3 + y / 2) % 2 == 0,
                    5 => x * y % 2 + x * y % 3 == 0,
                    6 => (x * y % 2 + x * y % 3) % 2 == 0,
                    _ => ((x + y) % 2 + x * y % 3) % 2 == 0,
                };
    }

    int Penalty()
    {
        int sum = 0, count = 0;
        foreach (bool across in new[] { true, false })
            for (int a = 0; a < Size; a++)
            {
                int run = 0, window = 0;
                for (int b = 0; b < Size; b++)
                {
                    bool on = across ? dark[a, b] : dark[b, a];
                    run = b > 0 && on == (window & 1) > 0 ? run + 1 : 1;
                    window = (window << 1 | (on ? 1 : 0)) & 0x7ff;
                    if (run == 5)
                        sum += 3;
                    else if (run > 5)
                        sum++;
                    if (b >= 10 && window is 0x5d0 or 0x05d)
                        sum += 40;
                }
            }
        for (int y = 0; y < Size; y++)
            for (int x = 0; x < Size; x++)
            {
                count += dark[y, x] ? 1 : 0;
                if (x > 0 && y > 0 && dark[y, x] == dark[y, x - 1] && dark[y, x] == dark[y - 1, x] && dark[y, x] == dark[y - 1, x - 1])
                    sum += 3;
            }
        return sum + Math.Abs(count * 20 - Size * Size * 10) / (Size * Size) * 10;
    }
}
