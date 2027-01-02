// A compact character is self-contained. One bank belongs to one racer and is
// read only while verifying that racer. An older game receives ordinary files.
using System;
using System.Collections.Generic;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Runtime.Serialization.Json;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;

namespace Unlimited
{
    internal static class CompactRacers
    {
        internal const string Format = "ctr-unlimited-pack-v2";
        internal const string Bank = "models/shared.ctb";
        internal const string Detail = "models/detail.ctq";
        internal const int MaxModel = 32 * 1024 * 1024;
        internal const int MaxBank = 128 * 1024 * 1024;
        const string Marker = "CTR Unlimited character packs v2 (CTX2)";
        const string Program = "crash_team_racing_expanded.exe";
        const string High = "models/hi.ctr", Medium = "models/med.ctr";
        static readonly UTF8Encoding Utf8 = new UTF8Encoding(false, true);
        static readonly Regex Reference = new Regex(@"\A([ \t]*[A-Za-z0-9_]+[ \t]*=[ \t]*)" +
            @"(models/[a-zA-Z0-9_]+\.ctr|audio/[a-zA-Z0-9_-]{1,90}\.(?:xa|sfx))([ \t]*\r?)\z");
        static readonly Regex UsesHigh = new Regex(@"(?m)^[ \t]*med[ \t]*=[ \t]*models/hi\.ctr[ \t]*\r?$");

        static void Check(bool ok, string message)
        {
            if (!ok) throw new InvalidDataException(message);
        }

        // Never run a program from the selected folder. An unknown executable,
        // a data-only folder, and older versions always get the full v1 layout.
        internal static bool Supports(string root)
        {
            if (String.IsNullOrEmpty(root)) return false;
            foreach (string sub in new [] { "game", "", @"build-msvc-x86\Release", @"build-portable\Release" })
            {
                string file = Path.Combine(root, sub, Program);
                if (!File.Exists(file)) continue;
                try
                {
                    var buffer = new byte[65536 + Marker.Length];
                    using (var stream = new FileStream(file, FileMode.Open, FileAccess.Read, FileShare.ReadWrite))
                    {
                        if (stream.Length > 128L * 1024 * 1024) return false;
                        int keep = 0, n;
                        while ((n = stream.Read(buffer, keep, 65536)) > 0)
                        {
                            if (Encoding.ASCII.GetString(buffer, 0, n + keep).Contains(Marker)) return true;
                            int next = Math.Min(n + keep, Marker.Length - 1);
                            Buffer.BlockCopy(buffer, n + keep - next, buffer, 0, next);
                            keep = next;
                        }
                    }
                }
                catch (IOException) { }
                catch (UnauthorizedAccessException) { }
                return false;
            }
            return false;
        }

        static string Digest(byte[] data)
        {
            using (var sha = SHA256.Create()) return BitConverter.ToString(sha.ComputeHash(data)).Replace("-", "").ToLowerInvariant();
        }

        // ZipArchiveEntry.Length comes from the directory. Bound the actual
        // decompression separately, including when verifying with no destination.
        static byte[] Read(ZipArchiveEntry entry, Member member, int limit)
        {
            Check(member.bytes <= limit, "Oversized compact entry " + member.path);
            byte[] data = new byte[(int)member.bytes];
            using (var input = entry.Open())
            {
                for (int pos = 0; pos < data.Length;)
                {
                    int got = input.Read(data, pos, data.Length - pos);
                    Check(got > 0, "Truncated file " + member.path);
                    pos += got;
                }
                Check(input.ReadByte() == -1, "Extra bytes in " + member.path);
            }
            Check(Digest(data) == member.sha256, "Checksum failed for " + member.path);
            return data;
        }

        static uint Word(byte[] data, int offset)
        {
            Check(offset >= 0 && offset <= data.Length - 4, "Truncated texture data.");
            return (uint)(data[offset] | data[offset+1] << 8 | data[offset+2] << 16 | data[offset+3] << 24);
        }

