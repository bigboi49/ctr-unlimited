// Large courses use standard ZIP method 14. The same bundled, isolated CPython
// that prepares the original roads supplies LZMA. No executable comes from a pack.
using System;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Reflection;
using System.Text;

namespace Unlimited
{
    internal static class CompactTracks
    {
        internal const string Format = "ctr-unlimited-track-lzma-v1";

        static ProcessStartInfo Decoder(string archive, Pack pack)
        {
            string runtime = Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "game", "setup", "runtime");
            string exe = Path.Combine(runtime, "python.exe");
            if (!File.Exists(exe) || !File.Exists(Path.Combine(runtime, "_lzma.pyd")))
            {
                throw new InvalidDataException("Keep this tool beside the game folder from the full Windows release. The track decoder is missing.");
            }
            var args = new StringBuilder("-I -B -S - \"").Append(Path.GetFullPath(archive)).Append('"');
            // The pack reader has already restricted each member path to plain ASCII.
            foreach (Member member in pack.files)
            {
                args.Append(" ").Append(member.path).Append(" ").Append(member.bytes.ToString(CultureInfo.InvariantCulture));
            }
            var info = new ProcessStartInfo(exe, args.ToString()) {
                UseShellExecute = false, CreateNoWindow = true, WorkingDirectory = runtime,
                RedirectStandardInput = true, RedirectStandardOutput = true, RedirectStandardError = true
            };
            info.EnvironmentVariables["PATH"] = Environment.SystemDirectory;
            return info;
        }

        // Stream in validated manifest order. The caller enforces every individual
        // length and hash before it makes the staging directory visible to the game.
        internal static void Visit(string archive, Pack pack, Action<Member, Stream> consume)
        {
            using (var process = Process.Start(Decoder(archive, pack)))
            {
                try
                {
                    using (Stream code = Assembly.GetExecutingAssembly().GetManifestResourceStream("track_stream.py"))
                    using (Stream input = process.StandardInput.BaseStream)
                    {
                        if (code == null) { throw new InvalidDataException("Missing track decoder."); }
                        code.CopyTo(input);
                    }
                    var error = process.StandardError.ReadToEndAsync();
                    Stream data = process.StandardOutput.BaseStream;
                    foreach (Member member in pack.files) { consume(member, data); }
                    if (data.ReadByte() != -1 || !process.WaitForExit(10000) || process.ExitCode != 0)
                    {
                        throw new InvalidDataException("The compressed track failed its integrity check.");
                    }
                    error.GetAwaiter().GetResult();
                }
                finally
                {
                    if (!process.HasExited)
                    {
                        try { process.Kill(); } catch (InvalidOperationException) { }
                        process.WaitForExit(5000);
                    }
                }
            }
        }
    }
}
