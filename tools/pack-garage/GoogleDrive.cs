// A library owner builds one small ZIP on Drive. It contains the ordinary
// preview index and a table of Google file IDs. The public client needs no
// account, cookies, project keys, directory scraping or third-party server.
using System;
using System.Collections.Generic;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Net;
using System.Runtime.Serialization;
using System.Runtime.Serialization.Json;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;

namespace Unlimited
{
    internal sealed class DriveLink
    {
        internal readonly string Id, Key, Folder, Digest;
        internal DriveLink(string id,string key,string folder=null,string digest=null)
        {
            Library.Check(ValidId(id) && ValidKey(key) && (folder==null || ValidId(folder)) &&
                (digest==null || Regex.IsMatch(digest,@"\A[a-f0-9]{64}\z")), "Invalid Google Drive file reference.");
            Id=id; Key=key; Folder=folder; Digest=digest;
        }

        internal static bool ValidId(string value)
        {
            return value!=null && Regex.IsMatch(value,@"\A[A-Za-z0-9_-]{6,200}\z");
        }
        static bool ValidKey(string key)
        {
            return String.IsNullOrEmpty(key) || Regex.IsMatch(key,@"\A[A-Za-z0-9_-]{1,200}\z");
        }

        // Construct a Google download address from IDs only. Never navigate to
        // the string pasted by the user or to an address supplied by a pack.
        internal Uri Content
        {
            get
            {
                return new Uri("https://drive.google.com/uc?export=download&id="+Id+
                               (String.IsNullOrEmpty(Key)?"":"&resourcekey="+Key));
            }
        }
        // Rebuild from validated fields. Never persist unrelated query strings
        // or a website's account selector from a pasted URL.
        internal string ShareUrl
        {
            get
            {
                if (Digest != null)
                {
                    return "https://drive.google.com/drive/folders/"+Folder+"#garage="+Id+"."+Key+"."+Digest;
                }
                return "https://drive.google.com/file/d/"+Id+"/view"+
                       (String.IsNullOrEmpty(Key) ? "" : "?resourcekey="+Key);
            }
        }
        internal static DriveLink Bundled()
        {
            using (var data = typeof(DriveLink).Assembly.GetManifestResourceStream("PackGarage.default"))
            {
                if (data == null) { return null; }
                using (var reader = new StreamReader(data))
                {
                    try { return Parse(reader.ReadToEnd()); }
                    catch (ArgumentException) { return null; }
                }
            }
        }
        internal static DriveLink Parse(string value)
        {
            const string help="Paste the full Pack Garage link from the owner or the Drive link to pack-garage.zip.";
            string text=(value??"").Trim();
            Uri uri;
            if(text.Length>4096 || Regex.IsMatch(text,@"[\s\\\x00-\x1f]") ||
               !text.StartsWith("https://drive.google.com/",StringComparison.OrdinalIgnoreCase) ||
               !Uri.TryCreate(text,UriKind.Absolute,out uri) || uri.Scheme!=Uri.UriSchemeHttps ||
               uri.Host!="drive.google.com" || !uri.IsDefaultPort || uri.UserInfo!="")
                throw new ArgumentException(help);
            var folder=Regex.Match(uri.AbsolutePath,@"\A/drive/(?:u/\d{1,5}/)?folders/([A-Za-z0-9_-]{6,200})/?\z");
            if(folder.Success)
            {
                if(!uri.Fragment.StartsWith("#garage=",StringComparison.Ordinal))
                    throw new ArgumentException("A normal folder link cannot list files anonymously. Ask the owner for the generated Pack Garage link, or copy the link to pack-garage.zip inside the folder.");
                var parts=uri.Fragment.Substring("#garage=".Length).Split('.');
                if(parts.Length!=3)throw new ArgumentException(help);
                return new DriveLink(parts[0],parts[1],folder.Groups[1].Value,parts[2]);
            }
            // An ordinary Copy link on the generated file also works. This
            // lets a friend recover if a messaging app removed the #fragment.
            var file=Regex.Match(uri.AbsolutePath,@"\A/file/(?:u/\d{1,5}/)?d/([A-Za-z0-9_-]{6,200})(?:/view)?/?\z");
            if(!file.Success && uri.AbsolutePath!="/open" && uri.AbsolutePath!="/uc")
                throw new ArgumentException(help);
            string id=file.Success?file.Groups[1].Value:null,key=null;
            foreach(string field in uri.Query.TrimStart('?').Split('&'))
            {
                var pair=field.Split(new[]{'='},2);
                string name=Uri.UnescapeDataString(pair[0]).ToLowerInvariant();
                if(name!="id" && name!="resourcekey")continue;
                if(pair.Length!=2 || (name=="id"?id!=null:key!=null))throw new ArgumentException(help);
                string part=Uri.UnescapeDataString(pair[1]);
                if(name=="id")id=part;
                else key=part;
            }
            if(!ValidId(id) || !ValidKey(key))throw new ArgumentException(help);
            return new DriveLink(id,key);
        }
    }

