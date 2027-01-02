using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Input;
using System.Windows.Markup;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Shapes;
using System.Windows.Threading;
using Microsoft.Win32;
using Forms = System.Windows.Forms;
using FilePath = System.IO.Path;

namespace Unlimited
{
    internal sealed partial class Picker
    {
        Library library;
        readonly Window window;
        readonly UniformGrid tiles;
        readonly TextBox search, driveInput;
        readonly string driveHelp;
        readonly DriveHttp driveHttp;
        readonly DriveLibrary.Read readDrive;
        readonly DriveBookmark bookmark;
        readonly DriveLink defaultLink;
        DriveLink savedLink;
        bool unreadableBookmark, startingDrive;
        readonly Dictionary<string,Button> jumps = new Dictionary<string,Button>();
        readonly Dictionary<Choice,Button> cards = new Dictionary<Choice,Button>();
        readonly DispatcherTimer resize = new DispatcherTimer { Interval=TimeSpan.FromMilliseconds(90) };
        readonly SolidColorBrush Gold=Ink("#FFD24A"), Sky=Ink("#B3C9DF"), Navy=Ink("#142437"), Mint=Ink("#76E0C9"), Border=Ink("#2B425E");
        static readonly string[] Engines = { "", "Speed", "Acceleration", "Turning", "Balanced" };
        Choice[] matches = new Choice[0];
        int tab, page, pages, stride;
        static readonly string[] QualityNames = { "", "Low", "Medium", "High" };
        int quality = 2;
        bool busy, rendering;
        volatile bool stop;
        string scope="", engine="";
        static SolidColorBrush Ink(string hex)
        {
            var value = new SolidColorBrush((Color)ColorConverter.ConvertFromString(hex));
            value.Freeze();
            return value;
        }
        T View<T>(string name) where T:class
        {
            T obj=window.FindName(name) as T;
            if (obj == null) throw new InvalidOperationException("Missing control " + name);
            return obj;
        }
        TextBlock Label(string name) { return View<TextBlock>(name); }
        Button Action(string name) { return View<Button>(name); }
        static TextBlock Text(string value, Brush ink, double size, bool bold)
        {
            return new TextBlock { Text=value, Foreground=ink, FontSize=size, FontWeight=bold?FontWeights.SemiBold:FontWeights.Normal,
                TextTrimming=TextTrimming.CharacterEllipsis, VerticalAlignment=VerticalAlignment.Center };
        }
        static void Right(Panel parent, UIElement child)
        {
            DockPanel.SetDock(child,Dock.Right);
            parent.Children.Add(child);
        }
        static string Qty(int value, string singular)
        {
            return value + " " + singular + (value==1 ? "" : "s");
        }
        void Hook(string name, Action run) { Action(name).Click += delegate { run(); }; }
        void Resize()
        {
            bool narrow=window.ActualWidth < 1110;
            View<ColumnDefinition>("NavWidth").Width=new GridLength(narrow?177:208);
            View<ColumnDefinition>("OrderWidth").Width=new GridLength(narrow?229:262);
            window.UpdateLayout();
            Grid stage=View<Grid>("Stage");
            var courses=tab==1 || (tab==2 && matches.Any(e=>!e.Group.Racers));
            int cols=Math.Max(2,(int)(stage.ActualWidth/(courses?199:137)));
            int rows=Math.Max(1,Math.Min(5,(int)(stage.ActualHeight/(courses?168:151))));
            if (cols!=tiles.Columns || rows!=tiles.Rows || stride==0)
            {
                int offset=page*stride;
                tiles.Columns=cols;
                tiles.Rows=rows;
                stride=rows*cols;
                page=offset/stride;
            }
        }
        void PaintTab(string key,int i,string label,int count)
        {
            var button=Action(key);
            button.Content=label+"   "+count;
            button.Background=tab==i?Gold:Ink("#213449");
            button.Foreground=tab==i?Navy:Brushes.White;
        }
        void SetTab(int next)
        {
            tab=next;
            scope=engine="";
            rendering=true;
            search.Clear();
            rendering=false;
            Label("SideTitle").Text=next==0?"BROWSE BY GAME":next==1?"COURSE SOURCE":"IN YOUR PICKS";
            Label("Prompt").Text=next==0?"Search racers, teams or games":next==1?"Search tracks or creators":"Search your picks";
            Action("Style").Visibility=next==0?Visibility.Visible:Visibility.Collapsed;
            var pool=library.Items.Where(x=>next==2?x.Selected:x.Group.Racers==(next==0)).ToArray();
            var nav=View<StackPanel>("Navigation");
            jumps.Clear();nav.Children.Clear();
            AddNav("",next==0?"All racers":next==1?"All tracks":"All picks",pool.Length);
            foreach (var group in pool.GroupBy(x=>x.Origin).OrderBy(g=>g.Key,StringComparer.OrdinalIgnoreCase))
                AddNav(group.Key,group.Key,group.Count());
            View<ScrollViewer>("NavigationScroller").ScrollToTop();
            Refresh(true);
        }
        void AddNav(string key,string title,int count)
        {
            var content=new DockPanel();
            var counter=Text(count.ToString(),Sky,11,true);
            counter.Margin=new Thickness(6,0,0,0);
            Right(content,counter);
            content.Children.Add(Text(title,Brushes.White,13,false));
            var btn=new Button { Content=content,Padding=new Thickness(9,7,9,7),Margin=new Thickness(0,1,0,1), ToolTip=title,
                HorizontalContentAlignment=HorizontalAlignment.Stretch };
            btn.Click+=delegate {scope=key;rendering=true;search.Clear();rendering=false;Refresh(true);};
            jumps[key]=btn;
            View<StackPanel>("Navigation").Children.Add(btn);
        }
        SolidColorBrush Accent(Choice e)
        {
            if (e.Engine=="Turning") return Ink("#8FCCFF");
            if (e.Engine=="Speed") return Ink("#FFAE87");
            if (e.Engine=="Acceleration") return Gold;
            return Mint;
        }
        void PaintPick(Choice e)
        {
            Button btn;
            if (!cards.TryGetValue(e,out btn)) return;
            btn.Background=e.Selected?Ink("#35352C"):Ink("#192A40");
            btn.BorderBrush=e.Selected?Gold:Border;
            var badge=(Border)btn.Tag;
            badge.Background=e.Selected?Gold:Ink("#CA0B1726");
            badge.BorderBrush=e.Selected?Gold:Ink("#839BB3");
            var mark=(TextBlock)badge.Child;
            mark.Foreground=e.Selected?Navy:Brushes.White;
            mark.Text=e.Selected?"✓":"+";
            btn.ToolTip=e.At(quality).Description;
            System.Windows.Automation.AutomationProperties.SetName(btn,e.name+(e.Selected?", selected":"")+(e.InGame?", installed":""));
            System.Windows.Automation.AutomationProperties.SetHelpText(btn,e.Description);
        }
        Button Tile(Choice item)
        {
            bool racer=item.Group.Racers;
            double h=View<Grid>("Stage").ActualHeight/tiles.Rows;
            double w=View<Grid>("Stage").ActualWidth/tiles.Columns;
            bool compact=h<151;
            var panel=new DockPanel{LastChildFill=true};
            var bottom=new StackPanel{Margin=new Thickness(9,5,8,7)};
            var caption=Text(item.name,Brushes.White,racer?13:14,true);
            if(!racer && h>=165)
            {
                caption.TextWrapping=TextWrapping.Wrap;
                caption.LineHeight=17;
                caption.LineStackingStrategy=LineStackingStrategy.BlockLineHeight;
                caption.MaxHeight=38;
            }
            var meta=Text(item.InGame?"Installed":racer?item.Engine:(item.IsSaphi?item.credit:item.Origin),item.InGame?Mint:Accent(item),11,false);
            caption.HorizontalAlignment=meta.HorizontalAlignment=racer?HorizontalAlignment.Center:HorizontalAlignment.Left;
            caption.MaxWidth=meta.MaxWidth=Math.Max(75,w-32);
            bottom.Children.Add(caption);
            if (!compact || h>=131) bottom.Children.Add(meta);
            DockPanel.SetDock(bottom,Dock.Bottom);panel.Children.Add(bottom);
            var art=new Grid { ClipToBounds=true,Background=Ink("#102034") };
            var pattern=new Rectangle{Fill=(Brush)window.FindResource("Checkers"),Opacity=0.047};
            art.Children.Add(pattern);
            if (racer)
            {
                var spot=new RadialGradientBrush(Accent(item).Color,Colors.Transparent) { Opacity=.27,RadiusX=.73,RadiusY=.9 };
                art.Children.Add(new Rectangle{Fill=spot});
            }
            if (item.Image!=null)
            {
                var img=new Image {Source=item.Image,Stretch=racer?Stretch.Fill:Stretch.UniformToFill};
                if (racer)
                {
                    img.Height=Math.Max(38,Math.Min(h-83,Math.Min(w*.54,82)));
                    img.Width=Math.Round(img.Height*1.19);
                    img.Margin=new Thickness(0,3,0,0);
                    RenderOptions.SetBitmapScalingMode(img,BitmapScalingMode.NearestNeighbor);
                }
                art.Children.Add(img);
            }
            else
            {
                var word=Text(item.name.ToUpperInvariant(),Gold,20,true);
                word.HorizontalAlignment=HorizontalAlignment.Center;word.FontStyle=FontStyles.Italic;
                art.Children.Add(word);
            }
            if (!racer && item.Plan)
            {
                var label=Text("RACE AI",Mint,10,true);
                art.Children.Add(new Border{Child=label,Background=Ink("#DE071625"),CornerRadius=new CornerRadius(3),
                    Padding=new Thickness(6,3,6,3),Margin=new Thickness(7),HorizontalAlignment=HorizontalAlignment.Left,
                    VerticalAlignment=VerticalAlignment.Bottom});
            }
            var mark=Text("",Brushes.White,15,true);mark.HorizontalAlignment=HorizontalAlignment.Center;
            var badge=new Border {Width=23,Height=23,Child=mark,CornerRadius=new CornerRadius(5),
                BorderThickness=new Thickness(1),HorizontalAlignment=HorizontalAlignment.Right,
                VerticalAlignment=VerticalAlignment.Top,Margin=new Thickness(5)};
            art.Children.Add(badge);panel.Children.Add(art);
            var button=new Button {Margin=new Thickness(4),Content=panel,Tag=badge,Padding=new Thickness(0),
                BorderThickness=new Thickness(2),HorizontalContentAlignment=HorizontalAlignment.Stretch,
                VerticalContentAlignment=VerticalAlignment.Stretch};
            button.Click+=delegate {
                item.Selected=!item.Selected;
                if(tab==2){RefreshPicks();}else{PaintPick(item);Summary();}
            };
            cards[item]=button;PaintPick(item);return button;
        }
        void RefreshPicks()
        {
            if(tab!=2){Refresh(false);return;}
            string prior=scope, term=search.Text;
            int oldPage=page;
            SetTab(2);
            if (jumps.ContainsKey(prior)) scope=prior;
            rendering=true;search.Text=term;rendering=false;page=oldPage;
            Refresh(false);
        }
        void Refresh(bool first)
        {
            if (rendering) return;
            rendering=true;
            if(first)page=0;
            Label("Prompt").Visibility=search.Text==""?Visibility.Visible:Visibility.Collapsed;
            Action("ClearSearch").Visibility=search.Text==""?Visibility.Collapsed:Visibility.Visible;
            Label("Title").Text=scope!=""?scope:tab==0?"All racers":tab==1?"All tracks":"My picks";
            Action("Style").Content=(engine==""?"All engines":engine)+"    ▾";
            foreach (var pair in jumps)
            {
                bool active=pair.Key==scope;
                pair.Value.Background=active?Ink("#284364"):Brushes.Transparent;
                pair.Value.BorderBrush=active?Ink("#386184"):Brushes.Transparent;
                var text=(TextBlock)((DockPanel)pair.Value.Content).Children[1];
                text.Foreground=active?Gold:Ink("#D2DEEE");
                text.FontWeight=active?FontWeights.SemiBold:FontWeights.Normal;
            }
            var hide=View<CheckBox>("HideInstalled");
            hide.Visibility=library.Game==null || tab==2?Visibility.Collapsed:Visibility.Visible;
            matches=library.Filter(tab,scope,search.Text,engine,tab!=2 && hide.IsChecked==true).ToArray();
            Resize();
            pages=Math.Max(1,(matches.Length+stride-1)/stride);
            page=Math.Max(0,Math.Min(pages-1,page));
            tiles.Children.Clear(); cards.Clear();
            foreach (var item in matches.Skip(page*stride).Take(stride)) tiles.Children.Add(Tile(item));
            bool empty=matches.Length==0, zero=tab==2 && !library.Items.Any(x=>x.Selected);
            View<StackPanel>("Empty").Visibility=empty?Visibility.Visible:Visibility.Collapsed;
            Label("EmptyText").Text=zero?"No picks yet":"No matches";
            Action("Reset").Content=zero?"Browse racers":"Reset filters";
            string kind=tab==2?"selected":tab==0?"racer":"track";
            Label("Showing").Text=empty?"0 matches":matches.Length==1?"1 "+kind:
                (page*stride+1)+"–"+Math.Min((page+1)*stride,matches.Length)+" of "+matches.Length+" "+kind+(tab==2?"":"s");
            Action("Prev").IsEnabled=page>0;
            Action("Next").IsEnabled=page+1<pages;
            Label("Page").Text=empty?"":"Page  "+(page+1)+"  /  "+pages;
            Summary();rendering=false;
        }
        Choice[] Picks(bool install)
        {
            return library.Items.Where(x=>x.Selected && (!install || !x.InGame)).Select(x=>x.At(quality)).ToArray();
        }
        void SetQuality(int level)
        {
            quality = level;
            foreach (var card in cards) card.Value.ToolTip=card.Key.At(quality).Description;
            Summary();
        }
        void ShowQuality(bool active, bool older)
        {
            View<StackPanel>("ModelOptions").Visibility=active ? Visibility.Visible : Visibility.Collapsed;
            if (!active) return;
            for (int i = 1; i <= 3; i++)
            {
                var btn = Action("Quality"+QualityNames[i]);
                bool chosen = quality == i;
                btn.Background = chosen ? Mint : Ink("#22354B");
                btn.Foreground = chosen ? Navy : Brushes.White;
                System.Windows.Automation.AutomationProperties.SetName(btn, QualityNames[i]+(chosen?", selected":""));
            }
            Label("QualityNote").Text=older ? QualityNames[quality]+" only on older games" :
                quality == 1 ? "Low only  ·  Smallest download" :
                quality == 2 ? "Includes Low" : "Includes Medium and Low";
        }
        void Summary()
        {
            var selected=Picks(false);
            int racers=selected.Count(x=>x.Group.Racers);
            int characters=library.Items.Count(x=>x.Group.Racers);
            PaintTab("Racers",0,"Racers",characters);
            PaintTab("Tracks",1,"Tracks",library.Items.Count-characters);
            PaintTab("Picks",2,"My picks",selected.Length);
            bool compactWindow=window.ActualHeight<700;
            bool shortWindow=window.ActualHeight<655;
            Label("QualityNote").Visibility=shortWindow ? Visibility.Collapsed : Visibility.Visible;
            Action("Install").Height=shortWindow?36:43;
            Action("Export").Height=shortWindow?32:37;
            View<StackPanel>("ModelOptions").Margin=new Thickness(0,shortWindow?4:10,0,0);
            Label("CountsInline").Visibility=compactWindow ? Visibility.Visible : Visibility.Collapsed;
            Label("CountsInline").Text=Qty(racers,"racer")+"   /   "+Qty(selected.Length-racers,"track");
            View<Grid>("CountsFull").Visibility=compactWindow ? Visibility.Collapsed : Visibility.Visible;
            Label("RacerCount").Text=racers.ToString();
            Label("TrackCount").Text=(selected.Length-racers).ToString();
            var groups=selected.GroupBy(e=>e.Group).OrderByDescending(g=>g.Key.Racers).ThenBy(g=>g.Key.title);
            long total=groups.Sum(g=>g.Key.count==g.Count()?g.Key.size:g.Sum(c=>c.Compressed));
            Label("Packed").Text=Library.Size(total);
            if(library.OnDemand)
            {
                long toInstall=selected.Where(e=>!e.InGame).Sum(e=>e.Compressed);
                Label("Cost").Text=library.Game==null?"Download":"New downloads";
                Label("Packed").Text=Library.Size(library.Game==null?total:toInstall);
                Action("Export").ToolTip="Save all selected ZIPs, including installed content ("+Library.Size(total)+").";
            }
            var old=View<CheckBox>("OlderZips");
            bool compact=selected.Any(e=>e.Group.CanExpand);
            View<CheckBox>("Compress").Visibility=selected.Any(e=>!e.Group.Racers && !e.InGame)?
                Visibility.Visible:Visibility.Collapsed;
            old.Visibility=compact?Visibility.Visible:Visibility.Collapsed;
            bool expandZips=compact && old.IsChecked==true;
            bool older=library.Game==null?expandZips:library.OlderGame;
            ShowQuality(library.Items.Any(x=>x.Levels!=null && (tab==0 || x.Selected)), older);
            if(!library.OnDemand && expandZips) Label("Packed").Text="Larger ZIPs";
            Label("SizeTitle").Text=older && compact?"Older game size":library.Game==null?"Installed size":"Space needed";
            Label("Expanded").Text=Library.Size(selected.Where(e=>!e.InGame).Sum(x=>x.Space(older)));
            Label("Guide").Text=tab==1?"Choose tracks individually or select the whole list.":"Choose individual racers or select a whole game’s roster.";
            Label("Guide").Visibility=selected.Length==0?Visibility.Visible:Visibility.Collapsed;
            Label("Game").Text=library.Game==null?"Choose game folder":"Change game folder";
            Action("Destination").ToolTip=library.Game??"Choose Play CTR Funlimited.exe or the earlier Play CTR Unlimited.exe in the game folder.";
            Action("AllShown").Content=matches.Length==1?(matches[0].Selected?"Deselect":"Select"):
                matches.Length>0 && matches.All(x=>x.Selected)?"Deselect all "+matches.Length:"Select all "+(matches.Length>0?matches.Length.ToString():"");
            Action("AllShown").IsEnabled=matches.Length>0;
            Action("AllShown").ToolTip="Applies to all matching results across pages.";
            var list=View<StackPanel>("Chosen");
            list.Children.Clear();
            var summary=selected.GroupBy(e=>e.Group.Racers?"game:"+e.Origin:"track:"+e.id)
                .OrderByDescending(g=>g.First().Group.Racers).ThenBy(g=>g.First().Group.title);
            foreach (var group in summary)
            {
                var key=group.First().Group;
                var row=new DockPanel{ Margin=new Thickness(0,0,0,6) };
                var unpick=new Button{Content="×",FontSize=16,Padding=new Thickness(6,1,6,3),
                    Background=Brushes.Transparent,Foreground=Sky,ToolTip="Remove "+key.title+" from picks"};
                Choice[] batch=group.ToArray();
                unpick.Click+=delegate { foreach(var e in batch)(e.Primary ?? e).Selected=false;RefreshPicks(); };
                Right(row,unpick);
                string label=key.Racers && batch.Length==1 ? batch[0].name : key.title;
                var desc=new StackPanel{VerticalAlignment=VerticalAlignment.Center,ToolTip=String.Join(", ",batch.Select(e=>e.name))};
                desc.Children.Add(Text(label,Brushes.White,13,true));
                string category=key.Racers?(batch.Length==1?key.title:Qty(batch.Length,"racer")):"Track";
                desc.Children.Add(Text(category+"  ·  "+Library.Size(batch.Sum(e=>e.Space(older))),Sky,11,false));
                row.Children.Add(desc);list.Children.Add(row);
            }
            int newCount=selected.Count(e=>!e.InGame);
            Action("Install").Content=selected.Length>0 && newCount==0 ? "Already installed" :
                newCount>0 && newCount<selected.Length?"Install "+newCount+" new":"Install picks";
            Action("Install").IsEnabled=newCount!=0;
            Action("Export").IsEnabled=Action("Clear").IsEnabled=selected.Length>0;
            Action("Export").Content=expandZips?"Save compatible ZIPs":library.OnDemand?"Download ZIPs":"Save pack ZIPs";
            Label("Status").Text=library.Warnings.Count>0 ? Qty(library.Warnings.Count,"unavailable pack")+". Check the ZIP files in this library." :
                library.Game!=null ? "Game   /   "+library.Game : library.OnDemand ?
                "Only your picks will download. Install them here or save the ZIPs for Install Packs.exe." :
                library.Items.Count==0 ? "For first-time setup, run Play CTR Funlimited.exe with your own US BIN." :
                "Local packs   /   Choose a game folder to install or save ZIPs for Install Packs.exe.";
        }
        void PageBy(int jump)
        {
            if(page+jump>=0 && page+jump<pages){page+=jump;Refresh(false);}
        }
        void SelectMatches()
        {
            bool select=matches.Any(x=>!x.Selected);
            foreach(var e in matches)e.Selected=select;
            RefreshPicks();
        }
        void Clear()
        {
            foreach(var e in library.Items)e.Selected=false;
            RefreshPicks();
        }
        bool ChooseGame()
        {
            var picker = new OpenFileDialog { Title="Choose your game launcher", CheckFileExists=true,
                Filter="Game launcher|Play CTR Funlimited.exe;Play CTR Unlimited.exe", Multiselect=false };
            if(picker.ShowDialog(window)!=true) return false;
            try
            {
                library.SetGame(FilePath.GetDirectoryName(picker.FileName));
                View<CheckBox>("OlderZips").IsChecked=library.OlderGame;
                Refresh(false);
                return true;
            }
            catch(Exception ex){Alert(ex.Message);return false;}
        }
        void Alert(string message)
        {
            MessageBox.Show(window,message,"CTR Funlimited  /  Pack Garage",MessageBoxButton.OK,MessageBoxImage.Warning);
        }
        void Run(bool install)
        {
            if(busy) return;
            if(install && library.Game==null && !ChooseGame())return;
            var items=Picks(install);
            if(items.Length==0){Alert("All selected folders are already present. No files have been changed.");return;}
            var plan=Qty(items.Count(e=>e.Group.Racers),"racer")+" and "+Qty(items.Count(e=>!e.Group.Racers),"track");
            if (items.Any(x=>x.Levels!=null || x.Primary!=null)) plan+=" ("+QualityNames[quality]+" models)";
            string game=install?library.Game:null, export=null;
            bool compress=install && items.Any(i=>!i.Group.Racers) && View<CheckBox>("Compress").IsChecked==true;
            bool oldZips=!install && items.Any(i=>i.Group.CanExpand) && View<CheckBox>("OlderZips").IsChecked==true;
            if(install)
            {
                string confirm=(library.OnDemand?"Download and install ":"Install ")+plan+"?\n\n";
                if(library.OnDemand)confirm+="Download    "+Library.Size(items.Sum(x=>x.Compressed))+"\n";
                confirm+="Space needed    "+Library.Size(items.Sum(x=>x.Space(library.OlderGame)))+
                    "\n\n"+game+"\n\nClose the game before installing. Existing folders will be left in place.";
                if(compress)confirm+="\n\nWindows will try to compress the new track data after installing. The full size is needed during setup.";
                if(library.OlderGame && items.Any(i=>i.Group.Compact))
                    confirm+="\n\nRacers will be expanded for this game. No upgrade is needed.";
                if(MessageBox.Show(window,confirm,"Confirm installation",MessageBoxButton.OKCancel,MessageBoxImage.Question,MessageBoxResult.Cancel)!=MessageBoxResult.OK)return;
            }
            else
            {
                using(var folder=new Forms.FolderBrowserDialog { Description=library.OnDemand?"Save the selected ZIPs inside a new folder.":"Save private pack ZIPs inside a new folder. Only share content you have permission to distribute." })
                {
                    if(folder.ShowDialog()!=Forms.DialogResult.OK)return;
                    export=folder.SelectedPath;
                }
            }
            Work(install?"Installing your picks":library.OnDemand?"Downloading picks":"Saving pack ZIPs",
                true, report => Transfer.Run(items,game,export,report,()=>stop,oldZips,compress), result => {
                    string message=install?"Installed "+plan+". Start the game to see your picks.":
                        "Saved "+plan+" to\n"+result+"\n\nShare the ZIPs together. Open their folder in Browse Packs.exe or select the ZIPs in Install Packs.exe.";
                    if(compress)
                    {
                        string note=result.Split('\n').LastOrDefault(s=>s.StartsWith("Track data on disk", StringComparison.Ordinal));
                        if(note!=null) message+="\n\n"+note;
                    }
                    MessageBox.Show(window,message,"Your picks are ready",MessageBoxButton.OK,MessageBoxImage.Information);
                });
        }

