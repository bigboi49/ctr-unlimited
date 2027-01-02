// Both local and on-demand catalogues use the same PackReader. Install Packs.exe checks
// the exact ZIP before install. Only folders listed in the selected package move.
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Globalization;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Runtime.Serialization;
using System.Runtime.Serialization.Json;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;
using System.Windows.Media;
using System.Windows.Media.Imaging;

namespace Unlimited
{
    [DataContract] internal sealed class Collection
    {
        [DataMember] public string format { get; set; }
        public bool Compact { get { return format == CompactRacers.Format; } }
        public string Format { get { return format ?? PackReader.OriginalFormat; } }
        public bool CompactCourse { get { return format == CompactTracks.Format; } }
        public bool CanExpand { get { return Compact || CompactCourse; } }
        [DataMember] public int quality { get; set; }
        [DataMember] public Collection[] levels { get; set; }
        [DataMember] public string file { get; set; }
        [DataMember] public string title { get; set; }
        [DataMember] public string kind { get; set; }
        [DataMember] public long size { get; set; }
        [DataMember] public long installed { get; set; }
        [DataMember] public int count { get; set; }
        [DataMember] public string sha256 { get; set; }
        [DataMember] public Choice[] entries { get; set; }
        public string PathOnDisk;
        public Distribution Provider;
        public bool Racers { get { return kind == "characters"; } }
    }

    [DataContract] internal sealed class Choice
    {
        [DataMember] public string id { get; set; }
        [DataMember] public string folder { get; set; }
        [DataMember] public string name { get; set; }
        [DataMember] public string credit { get; set; }
        [DataMember(Name="engine")] public string RecordedEngine { get; set; }
        [DataMember(Name="team")] public string RecordedTeam { get; set; }
        [DataMember(Name="plan")] public bool RecordedPlan { get; set; }
        [DataMember] public long legacySize { get; set; }
        public Collection Group;
        public Choice Primary;
        public Choice[] Levels;
        public Choice At(int quality)
        {
            if (quality < 1 || quality > 3) throw new ArgumentOutOfRangeException("quality");
            return Levels == null ? this : Levels[quality-1];
        }
        public long Space(bool oldGame) { return oldGame && legacySize > 0 ? legacySize : Installed; }
        public string Engine, Team, Search;
        public bool InGame, Selected, Plan;
        public long Installed, Compressed;
        public BitmapSource Image;
        public bool IsSaphi { get { return !Group.Racers && id.StartsWith("saphi:", StringComparison.Ordinal); } }
        public string Origin { get { return Group.Racers ? Group.title : IsSaphi ? "Project Saphi" : String.IsNullOrWhiteSpace(credit) ? "Track Builder" : credit; } }
        public string Prefix { get { return "assets/" + Group.kind + "/" + folder + "/"; } }
        public string Tag { get { return Group.Racers ? Engine : (Plan ? "Race AI" : "Standard AI"); } }
        public string Description {
            get {
                string details = Group.Racers ? Origin + "  /  " + Engine + (Team == "" ? "" : "  /  " + Team) :
                    Origin + (IsSaphi ? "  /  " + credit : "") + (Plan ? "  /  Race AI included" : "");
                if (Group.quality > 0) details += "  /  " + (Group.quality==3?"High":Group.quality==2?"Medium":"Low");
                return name + "\n" + details + "\n" + Library.Size(Installed) + " installed" +
                       (legacySize > 0 ? "   /   " + Library.Size(legacySize) + " on older games" : "") +
                       (InGame ? "\nAlready in this game folder." : "");
            }
        }
    }

