// Data-only pack installer for the Windows build. Uses the in-box .NET Framework.
// Keep the manifest, allowed paths and required resources in sync with make_packs.py.
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Drawing;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Runtime.Serialization;
using System.Runtime.Serialization.Json;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;
using System.Windows.Forms;

namespace Unlimited
{
    [DataContract] internal sealed class Pack
    {
        [DataMember] public string format { get; set; }
        [DataMember] public string pack { get; set; }
        [DataMember] public string kind { get; set; }
        [DataMember] public string title { get; set; }
        [DataMember] public Record[] entries { get; set; }
        [DataMember] public Member[] files { get; set; }
    }
    [DataContract] internal sealed class Record
    {
        [DataMember] public string folder { get; set; }
        [DataMember] public string id { get; set; }
    }
    [DataContract] internal sealed class Member
    {
        [DataMember] public string path { get; set; }
        [DataMember] public string sha256 { get; set; }
        [DataMember] public long bytes { get; set; }
    }

    internal static class PackReader
    {
        const long MaxData = 4L * 1024 * 1024 * 1024;
        const int MaxMember = 512 * 1024 * 1024;
        const int MaxIni = 128 * 1024;
        static readonly Regex Safe = new Regex(@"\A[A-Za-z0-9][A-Za-z0-9_-]{0,89}\z");
        static readonly Regex Device = new Regex(@"\A(?:aux|con|prn|nul|com[0-9]|lpt[0-9])(?:\.|\z)",
            RegexOptions.IgnoreCase | RegexOptions.CultureInvariant);
        static readonly Regex Character = new Regex(@"\A(?:character\.ini|icon/(?:pixels|palette)\.bin|" +
            @"models/(?:hi|med|low|podium_(?:win|lose)(?:_2)?|twin)\.ctr|audio/[A-Za-z0-9_-]{1,90}\.(?:xa|sfx))\z");
        static readonly Regex Track = new Regex(@"\A(?:track\.(?:ini|lev|vrm|ctv|rai)|preview\.jpg)\z");
        static readonly Regex Identity = new Regex(@"(?im)^[ \t]*id[ \t]*=[ \t]*([A-Za-z0-9_:.-]{1,96})[ \t]*\r?$");
        static readonly StringComparer IgnoreCase = StringComparer.OrdinalIgnoreCase;
        static readonly string[] CharacterFiles = { "character.ini", "icon/pixels.bin", "icon/palette.bin",
                                                    "models/hi.ctr", "models/med.ctr" };
        static readonly string[] TrackFiles = { "track.ini", "track.lev", "track.vrm" };

        static void Require(bool valid, string help)
        {
            if (!valid) throw new InvalidDataException(help);
        }

        internal static bool IsGame(string root)
        {
            return File.Exists(Path.Combine(root, "assets", "ctr-u.bin")) ||
                   File.Exists(Path.Combine(root, "assets", "BIGFILE.BIG"));
        }

        // Match the executable's search order, including the source tree above a Release build.
        internal static string GameRoot()
        {
            DirectoryInfo dir = new DirectoryInfo(AppDomain.CurrentDomain.BaseDirectory);
            for (int i = 0; i < 3 && dir != null; i++, dir = dir.Parent)
                if (IsGame(dir.FullName)) return dir.FullName;
            return null;
        }

        static void Plain(string path)
        {
            Require((File.GetAttributes(path) & FileAttributes.ReparsePoint) == 0,
                    "This folder contains a link. Install in an ordinary game folder.");
        }

