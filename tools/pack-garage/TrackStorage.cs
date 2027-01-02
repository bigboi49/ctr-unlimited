// Optional Windows file compression. Only fixed course filenames in a local game
// are eligible. In particular never mark a directory for inherited compression.
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text.RegularExpressions;
using Microsoft.Win32.SafeHandles;

namespace Unlimited
{
    internal static class TrackStorage
    {
        static readonly string[] Data = { "track.lev", "track.vrm", "track.ctv", "track.rai" };
        static readonly Regex Safe = new Regex(@"\A[A-Za-z0-9][A-Za-z0-9_-]{0,89}\z");

        [DllImport("kernel32.dll", CharSet=CharSet.Unicode, SetLastError=true)]
        static extern uint GetCompressedFileSizeW(string name, out uint high);

        [StructLayout(LayoutKind.Sequential)]
        struct Info
        {
            internal uint attributes;
            internal System.Runtime.InteropServices.ComTypes.FILETIME creation, access, write;
            internal uint serial, high, low, links, indexHigh, indexLow;
        }
        [DllImport("kernel32.dll", SetLastError=true)]
        static extern bool GetFileInformationByHandle(SafeFileHandle handle, out Info info);

        static void Plain(string path)
        {
            if ((File.GetAttributes(path) & FileAttributes.ReparsePoint) != 0)
                throw new IOException("Track storage skips links and cloud placeholders. Use a local copy.");
        }

        static string[] Files(string game, IEnumerable<string> chosen)
        {
            game = Path.GetFullPath(game);
            if (!PackReader.IsGame(game)) throw new IOException("Choose an installed game first.");
            string drive = Path.GetPathRoot(game);
            if (drive.Length != 3 || new DriveInfo(drive).DriveType == DriveType.Network ||
                !String.Equals(new DriveInfo(drive).DriveFormat, "NTFS", StringComparison.OrdinalIgnoreCase))
                throw new IOException("Disk compression requires a local NTFS drive. Ordinary installs work without it.");
            string assets = Path.Combine(game, "assets"), root = Path.Combine(assets, "tracks");
            Plain(game);
            Plain(assets);
            if (!Directory.Exists(root)) return new string[0];
            Plain(root);
            var result = new List<string>();
            var folders = chosen ?? Directory.EnumerateDirectories(root).Select(p=>Path.GetFileName(p));
            foreach (string id in folders.Distinct(StringComparer.OrdinalIgnoreCase))
            {
                if (id == null || !Safe.IsMatch(id)) continue;
                string dir = Path.Combine(root, id);
                if (!Directory.Exists(dir)) continue;
                Plain(dir);
                if (!File.Exists(Path.Combine(dir, "track.ini"))) continue;
                foreach (string file in Data)
                {
                    string path = Path.Combine(dir, file);
                    if (!File.Exists(path)) continue;
                    Plain(path);
                    result.Add(path);
                }
            }
            return result.ToArray();
        }

        static long Space(string path)
        {
            uint high;
            uint low = GetCompressedFileSizeW(path, out high);
            if (low == UInt32.MaxValue && Marshal.GetLastWin32Error() != 0)
                throw new Win32Exception(Marshal.GetLastWin32Error());
            return ((long)high << 32) | low;
        }

        static byte[] Fingerprint(string path)
        {
            Plain(path);
            using (var input = File.OpenRead(path))
            using (var sha = SHA256.Create())
            {
                Info info;
                if (!GetFileInformationByHandle(input.SafeFileHandle, out info) || info.links != 1)
                    throw new IOException("Track storage requires ordinary files with no links.");
                return sha.ComputeHash(input);
            }
        }

        static void Run(string[] files, bool shrink)
        {
            string tool = Path.Combine(Environment.SystemDirectory, "compact.exe");
            if (!File.Exists(tool)) throw new IOException("Windows compression is unavailable on this PC.");
            var psi = new ProcessStartInfo(tool, (shrink ? "/C /EXE:LZX" : "/U /EXE") +
                " /Q " + String.Join(" ", files.Select(p => "\"" + p + "\""))) {
                UseShellExecute = false, CreateNoWindow = true, WindowStyle = ProcessWindowStyle.Hidden,
                WorkingDirectory = Environment.SystemDirectory
            };
            using (var process = Process.Start(psi))
            {
                process.WaitForExit();
                if (process.ExitCode != 0)
                    throw new IOException("Windows could not change storage for every file. Close the game and check disk space and permissions.");
            }
        }

        // Recheck every content hash after the OS operation, including partial changes.
        public static string Change(string game, IEnumerable<string> chosen, bool shrink,
                                    Action<int,string> progress, Func<bool> cancel = null)
        {
            var files = Files(game, chosen);
            if (files.Length == 0) throw new IOException("No installed add-on track files found.");
            long before = files.Sum(f => Space(f));
            long raw = files.Sum(f => new FileInfo(f).Length);
            if (!shrink && new DriveInfo(Path.GetPathRoot(game)).AvailableFreeSpace < raw - before)
                throw new IOException("Free more space before restoring these files to ordinary storage.");
            int count = 0;
            foreach (var group in files.GroupBy(f => Path.GetDirectoryName(f)))
            {
                if (cancel != null && cancel()) throw new OperationCanceledException("Stopped between courses. Completed changes were kept.");
                progress(count * 100 / files.Length, (shrink ? "Compressing " : "Restoring ") + Path.GetFileName(group.Key));
                string[] batch = group.ToArray();
                var hashes = batch.ToDictionary(p => p, p => Fingerprint(p));
                try { Run(batch, shrink); }
                finally
                {
                    foreach (string file in batch)
                        if (!hashes[file].SequenceEqual(Fingerprint(file)))
                            throw new IOException("Track data changed during verification. Check " + file);
                }
                count += batch.Length;
            }
            long after = files.Sum(f => Space(f));
            progress(100, "Verified track files");
            string result = Library.Size(before) + " before, " + Library.Size(after) + " now.";
            if (shrink && before == after) result += " No extra space saved. Files may already be compressed.";
            return "Track data on disk   " + result;
        }
    }
}