        void Work(string caption, bool canStop, Func<Action<int,string>,string> run, Action<string> complete, Action<string> onError=null)
        {
            if(busy)return;
            busy=true; stop=false;
            Action("Stop").IsEnabled=canStop; Action("Stop").Content=canStop?"Cancel":"Reading…";
            View<Grid>("Body").IsEnabled=View<Grid>("Welcome").IsEnabled=Action("OpenDrive").IsEnabled=false;
            View<StackPanel>("Tabs").IsEnabled=Action("OpenFolder").IsEnabled=false;
            View<Grid>("ProgressOverlay").Visibility=Visibility.Visible;
            View<ProgressBar>("Progress").IsIndeterminate=!canStop;
            View<ProgressBar>("Progress").Value=0;
            Label("ProgressTitle").Text=caption;
            Label("ProgressDetail").Text=startingDrive?"Loading names and previews from Google Drive":
                canStop?"Checking your choices":"Reading names and previews";
            var worker=new BackgroundWorker{WorkerReportsProgress=true};
            worker.DoWork+=delegate(object s,DoWorkEventArgs e) {
                int last=-1;
                string detail="";
                e.Result=run((n,msg)=>{
                    if(n!=last || detail!=msg) {worker.ReportProgress(n,msg);last=n;detail=msg;}
                });
            };
            worker.ProgressChanged+=delegate(object s,ProgressChangedEventArgs e) {
                View<ProgressBar>("Progress").Value=e.ProgressPercentage;
                Label("ProgressDetail").Text=e.ProgressPercentage+"%    "+(string)e.UserState;
            };
            worker.RunWorkerCompleted+=delegate(object s,RunWorkerCompletedEventArgs e) {
                worker.Dispose();busy=false;
                View<Grid>("ProgressOverlay").Visibility=Visibility.Collapsed;
                View<Grid>("Body").IsEnabled=View<Grid>("Welcome").IsEnabled=Action("OpenDrive").IsEnabled=View<StackPanel>("Tabs").IsEnabled=Action("OpenFolder").IsEnabled=true;
                try{library.SetGame(library.Game);}catch(Exception){library.SetGame(null);}
                Refresh(false);
                if(e.Error!=null)
                {
                    if(onError!=null) { onError(stop?"Stopped. Your current library is unchanged.":e.Error.Message); return; }
                    if(e.Error is OperationCanceledException)
                        MessageBox.Show(window,e.Error.Message,"Stopped",MessageBoxButton.OK,MessageBoxImage.Information);
                    else Alert(e.Error.Message);
                    return;
                }
                complete((string)e.Result);
            };
            worker.RunWorkerAsync();
        }