        static Pack Manifest(ZipArchive zip, out string manifestPath)
        {
            Require(zip.Entries.Count >= 4 && zip.Entries.Count <= 20001, "Unexpected pack size.");
            var list = zip.Entries.Where(z => z.FullName.StartsWith("packs/", StringComparison.Ordinal)).ToList();
            Require(list.Count == 1 && list[0].Length > 0 && list[0].Length <= 6 * 1024 * 1024,
                    "Select an Unlimited pack ZIP that contains its manifest.");
            var serializer = new DataContractJsonSerializer(typeof(Pack),
                new DataContractJsonSerializerSettings { MaxItemsInObjectGraph = 120000 });
            Pack p;
            using (var reader = list[0].Open()) p = (Pack)serializer.ReadObject(reader);
            manifestPath = list[0].FullName;
            Require(p != null && p.format == "ctr-unlimited-pack-v1" &&
                    (p.kind == "characters" || p.kind == "tracks") && p.pack != null &&
                    p.pack.StartsWith(p.kind + "-", StringComparison.Ordinal) &&
                    Safe.IsMatch(p.pack.Substring(p.kind.Length + 1)) &&
                    manifestPath == "packs/" + p.pack + ".json", "Unrecognized pack format or name.");
            Require(p.entries != null && p.entries.Length > 0 && p.entries.Length <= 1000 &&
                    p.files != null && p.files.Length + 1 == zip.Entries.Count, "Incomplete manifest.");
            return p;
        }

        static Dictionary<string, ZipArchiveEntry> Check(Pack p, ZipArchive zip, string manifest)
        {
            bool characters = p.kind == "characters";
            var required = characters ? CharacterFiles : TrackFiles;
            var layout = characters ? Character : Track;
            var folders = new HashSet<string>(IgnoreCase);
            var ids = new HashSet<string>(IgnoreCase);
            var names = new HashSet<string>(IgnoreCase);
            var members = new Dictionary<string, ZipArchiveEntry>(StringComparer.Ordinal);
            foreach (var item in zip.Entries)
            {
                Require(names.Add(item.FullName) && item.FullName.Length < 240 &&
                        (item.ExternalAttributes & 0xf0000000L) != 0xa0000000L &&
                        (item.ExternalAttributes & (int)FileAttributes.ReparsePoint) == 0,
                        "Duplicate, linked or oversized entry.");
                if (item.FullName != manifest) members.Add(item.FullName, item);
            }
            string prefix = "assets/" + p.kind + "/";
            foreach (Record row in p.entries)
            {
                Require(row != null && row.folder != null && Safe.IsMatch(row.folder) &&
                        !Device.IsMatch(row.folder) && folders.Add(row.folder) && row.id != null &&
                        Regex.IsMatch(row.id, @"\A[A-Za-z0-9_:.-]{1,96}\z") && ids.Add(row.id),
                        "Invalid or duplicate content identity.");
                foreach (string file in required)
                    Require(members.ContainsKey(prefix + row.folder + "/" + file), "Missing " + file + ".");
            }
            var exact = new HashSet<string>(p.entries.Select(x => x.folder), StringComparer.Ordinal);
            var described = new HashSet<string>(StringComparer.Ordinal);
            long total = 0;
            foreach (Member m in p.files)
            {
                Require(m != null && m.path != null && described.Add(m.path) &&
                        members.ContainsKey(m.path) && m.path.StartsWith(prefix, StringComparison.Ordinal) &&
                        m.sha256 != null && Regex.IsMatch(m.sha256, @"\A[a-f0-9]{64}\z"),
                        "Unexpected file or missing checksum.");
                string[] parts = m.path.Substring(prefix.Length).Split(new char[] {'/'}, 2);
                Require(parts.Length == 2 && exact.Contains(parts[0]) && layout.IsMatch(parts[1]) &&
                        !parts[1].Split('/').Any(x => Device.IsMatch(x)), "File outside the data layout.");
                Require(m.bytes > 0 && m.bytes <= MaxMember && members[m.path].Length == m.bytes &&
                        (!m.path.EndsWith(".ini", StringComparison.Ordinal) || m.bytes <= MaxIni),
                        "Missing or oversized file.");
                total += m.bytes;
            }
            Require(total <= MaxData, "Pack exceeds the 4 GiB installed limit.");
            return members;
        }

        static string Hex(byte[] hash)
        {
            return BitConverter.ToString(hash).Replace("-", "").ToLowerInvariant();
        }