    internal sealed class Library
    {
        public readonly List<Choice> Items = new List<Choice>();
        public readonly List<string> Warnings = new List<string>();
        public readonly string Root;
        public readonly bool OnDemand;
        public readonly bool Drive;
        public string Game { get; private set; }
        public bool OlderGame { get; private set; }
        const int MaxPreview = 4 * 1024 * 1024;
        const int MaxIni = 128 * 1024;
        static readonly Regex Folder = new Regex(@"^[A-Za-z0-9][A-Za-z0-9_-]{0,89}\z");
        static readonly Regex SafeFile = new Regex(@"^(?:characters|tracks)-[A-Za-z0-9][A-Za-z0-9_-]{0,89}\.zip\z");
        static readonly Regex SafeId = new Regex(@"^[A-Za-z0-9_:.-]{1,96}\z");
        public static void Check(bool ok, string message)
        {
            if (!ok) throw new InvalidDataException(message);
        }

        public static string Size(long bytes)
        {
            if (bytes >= 1073741824) return (bytes / 1073741824.0).ToString("0.00", CultureInfo.InvariantCulture) + " GiB";
            if (bytes < 1048576) return Math.Ceiling(bytes / 1024.0).ToString(CultureInfo.InvariantCulture) + " KiB";
            return (bytes / 1048576.0).ToString("0.0", CultureInfo.InvariantCulture) + " MiB";
        }
        public static string Digest(Stream source)
        {
            using (var sha = SHA256.Create())
                return BitConverter.ToString(sha.ComputeHash(source)).Replace("-", "").ToLowerInvariant();
        }
        static byte[] Bytes(ZipArchive zip, string name, int limit)
        {
            ZipArchiveEntry e = zip.GetEntry(name);
            Check(e != null && e.Length > 0 && e.Length <= limit, "Missing or oversized preview data.");
            byte[] data = new byte[(int)e.Length];
            using (var src = e.Open())
            {
                int read = 0, count;
                while (read < data.Length && (count = src.Read(data, read, data.Length - read)) > 0) read += count;
                Check(read == data.Length && src.ReadByte() < 0, "Preview data is damaged.");
            }
            return data;
        }
        static BitmapSource Portrait(ZipArchive zip, string prefix)
        {
            const int width = 44, height = 26;
            byte[] clut = Bytes(zip, prefix + "icon/palette.bin", 32);
            byte[] pixels = Bytes(zip, prefix + "icon/pixels.bin", width * height / 2);
            Check(clut.Length == 32 && pixels.Length == width * height / 2, "Unexpected portrait size.");
            byte[] rgba = new byte[width * height * 4];
            for (int i = 0; i < width * height; i++)
            {
                int index = (pixels[i / 2] >> ((i & 1) * 4)) & 15;
                int word = clut[2 * index] | (clut[2 * index + 1] << 8);
                if (word == 0) continue;
                rgba[4 * i] = (byte)(((word >> 10) & 31) * 255 / 31);
                rgba[4 * i + 1] = (byte)(((word >> 5) & 31) * 255 / 31);
                rgba[4 * i + 2] = (byte)((word & 31) * 255 / 31);
                rgba[4 * i + 3] = 255;
            }
            var picture = BitmapSource.Create(width, height, 96, 96, PixelFormats.Bgra32, null, rgba, 4 * width);
            picture.Freeze();
            return picture;
        }
        static BitmapSource Track(ZipArchive zip, string prefix)
        {
            string key = prefix + "preview.jpg";
            if (zip.GetEntry(key) == null) return null;
            using (var buffer = new MemoryStream(Bytes(zip, key, MaxPreview)))
            {
                var picture = new BitmapImage();
                picture.BeginInit();
                picture.CacheOption = BitmapCacheOption.OnLoad;
                picture.DecodePixelWidth = 460;
                picture.StreamSource = buffer;
                picture.EndInit();
                picture.Freeze();
                return picture;
            }
        }
        static string Field(string text, string key)
        {
            Match match = Regex.Match(text, @"(?im)^\s*" + key + @"[ \t]*=[ \t]*([^\r\n]*)");
            return match.Success ? match.Groups[1].Value.Trim() : "";
        }
        static string Engine(string text)
        {
            switch (Field(text, "engine").ToLowerInvariant())
            {
                case "turn": return "Turning";
                case "speed": return "Speed";
                case "acceleration": return "Acceleration";
                case "balanced": return "Balanced";
                default: return "Standard";
            }
        }
        static void Preview(Collection group, bool sizesOnly = false)
        {
            Check(new FileInfo(group.PathOnDisk).Length == group.size, "Missing or changed ZIP.");
            using (var zip = ZipFile.OpenRead(group.PathOnDisk))
            {
                Check(zip.Entries.Count <= 20001, "Pack has too many entries.");
                var byDir = zip.Entries.ToLookup(e => {
                    string[] parts = e.FullName.Split(new char[]{'/'},4);
                    return parts.Length == 4 && parts[0] == "assets" && parts[1] == group.kind ? parts[2] : "";
                });
                foreach (Choice item in group.entries)
                {
                    item.Group = group;
                    var files = byDir[item.folder];
                    item.Installed = files.Sum(x => x.Length);
                    item.Compressed = files.Sum(x => x.CompressedLength);
                    Check(item.Installed > 0 && item.Installed <= 4L * 1024 * 1024 * 1024, "Unexpected entry size.");
                    if (sizesOnly) continue;
                    string prefix = item.Prefix;
                    string ini = Encoding.UTF8.GetString(Bytes(zip, prefix + (group.Racers ? "character.ini" : "track.ini"), MaxIni)).TrimStart('\ufeff');
                    Check(Field(ini,"id") == item.id, "The catalogue and pack identity differ.");
                    item.Engine = group.Racers ? Engine(ini) : "";
                    item.Team = group.Racers ? Field(ini,"team") : "";
                    item.Plan = !group.Racers && zip.GetEntry(prefix + "track.rai") != null;
                    item.Image = group.Racers ? Portrait(zip,prefix) : Track(zip,prefix);
                    item.Search = String.Join(" ", item.name, item.Origin, item.Engine, item.Team, item.credit, item.id, group.title);
                }
                Check(group.entries.Sum(x=>x.Installed) == group.installed, "Pack size and catalogue disagree.");
            }
        }
        static void Validate(Collection group,HashSet<string> seen,HashSet<string> names)
        {
            Check(group != null && (group.Racers || group.kind == "tracks") &&
                (group.Format == PackReader.OriginalFormat || (group.Racers && group.Compact) ||
                 (!group.Racers && group.CompactCourse && group.count == 1)) &&
                group.file != null && SafeFile.IsMatch(group.file) && group.file.StartsWith(group.kind + "-",StringComparison.Ordinal) &&
                group.size > 0 && group.size <= PackReader.MaxData && group.installed > 0 &&
                group.installed <= PackReader.MaxData && names.Add(group.file) && group.sha256 != null && Regex.IsMatch(group.sha256, @"\A[a-f0-9]{64}\z") &&
                group.entries != null && group.count == group.entries.Length && group.count > 0 && group.count <= 1000 &&
                !String.IsNullOrWhiteSpace(group.title) && group.title.Length<=160, "Check pack identity and catalogue filenames.");
            foreach (var row in group.entries)
                Check(row != null && row.folder!=null && Folder.IsMatch(row.folder) && row.id!=null && SafeId.IsMatch(row.id) &&
                    seen.Add(row.id) && names.Add(group.kind+"/"+row.folder) && !String.IsNullOrWhiteSpace(row.name) &&
                    row.name.Length<=160 && row.legacySize>=0 && row.legacySize<=PackReader.MaxData &&
                    (group.Compact || row.legacySize==0), "Bad or duplicate racer or course in the catalogue.");
        }
        // The main entry owns the pick. Only choose a concrete archive when
        // computing costs or starting a transfer. Browsing never downloads one.
        static void ValidateLevels(Collection top, HashSet<string> names)
        {
            if (top.levels == null)
            {
                // Offline re-exports can contain only the level already installed.
                Check(top.quality == 0 || (top.Provider == null && top.Compact &&
                    top.quality >= 1 && top.quality <= 3), "Incomplete download choices.");
                return;
            }
            Check(top.Compact && top.quality == 3 && top.levels != null && top.levels.Length == 2,
                  "Incomplete character quality catalogue.");
            for (int i = 0; i < 2; i++)
            {
                Collection level = top.levels[i];
                Validate(level, new HashSet<string>(StringComparer.OrdinalIgnoreCase),
                         new HashSet<string>(StringComparer.OrdinalIgnoreCase));
                string file = Path.GetFileNameWithoutExtension(top.file) + (i == 0 ? "-low.zip" : "-medium.zip");
                Check(level.quality == i + 1 && level.Compact && level.levels == null && level.file == file &&
                      names.Add(file) && level.title == top.title && level.count == top.count &&
                      level.installed <= top.installed, "Mismatched model quality catalogue.");
                level.Provider = top.Provider;
                for (int j = 0; j < level.count; j++)
                {
                    Choice c = level.entries[j], main = top.entries[j];
                    Check(c.id == main.id && c.folder == main.folder && c.name == main.name && c.credit == main.credit,
                          "Racer identity differs between detail levels.");
                    c.Group = level;
                    c.Primary = main;
                    if (top.Provider != null)
                    {
                        c.Installed = level.installed;
                        c.Compressed = level.size;
                    }
                    main.Levels = main.Levels ?? new Choice[] { null, null, main };
                    main.Levels[i] = c;
                }
            }
        }
        static void BindLevels(Collection top)
        {
            if (top.levels == null) return;
            foreach (var level in top.levels)
                foreach (Choice c in level.entries)
                {
                    c.Engine = c.Primary.Engine;
                    c.Team = c.Primary.Team;
                    c.Image = c.Primary.Image;
                    c.Search = c.Primary.Search;
                }
        }
        public Library(Distribution source)
        {
            Root=source.LocalRoot;
            OnDemand=Root==null;
            Drive=source.Drive;
            var seen = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            var names = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            source.ReadIndex(delegate(Collection group,ZipArchive index){
                Validate(group,seen,names);
                ValidateLevels(group,names);
                Choice item=group.entries[0];
                Check(group.file==group.kind+"-"+item.folder+".zip","Catalogue filename mismatch.");
                item.Group=group;
                item.Installed=group.installed;
                item.Compressed=group.size;
                item.Engine=group.Racers?Engine("engine="+item.RecordedEngine):"";
                item.Team=group.Racers?(item.RecordedTeam??""):"";
                item.Plan=!group.Racers && item.RecordedPlan;
                item.Image=group.Racers ? Portrait(index,item.Prefix) : Track(index,item.Prefix);
                item.Search=String.Join(" ",item.name,item.Origin,item.Engine,item.Team,item.credit,item.id,group.title);
                BindLevels(group);
                Items.Add(item);
            });
        }
        public Library() { }

