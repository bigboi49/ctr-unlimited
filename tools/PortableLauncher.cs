// The portable launcher owns first-run setup. The game and installer find
// the player's data in the same assets folder and never need a source tree.
using System;
using System.ComponentModel;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Text;
using System.Windows.Forms;

[assembly: System.Reflection.AssemblyTitle("Play CTR Funlimited")]
[assembly: System.Reflection.AssemblyProduct("CTR Funlimited")]

namespace CtrUnlimited
{
    internal sealed class PortableLauncher : Form
    {
        static readonly string Root = AppDomain.CurrentDomain.BaseDirectory;
        static readonly string Bin = Path.Combine(Root, @"assets\ctr-u.bin");
        static readonly string Game = Path.Combine(Root, @"game\crash_team_racing_expanded.exe");
        static readonly string Interpreter = Path.Combine(Root, @"game\setup\runtime\python.exe");
        static readonly string Setup = Path.Combine(Root, @"game\setup\first_run.py");
        const string Title = "CTR Funlimited";
        const string Incomplete = "Please extract the entire Windows ZIP into a folder you can write to, then open Play CTR Funlimited.exe there.";
        const string Welcome = "Choose your own US Crash Team Racing disc image. Setup copies the BIN into this folder and prepares the 18 original tracks offline.";
        readonly Label details = new Label();
        readonly Label status = new Label();
        readonly Button choose = new Button();
        readonly ProgressBar progress = new ProgressBar();
        bool busy;

        sealed class WrongEditionException : Exception
        {
            public WrongEditionException(string message) : base(message) {}
        }

        static string Image(string supplied)
        {
            if (supplied != null) return Path.GetFullPath(supplied);
            if (File.Exists(Bin)) return Bin;
            string beside = Path.Combine(Root, "ctr-u.bin");
            return File.Exists(beside) ? beside : null;
        }

        static void Prepare(string source, Action<int, string> show)
        {
            if (!File.Exists(Interpreter) || !File.Exists(Setup) || !File.Exists(Game))
                throw new FileNotFoundException(Incomplete);
            if (source == null || !File.Exists(source))
                throw new FileNotFoundException("Choose a local NTSC-U Crash Team Racing BIN.");
            if (source.Contains("\"")) throw new ArgumentException("Invalid file name.");
            var info = new ProcessStartInfo(Interpreter) {
                WorkingDirectory = Root, UseShellExecute = false, CreateNoWindow = true,
                RedirectStandardOutput = true, RedirectStandardError = true,
                StandardOutputEncoding = Encoding.UTF8,
                Arguments = "-I -B -X utf8 -u \"" + Setup + "\" . \"" + source + "\""
            };
            string problem = null;
            bool wrongEdition = false;
            using (Process child = Process.Start(info))
            {
                child.BeginErrorReadLine();
                string line;
                while ((line = child.StandardOutput.ReadLine()) != null)
                {
                    int split = line.IndexOf('|');
                    int percent;
                    if (split < 1 || !int.TryParse(line.Substring(0, split), out percent)) continue;
                    string message = line.Substring(split + 1);
                    if (percent == -2 || percent == -1)
                    {
                        wrongEdition = percent == -2;
                        problem = message;
                    }
                    else if (percent >= 0 && percent <= 100) show(percent, message);
                }
                child.WaitForExit();
                if (child.ExitCode != 0 && wrongEdition)
                    throw new WrongEditionException(problem);
                if (child.ExitCode != 0)
                    throw new InvalidDataException(problem ?? "The local course check failed. " + Incomplete);
            }
        }

        PortableLauncher(string source)
        {
            Text = Title;
            Font = new Font("Segoe UI", 10);
            AutoScaleMode = AutoScaleMode.Dpi;
            StartPosition = FormStartPosition.CenterScreen;
            FormBorderStyle = FormBorderStyle.FixedDialog;
            BackColor = Color.FromArgb(21, 33, 52);
            ForeColor = Color.White;
            MaximizeBox = false;
            ClientSize = new Size(568, 256);
            var heading = new Label {
                Text = "CTR FUNLIMITED", AutoSize = true, Location = new Point(20, 15),
                Font = new Font("Segoe UI", 21, FontStyle.Bold | FontStyle.Italic),
                ForeColor = Color.FromArgb(255, 204, 69)
            };
            details.SetBounds(24, 67, 516, 65);
            details.Text = Welcome;
            status.SetBounds(24, 137, 516, 28);
            status.ForeColor = Color.FromArgb(184, 211, 241);
            status.Text = "US edition only (SCUS-94426, raw MODE2/2352).";
            progress.SetBounds(26, 179, 512, 22);
            progress.Visible = false;
            choose.SetBounds(26, 179, 202, 44);
            choose.Text = "Choose BIN and play";
            choose.FlatStyle = FlatStyle.Flat;
            choose.FlatAppearance.BorderSize = 0;
            choose.BackColor = Color.FromArgb(255, 204, 69);
            choose.ForeColor = BackColor;
            choose.Font = new Font(Font, FontStyle.Bold);
            choose.Click += delegate {
                using (var picker = new OpenFileDialog {
                    Filter = "Crash Team Racing data track (*.bin)|*.bin", CheckFileExists = true,
                    RestoreDirectory = true, Title = "Select your original US CTR BIN"
                })
                {
                    if (picker.ShowDialog(this) == DialogResult.OK) Begin(picker.FileName);
                }
            };
            Controls.AddRange(new Control[] {heading, details, status, choose, progress});
            AcceptButton = choose;
            AllowDrop = true;
            DragEnter += delegate(object s, DragEventArgs e) {
                if (!busy && e.Data.GetDataPresent(DataFormats.FileDrop)) e.Effect = DragDropEffects.Copy;
            };
            DragDrop += delegate(object s, DragEventArgs e) {
                var paths = e.Data.GetData(DataFormats.FileDrop) as string[];
                if (!busy && paths != null && paths.Length == 1) Begin(paths[0]);
            };
            FormClosing += delegate(object s, FormClosingEventArgs e) {
                if (busy && e.CloseReason == CloseReason.UserClosing) e.Cancel = true;
            };
            if (source != null)
            {
                // A normal launch checks cached plans silently.
                Opacity = 0;
                ShowInTaskbar = false;
                Shown += delegate { Begin(source); };
            }
        }