        static void ReadMember(ZipArchiveEntry entry, Member m, string target, byte[] buffer, string wantedId)
        {
            using (var sha = SHA256.Create())
            using (var source = entry.Open())
            using (var ini = wantedId == null ? null : new MemoryStream())
            using (Stream dest = target == null ? Stream.Null :
                   (Stream)new FileStream(target, FileMode.CreateNew, FileAccess.Write, FileShare.None))
            {
                long size = 0;
                int n;
                while ((n = source.Read(buffer, 0, buffer.Length)) > 0)
                {
                    size += n;
                    Require(size <= m.bytes, "Entry is larger than advertised.");
                    sha.TransformBlock(buffer, 0, n, buffer, 0);
                    dest.Write(buffer, 0, n);
                    if (ini != null) ini.Write(buffer, 0, n);
                }
                sha.TransformFinalBlock(buffer, 0, 0);
                Require(size == m.bytes && Hex(sha.Hash) == m.sha256, "Checksum failed for " + m.path + ".");
                if (ini != null)
                {
                    string text = new UTF8Encoding(false, true).GetString(ini.ToArray()).TrimStart('\ufeff');
                    var found = Identity.Matches(text);
                    Require(found.Count == 1 && found[0].Groups[1].Value == wantedId &&
                            text.IndexOf('\0') < 0 && !Regex.IsMatch(text, @"(?:[.][.][\\/]|[a-zA-Z]:[\\/]|\\|=[ \t]*/)"),
                            "Unexpected identity or external path in " + m.path + ".");
                }
            }
        }

        static void CheckExisting(string parent, Pack p, HashSet<string> same)
        {
            Plain(parent);
            var ids = new Dictionary<string, string>(IgnoreCase);
            string ini = p.kind == "characters" ? "character.ini" : "track.ini";
            foreach (var dir in Directory.EnumerateDirectories(parent))
            {
                Plain(dir);
                string path = Path.Combine(dir, ini);
                if (!File.Exists(path)) continue;
                Plain(path);
                Require(new FileInfo(path).Length <= MaxIni, "Unusually large installed " + ini + ".");
                var match = Identity.Match(File.ReadAllText(path));
                if (match.Success) ids[match.Groups[1].Value] = Path.GetFileName(dir);
            }
            foreach (var row in p.entries)
            {
                string dest = Path.Combine(parent, row.folder);
                string other;
                Require(!ids.TryGetValue(row.id, out other) || IgnoreCase.Equals(other, row.folder),
                        "The same content already exists in " + other + ". Move it out before installing.");
                if (!Directory.Exists(dest) && !File.Exists(dest)) continue;
                const string message = " already exists with different files. Move it outside assets to keep a backup first.";
                Require(Directory.Exists(dest), row.folder + message);
                string prefix = "assets/" + p.kind + "/" + row.folder + "/";
                foreach (var m in p.files.Where(m => m.path.StartsWith(prefix, StringComparison.Ordinal)))
                {
                    string relative = m.path.Substring(prefix.Length);
                    string path = Path.Combine(dest, relative);
                    Require(File.Exists(path), row.folder + message);
                    Plain(Path.GetDirectoryName(path));
                    Plain(path);
                    using (var file = File.OpenRead(path))
                    using (var sha = SHA256.Create())
                        Require(file.Length == m.bytes && Hex(sha.ComputeHash(file)) == m.sha256, row.folder + message);
                }
                same.Add(row.folder);
            }
        }