        // A staged library may sit on a streamed drive. Open just the index,
        // even when thousands of ZIPs are present.
        public static Library OpenFolder(string folder)
        {
            return !File.Exists(Path.Combine(folder,"catalog.json")) && File.Exists(Path.Combine(folder,Distribution.IndexName))
                ? new Library(Distribution.Folder(folder)) : new Library(folder);
        }

        // A shared selection can be just the ZIPs. Build the catalogue only in
        // memory. Never write the source folder or run anything found there.
        static Collection Local(string path)
        {
            using (var stream = File.Open(path, FileMode.Open, FileAccess.Read, FileShare.Read))
            using (var zip = new ZipArchive(stream, ZipArchiveMode.Read, true))
            {
                Check(stream.Length <= PackReader.MaxData, "Pack is too large.");
                Pack p = PackReader.Describe(zip);
                stream.Position = 0;
                return new Collection {
                    PathOnDisk=path, file=p.pack + ".zip", format=p.format, kind=p.kind, quality=p.quality,
                    title=String.IsNullOrWhiteSpace(p.title) ? p.pack : p.title,
                    count=p.entries.Length, size=stream.Length, sha256=Digest(stream),
                    installed=p.files.Sum(f => f.bytes),
                    entries=p.entries.Select(row => new Choice { id=row.id, folder=row.folder, credit=row.credit,
                        name=String.IsNullOrWhiteSpace(row.name) ? row.folder : row.name,
                        legacySize=row.legacySize }).ToArray()
                };
            }
        }