        // Each detail row points to a complete page, never into its pixel data.
        // Use offsets, since two original poses can have the same short texture key.
        static HashSet<uint> PageIndex(byte[] data, int start, uint limit)
        {
            var pages = new HashSet<uint>();
            for (int at = start; at < data.Length;)
            {
                Check(at <= data.Length - 16 && pages.Count < 4096, "Invalid texture page directory.");
                uint key = Word(data, at), w = Word(data, at+4), h = Word(data, at+8), n = Word(data, at+12);
                Check(key != 0 && (key & ~0x7f9fffffu) == 0 && w > 0 && w <= limit && h > 0 && h <= limit &&
                      n == 4 * w * h && n <= data.Length - at - 16, "Invalid texture dimensions.");
                pages.Add((uint)at);
                at += 16 + (int)n;
            }
            return pages;
        }

        static void CheckDetail(byte[] data, byte[] bank, int top)
        {
            Check(data.Length >= 16 && Word(data, 0) == 0x31515443 && Word(data, 4) == data.Length &&
                  Word(data, 8) == top && Word(data, 12) <= 2048 && bank != null, "Incorrect model detail header.");
            int end = 16 + 20 * (int)Word(data, 12);
            Check(end <= data.Length, "Truncated model detail table.");
            var pages = PageIndex(bank, 8, top == 3 ? 2048u : top == 2 ? 512u : 256u);
            var extra = PageIndex(data, end, 512);
            var referenced = new HashSet<uint>();
            int row = 16;
            foreach (uint source in pages.OrderBy(n => n))
            {
                uint w = Word(bank, (int)source+4), h = Word(bank, (int)source+8);
                if (Math.Max(w, h) <= 256) continue;
                Check(row < end && Word(data, row) == source, "Missing or misplaced model detail row.");
                for (int index = 0; index < 2; index++)
                {
                    uint pos = Word(data, row+4+index*8), size = Word(data, row+8+index*8);
                    uint limit = index == 0 ? 256u : 512u;
                    if (Math.Max(w, h) <= limit)
                    {
                        Check(pos == 0 && size == 0, "Redundant texture level.");
                        continue;
                    }
                    uint width = w, height = h;
                    while (Math.Max(width, height) > limit)
                    {
                        width = (width+1)/2;
                        height = (height+1)/2;
                    }
                    Check(extra.Contains(pos) && size == 16 + width*height*4 &&
                          Word(data, (int)pos+4) == width && Word(data, (int)pos+8) == height,
                          "Invalid lower texture level.");
                    referenced.Add(pos);
                }
                row += 20;
            }
            Check(row == end && referenced.Count == extra.Count, "Unexpected model detail data.");
        }

        // Return the exact CTX1 bytes that the native model loader will see.
        static byte[] Restore(Member file, byte[] data, byte[] bank)
        {
            bool changed = file.originalBytes != 0 || file.originalSha256 != null;
            long map = data.Length < 8 ? data.Length : 4L + Word(data, 0);
            long at = map > data.Length - 4 ? data.Length : map + 4 + Word(data, (int)map);
            bool shared = at <= data.Length - 4 && Word(data, (int)at) == 0x32585443; // CTX2
            Check(changed == shared, "Unexpected texture layout in " + file.path);
            if (!shared) return data;
            Check(bank != null && file.originalBytes > at + 8 && file.originalBytes <= MaxModel &&
                  file.originalSha256 != null && file.originalSha256.Length == 64, "Invalid model metadata or missing texture bank.");
            int pos = (int)at + 8;
            uint count = Word(data, pos - 4);
            Check(count > 0 && count <= 256 && pos + count * 12 == data.Length, "Invalid texture list.");
            var restored = new byte[(int)file.originalBytes];
            Buffer.BlockCopy(data, 0, restored, 0, pos);
            restored[pos-5] = (byte)'1';
            for (int i = (int)at + 8; i < data.Length; i += 12)
            {
                uint key = Word(data, i), start = Word(data, i+4), bytes = Word(data, i+8);
                Check(key > 0 && key <= Int32.MaxValue && start >= 8 && start <= bank.Length &&
                      bytes > 16 && bytes <= bank.Length - start && bytes <= restored.Length - pos,
                      "Texture reference outside the bank.");
                int offset = (int)start;
                uint width = Word(bank, offset+4), height = Word(bank, offset+8);
                Check(Word(bank, offset) == key && width > 0 && width <= 2048 && height > 0 && height <= 2048 &&
                      Word(bank, offset+12) == bytes - 16 && width * height * 4 == bytes - 16,
                      "Invalid texture page in " + file.path);
                Buffer.BlockCopy(bank, offset, restored, pos, (int)bytes);
                pos += (int)bytes;
            }
            Check(pos == restored.Length && Digest(restored) == file.originalSha256,
                  "Restored model differs from the original " + file.path);
            return restored;
        }