        void Reveal()
        {
            if (!ShowInTaskbar) ShowInTaskbar = true;
            Opacity = 1;
        }

        bool OfferBackup(string message, DateTime checkedWriteTime)
        {
            string name = "Previous disc " + DateTime.Now.ToString("yyyyMMdd-HHmmss") + ".bin";
            string prompt = message + "\n\nKeep the installed BIN as \"" + name +
                "\" in your game folder and return to the file picker?\n\nNo leaves the installation unchanged.";
            if (MessageBox.Show(this, prompt, Title, MessageBoxButtons.YesNo, MessageBoxIcon.Warning,
                                MessageBoxDefaultButton.Button2) != DialogResult.Yes)
                return false;
            try
            {
                if (File.GetLastWriteTimeUtc(Bin) != checkedWriteTime)
                    throw new IOException("The game file changed during setup. Please reopen the launcher.");
                // File.Move refuses to overwrite a backup from another launch.
                File.Move(Bin, Path.Combine(Root, name));
                return true;
            }
            catch (Exception ex)
            {
                MessageBox.Show(this, ex.Message, Title, MessageBoxButtons.OK, MessageBoxIcon.Error);
                return false;
            }
        }

        void Begin(string source)
        {
            if (busy) return;
            bool installed = String.Equals(source, Bin, StringComparison.OrdinalIgnoreCase) && File.Exists(Bin);
            DateTime checkedWriteTime = installed ? File.GetLastWriteTimeUtc(Bin) : DateTime.MinValue;
            busy = true;
            choose.Enabled = choose.Visible = false;
            progress.Visible = true;
            progress.Value = 0;
            details.Text = "Preparing your local game. Keep this window open until the game starts. Later launches reuse the saved routes.";
            status.Text = "Checking your game files";
            var worker = new BackgroundWorker { WorkerReportsProgress = true };
            worker.DoWork += delegate {
                Prepare(source, (pct, text) => worker.ReportProgress(pct, text));
            };
            worker.ProgressChanged += delegate(object s, ProgressChangedEventArgs e) {
                Reveal();
                progress.Value = e.ProgressPercentage;
                status.Text = (string)e.UserState;
            };
            worker.RunWorkerCompleted += delegate(object s, RunWorkerCompletedEventArgs e) {
                worker.Dispose();
                busy = false;
                if (e.Error != null)
                {
                    Reveal();
                    bool recover = installed && e.Error is WrongEditionException;
                    if (recover)
                    {
                        if (!OfferBackup(e.Error.Message, checkedWriteTime)) { Close(); return; }
                    }
                    else
                    {
                        string help = e.Error.Message;
                        if (File.Exists(Bin))
                            help += "\n\nIf you need to replace the disc, move assets\\ctr-u.bin out of this folder first.";
                        MessageBox.Show(this, help, Title, MessageBoxButtons.OK, MessageBoxIcon.Warning);
                        if (File.Exists(Bin)) { Close(); return; }
                    }
                    progress.Visible = false;
                    choose.Enabled = choose.Visible = true;
                    details.Text = Welcome;
                    status.Text = recover ? "Previous BIN saved. Choose the US edition (SCUS-94426)." :
                                            "Your original file has not been changed.";
                    if (recover) choose.PerformClick();
                    return;
                }
                try
                {
                    Hide();
                    using (Process game = Process.Start(new ProcessStartInfo(Game) {
                        WorkingDirectory = Root, UseShellExecute = false, CreateNoWindow = true
                    }))
                    {
                        if (game.WaitForExit(4000) && game.ExitCode != 0)
                            throw new InvalidOperationException("The game closed during startup. " + Incomplete);
                    }
                }
                catch (Exception ex) { MessageBox.Show(ex.Message, Title, MessageBoxButtons.OK, MessageBoxIcon.Error); }
                Close();
            };
            worker.RunWorkerAsync();
        }

        [STAThread]
        static int Main(string[] args)
        {
            bool prepareOnly = args.Length > 0 && args[0] == "--prepare-only";
            try
            {
                int start = prepareOnly ? 1 : 0;
                if (args.Length > start + 1) throw new ArgumentException("Choose one BIN at a time.");
                string source = Image(args.Length > start ? args[start] : null);
                if (prepareOnly)
                {
                    Prepare(source, (pct, text) => Console.WriteLine("{0} {1}", pct, text));
                    return 0;
                }
                Application.EnableVisualStyles();
                Application.SetCompatibleTextRenderingDefault(false);
                Application.Run(new PortableLauncher(source));
                return 0;
            }
            catch (Exception ex)
            {
                if (prepareOnly) Console.Error.WriteLine(ex.Message);
                else MessageBox.Show(ex.Message, Title, MessageBoxButtons.OK, MessageBoxIcon.Error);
                return 1;
            }
        }
    }
}