        void ReadSelection()
        {
            var seen = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            var names = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            // Prefer the full group when multiple detail levels are present.
            var paths = Directory.EnumerateFiles(Root, "*.zip").Where(p =>
                SafeFile.IsMatch(Path.GetFileName(p))).Take(2501).ToArray();
            Check(paths.Length <= 2500, "Choose a folder with at most 2,500 pack ZIPs.");
            foreach (string path in paths.OrderBy(p=>p.EndsWith("-low.zip")?2:p.EndsWith("-medium.zip")?1:0))
            {
                try
                {
                    Collection group = Local(path);
                    var next = new HashSet<string>(seen, StringComparer.OrdinalIgnoreCase);
                    var files = new HashSet<string>(names, StringComparer.OrdinalIgnoreCase);
                    Validate(group, next, files);
                    ValidateLevels(group, files);
                    Preview(group);
                    Items.AddRange(group.entries);
                    seen = next;
                    names = files;
                }
                catch (Exception e) { Warnings.Add(Path.GetFileName(path) + "  /  " + e.Message); }
            }
            Check(Items.Count != 0, Warnings.Count == 0 ?
                "Choose a folder containing characters-*.zip or tracks-*.zip from Pack Garage. Leave the packs zipped." :
                "No readable packs found.\n" + Warnings[0]);
        }