        void OpenFolder()
        {
            if(busy)return;
            using(var folder=new Forms.FolderBrowserDialog { Description="Select the folder containing the pack ZIPs. Leave the ZIPs closed.", ShowNewFolderButton=false })
            {
                if(folder.ShowDialog()==Forms.DialogResult.OK)ReadFolder(folder.SelectedPath);
            }
        }

        void ReadFolder(string folder)
        {
            if(busy)return;
            Library next=null;
            Work("Opening pack folder",false, report=>{
                next=Library.OpenFolder(folder);
                next.SetGame(library.Game);
                return null;
            },result=>UseLibrary(next));
        }

        void UseLibrary(Library next)
        {
            var picked=new HashSet<string>(library.Items.Where(x=>x.Selected).Select(x=>x.id));
            foreach(var item in next.Items)item.Selected=picked.Contains(item.id);
            library=next;
            driveInput.Clear();
            View<CheckBox>("HideInstalled").IsChecked=false;
            ShowLibrary();
        }

        void Hint(string error)
        {
            Label("LinkInfo").Text=error??driveHelp;
            Label("LinkInfo").Foreground=error==null?Sky:Ink("#FFB097");
        }

        void UpdateDriveOptions()
        {
            bool pinned=driveInput.Text.Contains("#garage=");
            bool remember=View<CheckBox>("RememberLink").IsChecked==true;
            var follow=View<CheckBox>("FollowUpdates");
            follow.Visibility=pinned && remember ? Visibility.Visible : Visibility.Collapsed;
            bool saved=savedLink!=null;
            bool same=saved && driveInput.Text.Trim()==savedLink.ShareUrl;
            bool bundled=saved && defaultLink!=null && savedLink.ShareUrl==defaultLink.ShareUrl;
            Action("BrowseLink").Content=same ? "Refresh" : "Browse";
            Action("DefaultLink").Visibility=defaultLink!=null && !bundled ? Visibility.Visible : Visibility.Collapsed;
            Action("ForgetLink").Visibility=saved || unreadableBookmark ? Visibility.Visible : Visibility.Collapsed;
            Action("ForgetLink").Content=bundled ? "Stop auto-load" : "Forget link";
            Action("ForgetLink").ToolTip="Stop opening Drive at startup and clear your saved link. Installed packs stay in place.";
            Hint(null);
            if (pinned && remember)
            {
                Label("LinkInfo").Text=follow.IsChecked==true ?
                    "This version will be verified first. Future refreshes will trust the owner's latest catalogue." :
                    "This link checks a specific version. Select Follow updates to save the file link instead.";
            }
            else if (same && remember)
            {
                Label("LinkInfo").Text="Only the catalogue refreshes at startup. Choose packs to download them.";
            }
            else if (!remember && saved)
            {
                Label("LinkInfo").Text="Browse once. Your current startup library will stay the same.";
            }
        }