        // Only the value of an existing local resource reference may change.
        // Reject new keys, missing files, chained aliases and case collisions.
        static Dictionary<string,string> Aliases(string ini, string previous, HashSet<string> files)
        {
            var names = new HashSet<string>(files, StringComparer.OrdinalIgnoreCase);
            var aliases = new Dictionary<string,string>(StringComparer.Ordinal);
            var current = ini.Split('\n');
            var original = previous == null ? current : previous.Split('\n');
            Check(current.Length == original.Length, "Invalid original character settings.");
            for (int i = 0; i < current.Length; i++)
            {
                var now = Reference.Match(current[i]);
                if (now.Success) Check(files.Contains(now.Groups[2].Value), "A referenced model or sound is missing.");
                if (current[i] == original[i]) continue;
                var old = Reference.Match(original[i]);
                Check(now.Success && old.Success && old.Groups[1].Value == now.Groups[1].Value &&
                      old.Groups[3].Value == now.Groups[3].Value, "Only model and sound paths can be shared.");
                string source = now.Groups[2].Value, target = old.Groups[2].Value;
                string assigned;
                Check((target == Medium && source == High) ||
                      (target.StartsWith("audio/", StringComparison.Ordinal) && source.StartsWith("audio/", StringComparison.Ordinal) &&
                       Path.GetExtension(source) == Path.GetExtension(target)), "Invalid alias type.");
                Check(PackReader.SafeCharacterPath(target) && (aliases.TryGetValue(target, out assigned)
                    ? assigned == source : names.Add(target)), "Conflicting character file aliases.");
                aliases[target] = source;
            }
            if (!files.Contains(Medium))
            {
                Check(UsesHigh.IsMatch(ini) && (aliases.ContainsKey(Medium) || names.Add(Medium)),
                      "Missing medium model without a high-model reference.");
                aliases[Medium] = High;
            }
            return aliases;
        }