        public Library(string folder)
        {
            Root = Path.GetFullPath(folder);
            string list = Path.Combine(Root, "catalog.json");
            if (!File.Exists(list)) { ReadSelection(); return; }
            Check(new FileInfo(list).Length <= 8 * 1024 * 1024, "Catalogue is too large.");
            var seen = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            var names = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            Collection[] groups;
            using (var s = File.OpenRead(list))
                groups = (Collection[])new DataContractJsonSerializer(typeof(Collection[])).ReadObject(s);
            Check(groups != null && groups.Length <= 2500, "Bad pack catalogue.");
            foreach (Collection group in groups)
            {
                Validate(group,seen,names);
                ValidateLevels(group,names);
                group.PathOnDisk = Path.Combine(Root,group.file);
                try
                {
                    Preview(group);
                    if (group.levels != null)
                    {
                        foreach (var level in group.levels)
                        {
                            level.PathOnDisk = Path.Combine(Root,level.file);
                            Preview(level,true);
                        }
                        BindLevels(group);
                    }
                    Items.AddRange(group.entries);
                }
                catch (Exception e) { Warnings.Add(group.title + "  /  " + e.Message); }
            }
            Check(Items.Count != 0, "No packs found. Check that your ZIPs are beside the catalogue.");
        }

        public void SetGame(string path)
        {
            if (path != null)
            {
                path = Path.GetFullPath(path);
                Check(PackReader.IsGame(path) && File.Exists(Path.Combine(path, "game", "crash_team_racing_expanded.exe")),
                      "Choose the launcher from a game folder where you have already set up the US disc.");
            }
            Game = path;
            OlderGame = path != null && !CompactRacers.Supports(path);
            foreach (var item in Items)
            {
                item.InGame = Game != null && Directory.Exists(Path.Combine(Game, "assets", item.Group.kind, item.folder));
                if (item.Levels != null) foreach (var level in item.Levels) level.InGame = item.InGame;
            }
        }
        public IEnumerable<Choice> Filter(int tab, string scope, string query, string style, bool missing)
        {
            string[] words=query.Split(new[]{' ','\r','\n','\t'},StringSplitOptions.RemoveEmptyEntries);
            return Items.Where(e => (tab == 0 ? e.Group.Racers : tab == 1 ? !e.Group.Racers : e.Selected) &&
                (scope == "" || e.Origin == scope) && (style == "" || style == e.Engine) && (!missing || !e.InGame) &&
                words.All(w => CultureInfo.CurrentCulture.CompareInfo.IndexOf(e.Search,w,CompareOptions.IgnoreCase|CompareOptions.IgnoreNonSpace)>=0))
                .OrderBy(e => e.name, StringComparer.OrdinalIgnoreCase);
        }
    }