        void LoadBookmark()
        {
            View<CheckBox>("RememberLink").Visibility=bookmark==null ? Visibility.Collapsed : Visibility.Visible;
            if (bookmark==null) { return; }
            try { savedLink=bookmark.Load(defaultLink); }
            catch (Exception) { unreadableBookmark=true; }
        }

        bool SaveBookmark(DriveLink link)
        {
            if (bookmark==null) { return false; }
            if (!unreadableBookmark && savedLink!=null && link!=null && savedLink.ShareUrl==link.ShareUrl)
            {
                return true;
            }
            try
            {
                if (link!=null && defaultLink!=null && link.ShareUrl==defaultLink.ShareUrl)
                {
                    bookmark.UseDefault();
                }
                else { bookmark.Save(link); }
                savedLink=link;
                unreadableBookmark=false;
                return true;
            }
            catch (Exception) { return false; }
        }

        void ForgetDrive()
        {
            if (!SaveBookmark(null))
            {
                Hint("Windows could not clear the saved link. Check your local app data folder.");
                return;
            }
            driveInput.Clear();
            UpdateDriveOptions();
            Label("LinkInfo").Text="Automatic loading is off. Your installed packs are unchanged.";
            driveInput.Focus();
        }

        void BrowseDrive(bool startup=false)
        {
            if (busy) { return; }
            DriveLink link;
            try { link=DriveLink.Parse(driveInput.Text); }
            catch(Exception e) { Hint(e.Message);driveInput.Focus();driveInput.SelectAll();return; }
            bool remember=!startup && bookmark!=null && View<CheckBox>("RememberLink").IsChecked==true;
            bool follow=link.Digest!=null && View<CheckBox>("FollowUpdates").IsChecked==true;
            startingDrive=startup;
            Hint(null);
            Library next=null;
            Work(startup?"Refreshing pack catalogue":"Opening Google Drive",true, report=>{
                next=new DriveLibrary(readDrive,()=>stop).Browse(link,report);
                next.SetGame(library.Game);
                return null;
            },result=>{
                startingDrive=false;
                if (stop) { Hint("Stopped. Your startup library is unchanged."); return; }
                var target=follow ? new DriveLink(link.Id,link.Key) : link;
                bool saveFailed=remember && !SaveBookmark(target);
                UseLibrary(next);
                if (saveFailed) { Alert("The library opened, but Windows could not save the link for next time."); }
            },message=>{
                startingDrive=false;
                Hint(message);
                driveInput.Focus();
                driveInput.SelectAll();
            });
        }