        // Verify all members before exposing any content to the game. Only move complete
        // directories, never merge files with existing content or overwrite a user edit.
        internal static string Apply(string zipPath, string root, Action<int> progress)
        {
            using (var zip = ZipFile.OpenRead(zipPath))
            {
                string description;
                Pack p = Manifest(zip, out description);
                var members = Check(p, zip, description);
                var ids = p.entries.ToDictionary(x => x.folder, x => x.id);
                string stage = null, parent = null;
                var same = new HashSet<string>(IgnoreCase);
                var moved = new List<string>();
                var buffer = new byte[128 * 1024];
                long bytes = 0, total = p.files.Sum(x => x.bytes);
                int shown = -1;
                try
                {
                    if (root != null)
                    {
                        root = Path.GetFullPath(root);
                        Require(IsGame(root), "Place your own NTSC-U disc image in assets\\ctr-u.bin first.");
                        string assets = Path.Combine(root, "assets");
                        Plain(root);
                        Plain(assets);
                        parent = Directory.CreateDirectory(Path.Combine(assets, p.kind)).FullName;
                        CheckExisting(parent, p, same);
                        string fresh = Path.Combine(assets, ".incoming-" + Guid.NewGuid().ToString("N"));
                        Require(!Directory.Exists(fresh), "Could not create a fresh staging folder.");
                        stage = Directory.CreateDirectory(fresh).FullName;
                    }
                    foreach (var m in p.files)
                    {
                        string[] parts = m.path.Split(new char[] {'/'}, 4);
                        string target = null;
                        if (stage != null && !same.Contains(parts[2]))
                        {
                            target = Path.Combine(stage, parts[2], parts[3]);
                            Directory.CreateDirectory(Path.GetDirectoryName(target));
                        }
                        ReadMember(members[m.path], m, target, buffer,
                                   m.path.EndsWith(".ini", StringComparison.Ordinal) ? ids[parts[2]] : null);
                        bytes += m.bytes;
                        int percent = (int)(100 * bytes / total);
                        if (percent != shown) { progress(percent); shown = percent; }
                    }
                    if (stage != null)
                    {
                        foreach (var row in p.entries)
                        {
                            if (same.Contains(row.folder)) continue;
                            Directory.Move(Path.Combine(stage, row.folder), Path.Combine(parent, row.folder));
                            moved.Add(row.folder);
                        }
                    }
                }
                catch
                {
                    // Roll back only folders moved by this attempt.
                    moved.Reverse();
                    foreach (string placed in moved)
                        Directory.Move(Path.Combine(parent, placed), Path.Combine(stage, placed));
                    throw;
                }
                finally
                {
                    if (stage != null && Directory.Exists(stage)) Directory.Delete(stage, true);
                }
                if (root == null) return p.pack + "  verified";
                return p.pack + "    " + moved.Count + " installed, " + same.Count + " already present";
            }
        }
    }

    internal sealed class Installer : Form
    {
        readonly Button choose = new Button();
        readonly Label status = new Label();
        readonly ProgressBar bar = new ProgressBar();
        readonly TextBox results = new TextBox();
        readonly string root = PackReader.GameRoot();
        bool busy;
        public Installer(string[] files)
        {
            Text = "CTR Unlimited - Install packs";
            Font = new Font("Segoe UI", 10);
            ClientSize = new Size(625, 410);
            StartPosition = FormStartPosition.CenterScreen;
            BackColor = Color.FromArgb(21, 33, 52);
            ForeColor = Color.White;
            AutoScaleMode = AutoScaleMode.Dpi;
            FormBorderStyle = FormBorderStyle.FixedDialog;
            MaximizeBox = false;
            AllowDrop = true;
            var heading = new Label { Text = "ADD RACERS & TRACKS", AutoSize = true,
                Font = new Font("Segoe UI", 18, FontStyle.Bold), ForeColor = Color.FromArgb(255, 204, 69),
                Location = new Point(20, 16) };
            var help = new Label { Text = "Close the game. Drop trusted pack ZIPs here or select several at once.",
                Location = new Point(24, 62), Size = new Size(580, 26) };
            var destination = new Label { Text = root == null ?
                "Add your copy of the game to assets\\ctr-u.bin, then reopen this window." :
                Path.Combine(root, "assets"), AutoEllipsis = true,
                ForeColor = Color.FromArgb(166, 212, 245), Location = new Point(24, 90), Size = new Size(585, 32) };
            choose.SetBounds(24, 128, 218, 42);
            choose.Text = "Choose ZIPs to install...";
            choose.BackColor = Color.FromArgb(255, 204, 69);
            choose.ForeColor = BackColor;
            choose.FlatStyle = FlatStyle.Flat;
            choose.Font = new Font(Font, FontStyle.Bold);
            choose.Enabled = root != null;
            choose.Click += delegate {
                using (var picker = new OpenFileDialog { Filter = "Unlimited packs (*.zip)|*.zip", Multiselect = true })
                    if (picker.ShowDialog(this) == DialogResult.OK) Install(picker.FileNames);
            };
            status.SetBounds(24, 186, 576, 28);
            status.AutoEllipsis = true;
            status.Text = "Existing files are kept. You can add more packs later.";
            bar.SetBounds(24, 216, 576, 14);
            results.SetBounds(24, 246, 576, 140);
            results.Multiline = true;
            results.ReadOnly = true;
            results.ScrollBars = ScrollBars.Vertical;
            results.ForeColor = Color.White;
            results.BackColor = Color.FromArgb(31, 49, 72);
            results.BorderStyle = BorderStyle.FixedSingle;
            Controls.AddRange(new Control[] { heading, help, destination, choose, status, bar, results });
            AcceptButton = choose;
            DragEnter += delegate(object s, DragEventArgs a) {
                if (!busy && root != null && a.Data.GetDataPresent(DataFormats.FileDrop)) a.Effect = DragDropEffects.Copy;
            };
            DragDrop += delegate(object s, DragEventArgs a) {
                if (a.Data.GetDataPresent(DataFormats.FileDrop)) Install((string[])a.Data.GetData(DataFormats.FileDrop));
            };
            FormClosing += delegate(object s, FormClosingEventArgs e) { e.Cancel = busy; };
            Shown += delegate { if (files.Length != 0) Install(files); };
        }

