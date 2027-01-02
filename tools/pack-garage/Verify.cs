// Offline smoke check. Run against a folder of pack ZIPs or a catalogue.
// No disc, live game folder, network or real user settings are needed.
using System;
using System.IO;
using System.Linq;
using System.Collections.Generic;
using System.IO.Compression;
using System.Text;
using System.Windows;
using System.Windows.Controls;

namespace Unlimited
{
    internal static class Verify
    {
        static void Reject(Action run)
        {
            try { run(); }
            catch(ArgumentException){return;}
            catch(InvalidDataException){return;}
            catch(DriveUnavailable){return;}
            throw new Exception("Unexpectedly accepted invalid Drive input.");
        }
        static void CheckLinks()
        {
            const string host="https://drive.google.com/";
            const string share="file/d/my-file_12/view?usp=sharing&resourcekey=0-key";
            var link=DriveLink.Parse(host+share);
            Library.Check(link.Id=="my-file_12" && link.Key=="0-key" && link.Content.Host=="drive.google.com",
                          "Incorrect Drive file link.");
            Reject(()=>DriveLink.Parse(host+"drive/folders/plain_123"));
            Reject(()=>DriveLink.Parse("https://drive.google.com.example.org/"+share));
            Reject(()=>DriveLink.Parse(host+share+"&id=some_file"));
            Reject(()=>DriveLink.Parse(host+"open?id=foo%2fbar"));
            Reject(()=>DriveLink.Parse("http://drive.google.com/"+share));
            Reject(()=>DriveHttp.CheckResponse("text/html; charset=UTF-8",480,1024));
            Reject(()=>DriveHttp.CheckResponse("application/zip",1025,1024));
            Library.Check(DriveHttp.Allowed(new Uri("https://drive.usercontent.google.com/download")) &&
                         !DriveHttp.Allowed(new Uri("https://accounts.google.com/")) &&
                         !DriveHttp.Allowed(new Uri("https://example.org/")) &&
                         !DriveHttp.Allowed(new Uri("https://drive.google.com:8080/")) &&
                         !DriveHttp.Allowed(new Uri("http://drive.google.com/")),"Unexpected redirect policy.");
        }

        // Feed a staged folder through the real two-layer Drive reader. No
        // account is used. Loading previews must not request any pack data.
        static Library OpenDrive(string path,Library staged,List<string> requests)
        {
            var files=staged.Items.SelectMany(c=>c.Levels??new[]{c}).Select(c=>c.Group).ToArray();
            byte[] wrapper;
            using(var output=new MemoryStream())
            {
                string mapping=String.Join(",",files.Select((f,i)=>
                    "{\"file\":\""+f.file+"\",\"id\":\"fake_id_"+i+"\",\"key\":\"key-"+i+"\"}"));
                using(var zip=new ZipArchive(output,ZipArchiveMode.Create,true))
                {
                    zip.CreateEntryFromFile(Path.Combine(path,Distribution.IndexName),Distribution.IndexName);
                    using(var writer=new StreamWriter(zip.CreateEntry("drive.json").Open(),new UTF8Encoding(false)))
                        writer.Write("{\"format\":\"ctr-funlimited-drive-v1\",\"folder\":\"root_123\",\"files\":["+mapping+"]}");
                }
                wrapper=output.ToArray();
            }
            DriveLibrary.Read open=(file,limit)=>{
                if(file.Id=="fake_index")return new MemoryStream(wrapper,false);
                int i=Int32.Parse(file.Id.Substring("fake_id_".Length));
                Library.Check(file.Key=="key-"+i && files[i].size==limit,"Wrong file key or size.");
                requests.Add(files[i].file);
                return File.OpenRead(Path.Combine(path,Distribution.Subfolder(files[i]),files[i].file));
            };
            string prefix="https://drive.google.com/drive/folders/root_123#garage=fake_index..";
            Reject(()=>new DriveLibrary(open,null).Browse(DriveLink.Parse(prefix+new string('0',64)),(n,s)=>{}));
            string hash=Library.Digest(new MemoryStream(wrapper,false));
            var remote=new DriveLibrary(open,null).Browse(DriveLink.Parse(prefix+hash),(n,s)=>{});
            Library.Check(remote.Drive && remote.OnDemand && requests.Count==0 && remote.Items.Count==staged.Items.Count,
                "Browsing previews requested extra files or lost entries.");
            return remote;
        }

        [STAThread]
        static int Main(string[] args)
        {
            try
            {
                if (args.Length != 1) throw new ArgumentException("Pass a single pack folder.");
                var app = new Application { ShutdownMode = ShutdownMode.OnExplicitShutdown };
                new Picker(new Library()).CheckWindow();
                CheckLinks();
                var data = Library.OpenFolder(args[0]);
                var requests=new List<string>();
                if(data.Items.Count>0 && data.Items[0].Group.Provider!=null)
                    data=OpenDrive(args[0],data,requests);
                Library.Check(data.Warnings.Count == 0, String.Join("\n", data.Warnings.Take(4)));
                new Picker(data).CheckWindow();
                var picks = data.Items.GroupBy(x => x.Group.kind).Select(g => g.First().At(2)).ToArray();
                string temp = Path.Combine(Path.GetTempPath(), "ctr-picks-" + Guid.NewGuid().ToString("N"));
                Directory.CreateDirectory(temp);
                try
                {
                    foreach (bool legacy in new[] { false, true })
                    {
                        requests.Clear();
                        string folder = Transfer.Run(picks, null, temp, (n,msg)=>{}, null, legacy);
                        if(data.Drive)Library.Check(requests.SequenceEqual(picks.Select(c=>c.Group.file)),
                                                  "Unexpected Drive downloads.");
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
                Library.Check(Label("OpenHint").IsVisible && driveInput.IsVisible && Action("BrowseLink").IsVisible && !Action("Install").IsEnabled, "Missing first-run help.");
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