    internal static class Transfer
    {
        // Read a small subset directly from the original local ZIP. The digest
        // is checked using the same open handle before extracting any member.
        static void Part(ZipArchive original, Collection source, Choice[] wanted, string output, Action<int> progress)
        {
            var items = new HashSet<string>(wanted.Select(e => e.Prefix), StringComparer.Ordinal);
            var ids = wanted.ToDictionary(e=>e.folder, e=>e.id, StringComparer.Ordinal);
            string metadata = "packs/" + Path.GetFileNameWithoutExtension(source.file) + ".json";
            var entry = original.GetEntry(metadata);
            Library.Check(entry != null && entry.Length > 0 && entry.Length <= 6 * 1024 * 1024, "Missing source manifest.");
            var serializer = new DataContractJsonSerializer(typeof(Pack),
                new DataContractJsonSerializerSettings { MaxItemsInObjectGraph = 120000 });
            Pack p;
            using (var src = entry.Open()) p = (Pack)serializer.ReadObject(src);
            Library.Check(p != null && p.kind == source.kind && p.pack + ".zip" == source.file &&
                          p.format == source.Format && p.quality == source.quality && p.entries != null && p.files != null, "Mismatched pack manifest.");
            p.entries = p.entries.Where(r => ids.ContainsKey(r.folder) && ids[r.folder] == r.id).ToArray();
            Library.Check(p.entries.Length == wanted.Length && p.entries.All(r=>r.legacySize==wanted.First(e=>e.id==r.id).legacySize), "Catalogue identities differ from source pack.");
            p.files = p.files.Where(f => {
                int last = f.path.IndexOf('/', ("assets/" + source.kind + "/").Length);
                return last > 0 && items.Contains(f.path.Substring(0,last+1));
            }).ToArray();
            p.title = source.title + " / " + wanted.Length + " selected";
            long total = p.files.Sum(m => m.bytes), read = 0;
            Library.Check(total == wanted.Sum(c => c.Installed) && total > 0 && total <= 4L*1024*1024*1024, "Unexpected contents in selection.");
            var buffer = new byte[128*1024];
            using (var zip = ZipFile.Open(output,ZipArchiveMode.Create))
            {
                int last = -1;
                foreach (var m in p.files)
                {
                    var file = original.GetEntry(m.path);
                    Library.Check(file != null && file.Length == m.bytes && m.bytes > 0 && m.bytes <= 512L*1024*1024, "Unexpected file in selection.");
                    using (var src = file.Open())
                    using (var dst = zip.CreateEntry(m.path, CompressionLevel.Optimal).Open())
                    {
                        int n;
                        long remain = m.bytes;
                        while ((n=src.Read(buffer,0,buffer.Length)) > 0)
                        {
                            remain -= n;
                            Library.Check(remain >= 0, "Oversized source entry.");
                            dst.Write(buffer,0,n);
                            read += n;
                            int pct = (int)(read * 100 / total);
                            if (pct != last) { progress(pct); last = pct; }
                        }
                        Library.Check(remain == 0,"Truncated source entry.");
                    }
                }
                using (var manifest = zip.CreateEntry(metadata).Open()) serializer.WriteObject(manifest,p);
            }
        }