    // One validated catalogue link per Windows user, outside the portable game.
    internal sealed class DriveBookmark
    {
        const int MaxBytes = 8192;
        readonly string path;

        internal DriveBookmark(string file) { path = file; }

        internal static DriveBookmark CurrentUser()
        {
            string root = Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData);
            return String.IsNullOrEmpty(root) ? null :
                new DriveBookmark(Path.Combine(root,"CTR Funlimited","Pack Garage","drive.bin"));
        }

        internal DriveLink Load(DriveLink defaultLink)
        {
            byte[] stored;
            try
            {
                using (var file = File.OpenRead(path))
                using (var reader = new BinaryReader(file))
                {
                    if (file.Length == 0 || file.Length > MaxBytes)
                    {
                        throw new InvalidDataException("Unreadable saved link.");
                    }
                    stored = reader.ReadBytes((int)file.Length);
                }
            }
            catch (FileNotFoundException) { return defaultLink; }
            catch (DirectoryNotFoundException) { return defaultLink; }
            byte[] data = ProtectedData.Unprotect(stored,null,DataProtectionScope.CurrentUser);
            string text = Encoding.UTF8.GetString(data);
            return text=="off" ? null : DriveLink.Parse(text);
        }

        internal void Save(DriveLink link)
        {
            // Explicitly disabling startup must survive an upgrade that bundles a library.
            string value = link == null ? "off" : link.ShareUrl;
            byte[] data = ProtectedData.Protect(Encoding.UTF8.GetBytes(value),null,DataProtectionScope.CurrentUser);
            Directory.CreateDirectory(Path.GetDirectoryName(path));
            string temp = path+"."+Guid.NewGuid().ToString("N")+".tmp";
            try
            {
                File.WriteAllBytes(temp,data);
                if (File.Exists(path)) { File.Replace(temp,path,null); }
                else { File.Move(temp,path); }
            }
            finally { File.Delete(temp); }
        }

