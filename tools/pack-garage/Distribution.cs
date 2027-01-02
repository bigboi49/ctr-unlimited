// Versioned, content-only library for a future approved GitHub release.
// The local browser never contacts a server. The hosted build has one fixed
// public source. No archive or catalogue supplies a host, command or executable.
using System;
using System.IO;
using System.IO.Compression;
using System.Net;
using System.Runtime.Serialization;
using System.Runtime.Serialization.Json;
using System.Text.RegularExpressions;

namespace Unlimited
{
    [DataContract] internal sealed class Book
    {
        [DataMember] public string format {get;set;}
        [DataMember] public string channel {get;set;}
        [DataMember] public string tag {get;set;}
        [DataMember] public Collection[] packs {get;set;}
    }
    internal sealed class Distribution
    {
        internal const string IndexName="pack-index.zip";
        const int Limit=16*1024*1024;
        readonly Func<string,string,Stream> open;
        readonly string expected;
        string release;
        internal Distribution(Func<string,string,Stream> read,string channel)
        {
            open=read;
            expected=channel;
        }
        internal void ReadIndex(Action<Collection,ZipArchive> read)
        {
            using (var local=new MemoryStream())
            {
                using (var source=open("latest", IndexName))
                {
                    byte[] chunk=new byte[65536];
                    int n;
                    while((n=source.Read(chunk,0,chunk.Length))>0)
                    {
                        Library.Check(local.Length + n <= Limit,"Oversized pack index.");
                        local.Write(chunk,0,n);
                    }
                }
                local.Position=0;
                using (var zip=new ZipArchive(local,ZipArchiveMode.Read))
                {
                    Library.Check(zip.Entries.Count>=1 && zip.Entries.Count<=2001,"Unexpected library index.");
                    var paths=new System.Collections.Generic.HashSet<string>(StringComparer.OrdinalIgnoreCase);
                    long bytes=0;
                    foreach(var asset in zip.Entries)
                    {
                        bytes+=asset.Length;
                        Library.Check(asset.Length>0 && bytes<=32*1024*1024 && paths.Add(asset.FullName) &&
                            (asset.FullName=="catalog.json" || Regex.IsMatch(asset.FullName,
                              @"\Aassets/(?:characters/[a-zA-Z0-9][a-zA-Z0-9_-]{0,89}/icon/(?:palette|pixels)\.bin|tracks/[a-zA-Z0-9][a-zA-Z0-9_-]{0,89}/preview\.jpg)\z")),
                            "Unexpected entry in the catalogue.");
                    }
                    var item=zip.GetEntry("catalog.json");
                    Library.Check(item!=null && item.Length>0 && item.Length<8*1024*1024,"Missing catalogue.");
                    Book data;
                    using (var s=item.Open())
                        data=(Book)new DataContractJsonSerializer(typeof(Book)).ReadObject(s);
                    Library.Check(data!=null && (data.format=="ctr-unlimited-browser-v1" || data.format=="ctr-unlimited-browser-v2") &&
                        data.channel==expected &&
                        data.packs!=null && data.packs.Length>0 && data.packs.Length<=999 &&
                        !String.IsNullOrEmpty(data.tag) && Regex.IsMatch(data.tag,@"\Apacks-[a-z0-9][a-z0-9.-]{0,61}\z") && !data.tag.Contains(".."),
                        "This catalogue is incompatible with this browser.");
                    release=data.tag;
                    foreach(var pack in data.packs)
                    {
                        Library.Check(pack!=null && pack.count==1 && pack.size>0 && pack.size<2147483648L &&
                            pack.installed>0 && pack.installed<=4L*1024*1024*1024,"Invalid pack sizes.");
                        Library.Check((pack.quality==0 && pack.levels==null) || data.format=="ctr-unlimited-browser-v2",
                            "Unexpected quality data.");
                        pack.Provider=this;
                        read(pack,zip);
                    }
                }
            }
        }
        internal void Fetch(Collection pack,string dest,Action<int> progress)
        {
            Library.Check(pack.Provider==this && !String.IsNullOrEmpty(release),"Unknown library version.");
            string tag=release+(pack.quality==1?"-low":pack.quality==2?"-medium":"");
            using (var source=open(tag,pack.file))
            using (var output=new FileStream(dest,FileMode.CreateNew,FileAccess.Write,FileShare.None))
            {
                byte[] buffer=new byte[128*1024];
                int n,previous=-1;
                while((n=source.Read(buffer,0,buffer.Length))>0)
                {
                    Library.Check(output.Length+n<=pack.size,"Larger than the expected ZIP.");
                    output.Write(buffer,0,n);
                    int pct=(int)(output.Length*100/pack.size);
                    if(pct!=previous){progress(pct);previous=pct;}
                }
                Library.Check(output.Length==pack.size,"Incomplete download. Try this selection again.");
            }
        }
#if HOSTED || TEST_LIBRARY
        const string Source="https://github.com/bigboi49/ctr-unlimited-packs/releases/";
        internal static Stream GetRelease(string tag,string file)
        {
            return PublicFile(new Uri(Source+(tag=="latest"?"latest/download/":"download/"+tag+"/")+file));
        }
        internal static Stream PublicFile(Uri address)
        {
            for(int i=0;i<6;i++)
            {
                string h=address.Host;
                Library.Check(address.Scheme==Uri.UriSchemeHttps && address.IsDefaultPort && address.UserInfo=="" &&
                    (h=="github.com" || h=="release-assets.githubusercontent.com" ||
                     h=="objects.githubusercontent.com" || h=="objects-origin.githubusercontent.com"),
                    "Unexpected download location.");
                var req=(HttpWebRequest)WebRequest.Create(address);
                req.Method="GET";
                req.UserAgent="CTR-Unlimited-Pack-Garage/1";
                req.AutomaticDecompression=DecompressionMethods.None;
                req.AllowAutoRedirect=false;
                req.Timeout=30000;req.ReadWriteTimeout=30000;
                req.UseDefaultCredentials=false;
                var response=(HttpWebResponse)req.GetResponse();
                if(response.StatusCode==HttpStatusCode.OK) return response.GetResponseStream();
                using(response)
                {
                    var redirect=response.Headers["Location"];
                    Library.Check((int)response.StatusCode>=300 && (int)response.StatusCode<400 && !String.IsNullOrEmpty(redirect),
                                  "Could not find this release.");
                    address=new Uri(address,redirect);
                }
            }
            throw new IOException("Too many redirects from the release.");
        }
#endif
    }
}