        void Sources(bool show)
        {
            bool empty=library.Items.Count==0;
            show=show || empty;
            Action("BackToPicks").Visibility=empty?Visibility.Collapsed:Visibility.Visible;
            View<Grid>("Welcome").Visibility=show?Visibility.Visible:Visibility.Collapsed;
            View<Grid>("Body").Visibility=View<StackPanel>("Tabs").Visibility=
                Action("OpenDrive").Visibility=Action("OpenFolder").Visibility=
                show?Visibility.Collapsed:Visibility.Visible;
            Label("Channel").Text=show?"":library.Drive?"DRIVE":library.OnDemand?"ONLINE":"LOCAL";
            if(show)
            {
                View<CheckBox>("RememberLink").IsChecked=bookmark!=null;
                driveInput.Text=savedLink==null ? "" : savedLink.ShareUrl;
                UpdateDriveOptions();
                if (unreadableBookmark) { Hint("Could not read the saved link. Choose a library or forget the link."); }
                driveInput.Focus();
                driveInput.SelectAll();
            }
            else driveInput.Clear();
        }

        void ShowLibrary()
        {
            Sources(false);
            Label("Cost").Text=library.OnDemand?"Download":"ZIPs (est.)";
            SetTab(library.Items.Count==0 || library.Items.Any(c=>c.Group.Racers)?0:1);
            Action("OpenFolder").ToolTip=library.Root??"Choose a folder of pack ZIPs.";
            if (library.Warnings.Count>0)
                Alert("Skipped "+library.Warnings.Count+" pack(s).\n\n"+String.Join("\n",library.Warnings.Take(8)));
        }

