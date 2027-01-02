// Offline smoke check. Run against a folder of pack ZIPs or a catalogue.
// No disc, live game folder, network or real user settings are needed.
using System;
using System.IO;
using System.Linq;
using System.Windows;
using System.Windows.Controls;

namespace Unlimited
{
    internal static class Verify
    {
        [STAThread]
        static int Main(string[] args)
        {
            try
            {
                if (args.Length != 1) throw new ArgumentException("Pass a single pack folder.");
                var app = new Application { ShutdownMode = ShutdownMode.OnExplicitShutdown };
                new Picker(new Library()).CheckWindow();
                var data = new Library(args[0]);
                Library.Check(data.Warnings.Count == 0, String.Join("\n", data.Warnings.Take(4)));
                new Picker(data).CheckWindow();
                var picks = data.Items.GroupBy(x => x.Group.kind).Select(g => g.First().At(2)).ToArray();
                string temp = Path.Combine(Path.GetTempPath(), "ctr-picks-" + Guid.NewGuid().ToString("N"));
                Directory.CreateDirectory(temp);
                try
                {
                    foreach (bool legacy in new[] { false, true })
                    {
                        string folder = Transfer.Run(picks, null, temp, (n,msg)=>{}, null, legacy);
                        var reopened = new Library(folder);
                        Library.Check(reopened.Warnings.Count == 0 && reopened.Items.Count == picks.Length &&
                            picks.All(c => reopened.Items.Any(x => x.id == c.id)), "Saved selection did not round trip.");
                        Library.Check(!legacy || reopened.Items.All(c => !c.Group.CanExpand), "Legacy export still compact.");
                    }
                }
                finally { Directory.Delete(temp, true); }
                Console.WriteLine("Garage, previews and both ZIP export formats passed for {0} available entries.", data.Items.Count);
                return 0;
            }
            catch (Exception ex) { Console.Error.WriteLine(ex); return 1; }
        }
    }

    internal sealed partial class Picker
    {
        public void CheckWindow()
        {
            window.ShowActivated = window.ShowInTaskbar = false;
            window.Opacity = 0;
            window.Show();
            window.UpdateLayout();
            Library.Check(quality == 2 && View<CheckBox>("Compress").IsChecked == false, "Unexpected initial settings.");
            if (library.Items.Count == 0)
                Library.Check(Label("OpenHint").IsVisible && !Action("Install").IsEnabled, "Missing first-run help.");
            foreach (int mode in new[] { 0, 1 })
            {
                SetTab(mode);
                if (matches.Length == 0) continue;
                Library.Check(tiles.Children.Count > 0, "Missing previews.");
                matches[0].Selected = true;
                Refresh(false);
            }
            if (library.Items.Count > 0)
            {
                SetTab(2);
                window.Width = window.MinWidth;
                window.Height = window.MinHeight;
                window.UpdateLayout();
                Refresh(false);
                window.UpdateLayout();
                Library.Check(Action("Export").IsEnabled && Action("Install").IsEnabled, "Missing pick actions.");
                Library.Check(View<ScrollViewer>("ChosenScroll").ActualHeight >= 35, "Selection is clipped.");
                Library.Check(View<CheckBox>("Compress").IsVisible == matches.Any(c=>!c.Group.Racers),
                              "Track storage must be optional and limited to courses.");
            }
            window.Close();
        }
    }
}