        // Pin identity as well as the hash. A mismatched catalogue must never install
        // another racer, a whole game group, or a different type of pack.
        static void Match(Stream source,Collection pack,Choice[] wanted)
        {
            source.Position=0;
            using (var zip=new ZipArchive(source,ZipArchiveMode.Read,true))
            {
                var item=zip.GetEntry("packs/"+Path.GetFileNameWithoutExtension(pack.file)+".json");
                Library.Check(item!=null && item.Length>0 && item.Length<=6*1024*1024,"Missing pack manifest.");
                var serializer=new DataContractJsonSerializer(typeof(Pack),
                    new DataContractJsonSerializerSettings { MaxItemsInObjectGraph = 120000 });
                Pack data;
                using(var stream=item.Open()) data=(Pack)serializer.ReadObject(stream);
                var ids=wanted.ToDictionary(c=>c.folder,c=>c.id);
                Library.Check(data!=null && data.kind==pack.kind && data.format==pack.Format && data.quality==pack.quality && data.pack+".zip"==pack.file && data.entries!=null &&
                    data.entries.Length==wanted.Length && data.entries.All(e=>e!=null && ids.ContainsKey(e.folder) && ids[e.folder]==e.id &&
                        e.legacySize==wanted.First(c=>c.id==e.id).legacySize) &&
                    data.files!=null && data.files.Sum(f=>f.bytes)==wanted.Sum(e=>e.Installed),"Pack contents differ from selection.");
            }
        }
        public static string Run(Choice[] wanted, string game, string export, Action<int,string> report, Func<bool> cancel=null,
                                 bool originalZips=false, bool compressTracks=false)
        {
            Library.Check(wanted != null && wanted.Length > 0 && (game == null) != (export == null), "Choose packs and a destination first.");
            Library.Check(wanted.Select(e=>e.id).Distinct().Count() == wanted.Length, "Selection contains duplicate entries.");
            bool install = game != null;
            if (install)
            {
                Library.Check(PackReader.IsGame(game),"The selected game folder is no longer available.");
                string drive = Path.GetPathRoot(Path.GetFullPath(game));
                bool oldGame = !CompactRacers.Supports(game);
                if (drive.Length == 3)
                    Library.Check(new DriveInfo(drive).AvailableFreeSpace > wanted.Where(e=>!e.InGame).Sum(e=>e.Space(oldGame)),
                        "This drive needs more space for the selected racers and tracks.");
            }
            string target = install ? Path.GetTempPath() : Path.GetFullPath(export);
            string name = "CTR picks " + DateTime.Now.ToString("yyyy-MM-dd HHmmss") + " " + Guid.NewGuid().ToString("N").Substring(0,6);
            string folder = Path.Combine(target, name);
            Library.Check(!Directory.Exists(folder), "Selection folder already exists.");
            Directory.CreateDirectory(folder);
            List<string> notes = new List<string>();
            long all = wanted.Sum(e=>e.Installed), done = 0;
            int failures = 0;
            var fresh = new List<string>();
            bool stopped=false;
            foreach (var batch in wanted.GroupBy(e=>e.Group))
            {
                Collection pack = batch.Key;
                Choice[] members = batch.ToArray();
                long bytes = members.Sum(e=>e.Installed);
                bool whole = members.Length == pack.count;
                string caption = members.Length==1?members[0].name:pack.title;
                Action<int,string> tick = (n,text) => {
                    if (cancel!=null && cancel()) throw new OperationCanceledException();
                    report((int)((100*done + bytes*n)/all)*(compressTracks?95:100)/100, text + "   /   " + caption);
                };
                string path = Path.Combine(folder,pack.file);
                string partial = path + ".partial";
                bool convert = !install && originalZips && pack.CanExpand;
                string expanded = path + ".v1-partial";
                Func<string,int,string> finish = (use,start) =>
                {
                    Action<int> progress=n=>tick(start+(100-start)*n/100,
                        install?"Installing":convert?"Preparing older ZIPs":"Verifying");
                    if (!convert)
                    {
                        string[] added = install && compressTracks && !pack.Racers ?
                            members.Where(c=>!Directory.Exists(Path.Combine(game,"assets","tracks",c.folder)))
                                   .Select(c=>c.folder).ToArray() : null;
                        string status = PackReader.Apply(use,game,progress);
                        if (added != null) fresh.AddRange(added);
                        return status;
                    }
                    PackReader.ExportOriginal(use,expanded,progress);
                    return pack.title + "  saved for older games";
                };
                try
                {
                    if(pack.Provider!=null)
                    {
                        string step = pack.Provider.LocalRoot==null ? "Downloading" : "Reading";
                        tick(0,step);
                        pack.Provider.Fetch(pack,partial,n=>tick(n*2/3,step));
                        tick(66,"Checking");
                        using(var hold=File.Open(partial,FileMode.Open,FileAccess.Read,FileShare.Read))
                        {
                            Library.Check(hold.Length==pack.size && Library.Digest(hold)==pack.sha256,
                                "The ZIP differs from its catalogue. Reopen the library or check with the owner.");
                            Match(hold,pack,members);
                            notes.Add(finish(partial,67));
                        }
                        if(!install)File.Move(convert?expanded:partial,path);
                    }
                    else
                    {
                        tick(0,"Checking");
                        using (var input = File.Open(pack.PathOnDisk, FileMode.Open, FileAccess.Read, FileShare.Read))
                        {
                            Library.Check(input.Length == pack.size && Library.Digest(input) == pack.sha256,
                                "ZIP differs from its catalogue. Restore the original file.");
                            if(whole)Match(input,pack,members);
                            input.Position = 0;
                            if (!whole)
                            {
                                using (var original = new ZipArchive(input, ZipArchiveMode.Read, true))
                                    Part(original,pack,members,partial,n=>tick(5+n/2,"Preparing"));
                            }
                            else if (!install && !convert)
                            {
                                using (var copy = new FileStream(partial,FileMode.CreateNew,FileAccess.Write,FileShare.None))
                                    input.CopyTo(copy);
                            }
                            string use = (install || convert) && whole ? pack.PathOnDisk : partial;
                            int start = whole ? 5 : 55;
                            string status = finish(use,start);
                            if (!install) File.Move(convert?expanded:partial,path);
                            notes.Add(status);
                        }
                    }
                }
                catch (OperationCanceledException) { stopped=true; break; }
                catch (Exception ex)
                {
                    if(cancel!=null && cancel()) { stopped=true; break; }
                    notes.Add(caption + "  /  " + ex.Message);
                    failures++;
                    if(ex is DriveUnavailable)break;
                }
                finally
                {
                    if (File.Exists(partial)) File.Delete(partial);
                    if (File.Exists(expanded)) File.Delete(expanded);
                }
                done += bytes;
            }
            if (install || !Directory.EnumerateFileSystemEntries(folder).Any()) Directory.Delete(folder);
            if(stopped)throw new OperationCanceledException("Stopped. Completed packs were kept. The current partial pack was discarded."+
                (!install && Directory.Exists(folder)?"\n\nSaved ZIPs in "+folder:""));
            if (fresh.Count > 0)
            {
                try
                {
                    notes.Add(TrackStorage.Change(game, fresh, true, (n,s)=>report(95+n/20,s), cancel));
                }
                catch (OperationCanceledException) { throw; }
                catch (Exception ex)
                {
                    throw new IOException("Installed packs were kept. Disk compression did not complete.\n" +
                        ex.Message + (failures == 0 ? "" : "\n" + failures + " pack(s) skipped."));
                }
            }
            report(100, failures > 0 ? "Check results" : "Complete");
            string summary = String.Join(Environment.NewLine, notes.ToArray());
            if (failures > 0) throw new IOException(failures + " pack(s) skipped. Completed packs were kept.\n\n" +
                String.Join("\n",notes.Where(n=>n.Contains("  /  ")).Take(8)) +
                (install || !Directory.Exists(folder) ? "" : "\n\nSaved ZIPs in " + folder));
            return install ? summary : folder;
        }
    }
}