        void StorageMenu()
        {
            if(busy || (library.Game==null && !ChooseGame()))return;
            var menu=new ContextMenu { PlacementTarget=Action(View<Grid>("Welcome").IsVisible?"WelcomeStorage":"Storage"), Placement=PlacementMode.Bottom };
            var selected=library.Items.Where(e=>e.Selected && !e.Group.Racers && e.InGame).Select(e=>e.folder).ToArray();
            string scopeLabel=selected.Length>0 ? Qty(selected.Length,"selected installed track") : "all installed add-on tracks";
            foreach(bool shrink in new[]{true,false})
            {
                bool compress=shrink;
                string caption=(compress?"Compress ":"Restore ")+scopeLabel;
                var option=new MenuItem { Header=caption };
                option.Click+=delegate{
                    string text=caption+" in\n"+library.Game+"?\n\nClose the game first. "+
                        (compress?"Windows LZX can save disk space on local NTFS drives. You can restore the files here later.":
                                  "Remove Windows LZX compression. This can require more free space.")+
                        "\n\nOnly track data changes. The game disc, settings, racers and ZIPs are left alone.";
                    if(MessageBox.Show(window,text,"Track storage",MessageBoxButton.OKCancel,MessageBoxImage.Question,MessageBoxResult.Cancel)!=MessageBoxResult.OK)return;
                    Work(compress?"Compressing tracks":"Restoring tracks",true,
                        report=>TrackStorage.Change(library.Game, selected.Length>0?selected:null, compress, report, ()=>stop),
                        result=>MessageBox.Show(window,result,"Track storage",MessageBoxButton.OK,MessageBoxImage.Information));
                };
                menu.Items.Add(option);
            }
            menu.IsOpen=true;
        }
        void EngineMenu()
        {
            var menu=new ContextMenu { PlacementTarget=Action("Style"), Placement=PlacementMode.Bottom };
            foreach(var flavour in Engines)
            {
                var item=new MenuItem { Header=flavour==""?"All engines":flavour, IsChecked=engine==flavour };
                string value=flavour;
                item.Click+=delegate{engine=value;Refresh(true);};
                menu.Items.Add(item);
            }
            menu.IsOpen=true;
        }
        public Picker(Library data) : this(data,null) { }
        internal Picker(Library data,DriveLibrary.Read reader,DriveBookmark settings=null,DriveLink bundled=null,bool autoOpen=true)
        {
            library=data;
            bookmark=settings;
            defaultLink=bundled;
            using (var src=Assembly.GetExecutingAssembly().GetManifestResourceStream("Library.xaml"))
                window=(Window)XamlReader.Load(src);
            window.Width=Math.Min(window.Width,SystemParameters.WorkArea.Width-20);
            window.Height=Math.Min(window.Height,SystemParameters.WorkArea.Height-22);
            tiles=View<UniformGrid>("Tiles");
            search=View<TextBox>("Search");
            driveInput=View<TextBox>("DriveInput");
            driveHelp=Label("LinkInfo").Text;
            driveHttp=new DriveHttp(()=>stop);
            readDrive=reader??driveHttp.Open;
            driveInput.TextChanged+=delegate {
                View<CheckBox>("FollowUpdates").IsChecked=false;
                UpdateDriveOptions();
                Label("LinkHint").Visibility=driveInput.Text.Length==0?Visibility.Visible:Visibility.Collapsed;
            };
            driveInput.KeyDown+=delegate(object o,KeyEventArgs e){
                if(e.Key==Key.Enter){BrowseDrive();e.Handled=true;}
            };
            Hook("OpenDrive",()=>Sources(true));
            Hook("BackToPicks",()=>{Sources(false);Refresh(false);});
            Hook("PasteLink",()=>{
                try {driveInput.Text=Clipboard.GetText().Trim();driveInput.Focus();driveInput.SelectAll();}
                catch(System.Runtime.InteropServices.ExternalException) {Hint("Could not paste. Try Ctrl+V in the link box.");}
            });
            Hook("BrowseLink",()=>BrowseDrive());
            Hook("ForgetLink",ForgetDrive);
            Hook("DefaultLink",()=>{
                View<CheckBox>("RememberLink").IsChecked=true;
                driveInput.Text=defaultLink.ShareUrl;
                UpdateDriveOptions();
                BrowseDrive();
            });
            View<CheckBox>("RememberLink").Click+=delegate { UpdateDriveOptions(); };
            View<CheckBox>("FollowUpdates").Click+=delegate { UpdateDriveOptions(); };
            Hook("Stop",()=>{stop=true;driveHttp.Cancel();Action("Stop").IsEnabled=false;Action("Stop").Content="Stopping…";});
            Hook("Racers",()=>SetTab(0));Hook("Tracks",()=>SetTab(1));Hook("Picks",()=>SetTab(2));
            Hook("Style",EngineMenu);
            Hook("QualityLow",()=>SetQuality(1));
            Hook("QualityMedium",()=>SetQuality(2));
            Hook("QualityHigh",()=>SetQuality(3));
            Hook("Prev",()=>PageBy(-1));Hook("Next",()=>PageBy(1));
            Hook("AllShown",SelectMatches);
            Hook("Clear",Clear);
            Hook("OpenFolder",OpenFolder);
            Hook("WelcomeOpen",OpenFolder);
            Hook("WelcomeStorage",StorageMenu);
            Hook("Storage",StorageMenu);
            Hook("Reset",()=>{View<CheckBox>("HideInstalled").IsChecked=false; SetTab(tab==2 && !library.Items.Any(x=>x.Selected)?0:tab);});
            Hook("ClearSearch",()=>{search.Clear();search.Focus();});
            Hook("Destination",()=>ChooseGame());
            Hook("Install",()=>Run(true));
            Hook("Export",()=>Run(false));
            View<CheckBox>("OlderZips").Click+=delegate{Summary();};
            View<CheckBox>("HideInstalled").Click+=delegate{Refresh(true);};
            search.TextChanged+=delegate{if(!rendering)Refresh(true);};
            window.PreviewKeyDown+=delegate(object s, KeyEventArgs e){
                if(busy)return;
                if(e.Key==Key.O && Keyboard.Modifiers==ModifierKeys.Control){OpenFolder();e.Handled=true;return;}
                if(e.Key==Key.L && Keyboard.Modifiers==ModifierKeys.Control){Sources(true);e.Handled=true;return;}
                if(View<Grid>("Welcome").IsVisible)
                {
                    if(e.Key==Key.Escape && library.Items.Count>0){Sources(false);Refresh(false);e.Handled=true;}
                    return;
                }
                if(e.Key==Key.F && Keyboard.Modifiers==ModifierKeys.Control){search.Focus();search.SelectAll();e.Handled=true;}
                if(e.Key==Key.Escape && search.Text!=""){search.Clear();e.Handled=true;}
                if(e.Key==Key.PageDown){PageBy(1);e.Handled=true;}
                if(e.Key==Key.PageUp){PageBy(-1);e.Handled=true;}
            };
            tiles.PreviewMouseWheel+=delegate(object s,MouseWheelEventArgs e){PageBy(e.Delta>0?-1:1);e.Handled=true;};
            resize.Tick+=delegate{resize.Stop();Refresh(false);};
            window.SizeChanged+=delegate{if(window.IsLoaded){resize.Stop();resize.Start();}};
            window.AllowDrop=true;
            window.Drop+=delegate(object sender,DragEventArgs e) {
                var paths=e.Data.GetData(DataFormats.FileDrop) as string[];
                if(paths!=null && paths.Length==1 && Directory.Exists(paths[0])) ReadFolder(paths[0]);
            };
            window.Loaded+=delegate{
                LoadBookmark();
                ShowLibrary();
                if (autoOpen && savedLink!=null)
                {
                    Sources(true);
                    BrowseDrive(true);
                }
            };
            window.Closing+=delegate(object s,CancelEventArgs e){
                if (startingDrive) { stop=true; driveHttp.Cancel(); }
                else { e.Cancel=busy; }
            };
            window.Closed+=delegate{resize.Stop();};
        }