        // Produce either representation without a second copy of the group on
        // disk. Raw and restored sizes have independent limits. Always verify
        // both representations even if the destination is a new game.
        internal static Pack Visit(Pack p, Dictionary<string,ZipArchiveEntry> archive, bool restore,
                                   Action<Member,byte[]> write, Action<int> progress)
        {
            var result = new List<Member>();
            long restored = 0, done = 0, total = p.files.Sum(x => x.bytes);
            Action<string,byte[],string> output = (path, data, hash) =>
            {
                restored += data.Length;
                Check(restored <= PackReader.MaxData && result.Count < 20000 && path.Length < 240,
                      "Expanded pack exceeds the file or byte limit.");
                var item = new Member {path = path, bytes = data.Length, sha256 = hash};
                result.Add(item);
                if (restore) write(item, data);
            };
            var byFolder = p.files.ToLookup(m => m.path.Split('/')[2]);
            foreach (var row in p.entries)
            {
                long start = restored;
                string prefix = "assets/characters/" + row.folder + "/";
                var files = byFolder[row.folder].ToDictionary(f => f.path.Substring(prefix.Length));
                var ini = files["character.ini"];
                byte[] rawIni = Read(archive[ini.path], ini, PackReader.MaxIni);
                string text = Utf8.GetString(rawIni);
                PackReader.CheckIni(text, row.id, ini.path);
                var aliases = Aliases(text, ini.legacyIni, new HashSet<string>(files.Keys, StringComparer.Ordinal));
                var copies = aliases.ToLookup(x => x.Value, x => x.Key);
                var originalIni = ini.legacyIni == null ? rawIni : Utf8.GetBytes(ini.legacyIni);
                Check(originalIni.Length <= PackReader.MaxIni, "Original character settings are too long.");
                byte[] bank = null;
                Member bankInfo;
                if (files.TryGetValue(Bank, out bankInfo))
                {
                    bank = Read(archive[bankInfo.path], bankInfo, MaxBank);
                    Check(bank.Length >= 8 && Word(bank, 0) == 0x31425443 && Word(bank, 4) == bank.Length &&
                          files.Values.Any(f => f.originalBytes != 0), "Invalid or unused texture bank.");
                }
                foreach (var part in files)
                {
                    Member m = part.Value;
                    bool model = part.Key.EndsWith(".ctr", StringComparison.Ordinal);
                    Check((m == ini || m.legacyIni == null) &&
                          (model || (m.originalBytes == 0 && m.originalSha256 == null)),
                          "Unexpected character metadata.");
                    bool detail = part.Key == Detail;
                    byte[] physical = m == ini ? rawIni : m == bankInfo ? bank :
                        Read(archive[m.path], m, detail ? MaxBank : MaxModel);
                    if (detail) CheckDetail(physical, bank, p.quality);
                    if (!restore) write(m, physical);
                    if (m != bankInfo && !detail)
                    {
                        byte[] full = m == ini ? originalIni : model ? Restore(m, physical, bank) : physical;
                        string hash = full == physical ? m.sha256 : model ? m.originalSha256 : Digest(full);
                        output(m.path, full, hash);
                        foreach (string alias in copies[part.Key]) output(prefix + alias, full, hash);
                    }
                    done += m.bytes;
                    progress((int)(100 * done / total));
                }
                Check(row.legacySize == restored - start || (row.legacySize == 0 && bank == null &&
                      aliases.Count == 0 && ini.legacyIni == null), "Incorrect uncompressed character size.");
            }
            return new Pack { format = PackReader.OriginalFormat, pack = p.pack, kind = p.kind, title = p.title,
                files = result.ToArray(), entries = p.entries.Select(r => new Record {
                    folder = r.folder, id = r.id, name = r.name, credit = r.credit }).ToArray() };
        }

        internal static void WriteOriginal(ZipArchive output, Pack pack,
                                           Dictionary<string,ZipArchiveEntry> files, Action<int> progress)
        {
            Action<string,byte[]> write = (name, data) =>
            {
                var entry = output.CreateEntry(name, CompressionLevel.Optimal);
                entry.LastWriteTime = new DateTimeOffset(1980,1,1,0,0,0,TimeSpan.Zero);
                using (var stream = entry.Open()) stream.Write(data, 0, data.Length);
            };
            var original = Visit(pack, files, true, (m, data) => write(m.path, data), progress);
            var serializer = new DataContractJsonSerializer(typeof(Pack),
                new DataContractJsonSerializerSettings { MaxItemsInObjectGraph = 120000 });
            using (var buffer = new MemoryStream())
            {
                serializer.WriteObject(buffer, original);
                Check(buffer.Length <= 6 * 1024 * 1024, "Original pack manifest is too long.");
                write("packs/" + pack.pack + ".json", buffer.ToArray());
            }
        }
    }
}