        void Install(string[] files)
        {
            if (busy || root == null || files.Length == 0) return;
            busy = true;
            choose.Enabled = false;
            bar.Value = 0;
            int failures = 0;
            var worker = new BackgroundWorker { WorkerReportsProgress = true };
            worker.DoWork += delegate {
                for (int i = 0; i < files.Length; i++)
                {
                    string path = files[i], name = Path.GetFileName(path);
                    string progress = (i+1).ToString() + " / " + files.Length + "    " + name;
                    worker.ReportProgress(100*i / files.Length, progress);
                    try
                    {
                        string summary = PackReader.Apply(path, root, delegate(int n) {
                            worker.ReportProgress((100*i+n) / files.Length, progress);
                        });
                        worker.ReportProgress(-1, summary);
                    }
                    catch (Exception ex)
                    {
                        failures++;
                        worker.ReportProgress(-1, name + "    Skipped. " + ex.Message);
                    }
                }
            };
            worker.ProgressChanged += delegate(object s, ProgressChangedEventArgs e) {
                if (e.ProgressPercentage < 0) results.AppendText((string)e.UserState + Environment.NewLine);
                else { bar.Value = e.ProgressPercentage; status.Text = (string)e.UserState; }
            };
            worker.RunWorkerCompleted += delegate(object s, RunWorkerCompletedEventArgs e) {
                busy = false;
                choose.Enabled = true;
                bar.Value = 100;
                status.Text = e.Error != null ? e.Error.Message : failures > 0 ?
                    failures + " skipped. Check the details below." : "Ready. Start the game to see your new content.";
                worker.Dispose();
            };
            worker.RunWorkerAsync();
        }

        [STAThread]
        static int Main(string[] args)
        {
            if (args.Length > 0 && (args[0] == "--verify" || args[0] == "--install"))
            {
                bool verify = args[0] == "--verify";
                int start = verify ? 1 : 2;
                if (args.Length <= start) return 2;
                int errors = 0;
                for (int i = start; i < args.Length; i++)
                {
                    try { Console.WriteLine(PackReader.Apply(args[i], verify ? null : args[1], delegate(int n) {})); }
                    catch (Exception ex) { errors++; Console.Error.WriteLine(Path.GetFileName(args[i]) + "  " + ex.Message); }
                }
                return errors == 0 ? 0 : 1;
            }
            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            Application.Run(new Installer(args));
            return 0;
        }
    }
}