        [STAThread]
        static int Main(string[] args)
        {
            try
            {
#if HOSTED
                System.Net.ServicePointManager.SecurityProtocol=System.Net.SecurityProtocolType.Tls12;
                var library=new Library(new Distribution(Distribution.GetRelease,"reviewed"));
#else
                string source=args.Length==1 ? FilePath.GetFullPath(args[0]) : AppDomain.CurrentDomain.BaseDirectory;
                var library=new Library();
                if (args.Length==1 || File.Exists(FilePath.Combine(source,"catalog.json")) || File.Exists(FilePath.Combine(source,Distribution.IndexName)) ||
                    Directory.EnumerateFiles(source,"tracks-*.zip").Any() || Directory.EnumerateFiles(source,"characters-*.zip").Any())
                {
                    try { library=Library.OpenFolder(source); }
                    catch(Exception error) { library.Warnings.Add(error.Message); }
                }
#endif
                string root=AppDomain.CurrentDomain.BaseDirectory;
                if((File.Exists(FilePath.Combine(root,"Play CTR Funlimited.exe")) ||
                    File.Exists(FilePath.Combine(root,"Play CTR Unlimited.exe"))) && PackReader.IsGame(root) &&
                    File.Exists(FilePath.Combine(root,"game","crash_team_racing_expanded.exe")))library.SetGame(root);
                var app=new Application();
#if HOSTED
                var picker=new Picker(library);
#else
                var picker=new Picker(library,null,DriveBookmark.CurrentUser(),DriveLink.Bundled(),args.Length==0);
#endif
                return app.Run(picker.window);
            }
            catch(Exception ex)
            {
                MessageBox.Show(ex.GetBaseException().Message,"CTR Funlimited  /  Pack Garage",MessageBoxButton.OK,MessageBoxImage.Warning);
                return 1;
            }
        }
    }
}