        internal void UseDefault() { File.Delete(path); }
    }

    internal sealed class DriveLibrary
    {
        internal delegate Stream Read(DriveLink file,long limit);
        internal const int MaxMap=2*1024*1024;
        internal const int MaxEnvelope=Distribution.Limit+MaxMap+65536;
        const string BadIndex="This is not a complete Pack Garage catalogue. Ask the owner for the link to pack-garage.zip.";
        [DataContract] sealed class Address
        {
            [DataMember] public string file {get;set;}
            [DataMember] public string id {get;set;}
            [DataMember] public string key {get;set;}
        }
        [DataContract] sealed class Table
        {
            [DataMember] public string format {get;set;}
            [DataMember] public string folder {get;set;}
            [DataMember] public Address[] files {get;set;}
        }

        readonly Dictionary<string,DriveLink> files=new Dictionary<string,DriveLink>(StringComparer.Ordinal);
        readonly Read read;
        readonly Func<bool> cancelled;
        internal DriveLibrary(Read reader,Func<bool> cancel)
        {
            read=reader;
            cancelled=cancel;
        }
        internal static void CheckStop(Func<bool> cancel)
        {
            if(cancel!=null && cancel())throw new OperationCanceledException("Stopped reading Google Drive.");
        }
        static byte[] Data(ZipArchiveEntry entry,int limit)
        {
            Library.Check(entry!=null && entry.Length>0 && entry.Length<=limit,BadIndex);
            byte[] data=new byte[(int)entry.Length];
            using(var src=entry.Open())
            {
                int read=0,n;
                while(read<data.Length && (n=src.Read(data,read,data.Length-read))>0)read+=n;
                Library.Check(read==data.Length && src.ReadByte()<0,BadIndex);
            }
            return data;
        }
        Stream Open(Collection pack)
        {
            CheckStop(cancelled);
            return read(files[pack.file],pack.size);
        }
        internal Library Browse(DriveLink link,Action<int,string> report)
        {
            CheckStop(cancelled);
            report(5,"Opening the public catalogue");
            using(var buffer=new MemoryStream())
            {
                using(var src=read(link,MaxEnvelope))
                {
                    byte[] chunk=new byte[65536];
                    int n;
                    while((n=src.Read(chunk,0,chunk.Length))>0)
                    {
                        CheckStop(cancelled);
                        Library.Check(buffer.Length+n<=MaxEnvelope,"This download is too large for a catalogue. Choose pack-garage.zip.");
                        buffer.Write(chunk,0,n);
                    }
                }
                CheckStop(cancelled);
                buffer.Position=0;
                if(link.Digest!=null)
                {
                    Library.Check(Library.Digest(buffer)==link.Digest,
                        "This version could not be verified. Retry or ask the owner for an updated link. The pack-garage.zip file link follows updates.");
                    buffer.Position=0;
                }
                report(50,"Checking the file list");
                try
                {
                    using(var zip=new ZipArchive(buffer,ZipArchiveMode.Read))
                    {
                        Library.Check(zip.Entries.Count==2,BadIndex);
                        var map=Data(zip.GetEntry("drive.json"),MaxMap);
                        var index=Data(zip.GetEntry(Distribution.IndexName),Distribution.Limit);
                        return Decode(link,map,index,report);
                    }
                }
                catch(SerializationException) { throw new IOException(BadIndex); }
                catch(InvalidDataException) { throw new IOException(BadIndex); }
            }
        }
        Library Decode(DriveLink link,byte[] map,byte[] index,Action<int,string> report)
        {
            Table data;
            using(var input=new MemoryStream(map,false))
                data=(Table)new DataContractJsonSerializer(typeof(Table)).ReadObject(input);
            Library.Check(data!=null && data.format=="ctr-funlimited-drive-v1" && DriveLink.ValidId(data.folder) &&
                (link.Folder==null || data.folder==link.Folder) && data.files!=null &&
                data.files.Length>=1 && data.files.Length<=2997,BadIndex);
            var ids=new HashSet<string>(StringComparer.Ordinal) {link.Id,data.folder};
            foreach(var f in data.files)
            {
                Library.Check(f!=null && f.file!=null && f.file.Length<=110 &&
                    !files.ContainsKey(f.file) && ids.Add(f.id),BadIndex);
                files.Add(f.file,new DriveLink(f.id,f.key));
            }
            report(70,"Reading racer and track previews");
            var distribution=new Distribution(()=>new MemoryStream(index,false),Open,null);
            var library=new Library(distribution);
            var expected=library.Items.SelectMany(c=>c.Levels??new[]{c}).Select(c=>c.Group.file).ToArray();
            Library.Check(expected.Length==files.Count && expected.All(files.ContainsKey),
                "The Drive file list does not match the catalogue. Ask the owner to rebuild it.");
            CheckStop(cancelled);
            report(100,"Ready to choose");
            return library;
        }
    }

    // A service-wide problem should stop a multi-pack job after one failure,
    // not retry hundreds of requests after Google has limited downloads.
    internal sealed class DriveUnavailable : IOException
    {
        internal DriveUnavailable(string message) : base(message) {}
    }
    internal sealed class DriveHttp
    {
        readonly Func<bool> cancelled;
        volatile HttpWebRequest active;
        const string NoAccess="Drive did not return a file. Check that anyone with the link can view and download it. Google may also be showing a warning or a download limit.";
        internal DriveHttp(Func<bool> cancel) { cancelled=cancel; }
        internal void Cancel()
        {
            var request=active;
            if(request!=null)request.Abort();
        }
        internal static bool Allowed(Uri address)
        {
            if(address==null || !address.IsAbsoluteUri || address.Scheme!=Uri.UriSchemeHttps ||
               !address.IsDefaultPort || address.UserInfo!="" || address.HostNameType!=UriHostNameType.Dns)return false;
            string host=address.IdnHost;
            return host=="drive.google.com" || host=="drive.usercontent.google.com" ||
                   host.EndsWith(".googleusercontent.com",StringComparison.OrdinalIgnoreCase);
        }
        internal static void CheckResponse(string type,long length,long limit)
        {
            string mime=(type??"").Split(';')[0].Trim().ToLowerInvariant();
            if(mime=="text/html" || mime=="application/xhtml+xml" || mime=="application/json" ||
               mime=="text/plain" || length==0) throw new DriveUnavailable(NoAccess);
            Library.Check(length<=limit,"Drive returned more data than expected. Check the catalogue link and upload.");
        }
        internal Stream Open(DriveLink file,long limit)
        {
            // Framework builds may still default to older TLS versions.
            ServicePointManager.SecurityProtocol=SecurityProtocolType.Tls12;
            Uri address=file.Content;
            for(int i=0;i<6;i++)
            {
                DriveLibrary.CheckStop(cancelled);
                if(!Allowed(address))throw new DriveUnavailable(NoAccess);
                var request=(HttpWebRequest)WebRequest.Create(address);
                request.CachePolicy=new System.Net.Cache.RequestCachePolicy(System.Net.Cache.RequestCacheLevel.NoCacheNoStore);
                request.Method="GET";
                request.UserAgent="CTR-Funlimited-Pack-Garage/1";
                request.AllowAutoRedirect=false;
                request.UseDefaultCredentials=false;
                request.AutomaticDecompression=DecompressionMethods.None;
                request.Timeout=30000;
                request.ReadWriteTimeout=30000;
                active=request;
                DriveLibrary.CheckStop(cancelled);
                HttpWebResponse response;
                try { response=(HttpWebResponse)request.GetResponse(); }
                catch(WebException e)
                {
                    using(var error=e.Response as HttpWebResponse)
                    {
                        DriveLibrary.CheckStop(cancelled);
                        int code=error==null?0:(int)error.StatusCode;
                        if(code==404)throw new IOException("File unavailable. Ask the owner to check sharing and refresh the Drive catalogue.");
                        if(code==401 || code==403)throw new DriveUnavailable(NoAccess);
                        if(code==429)throw new DriveUnavailable("Drive has temporarily limited downloads. Try again later.");
                        throw new DriveUnavailable("Could not reach Google Drive. Check your connection and try again.");
                    }
                }
                try
                {
                    DriveLibrary.CheckStop(cancelled);
                    if(response.StatusCode==HttpStatusCode.OK)
                    {
                        CheckResponse(response.ContentType,response.ContentLength,limit);
                        // Closing the response stream also releases its HTTP connection.
                        return response.GetResponseStream();
                    }
                    int code=(int)response.StatusCode;
                    var location=response.Headers["Location"];
                    if((code!=301 && code!=302 && code!=303 && code!=307 && code!=308) ||
                       String.IsNullOrEmpty(location) || !Uri.TryCreate(address,location,out address))
                        throw new DriveUnavailable(NoAccess);
                }
                catch { response.Close(); throw; }
                response.Close();
            }
            throw new DriveUnavailable(NoAccess);
        }
    }
}
