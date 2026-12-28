using System;
using System.IO;
using System.Text;
using System.Text.RegularExpressions;

// AC6 writes UTF-16LE with or without a BOM. Decode and re-encode the BOM as a
// character. Do not reserialize the XML or overwrite unrelated options.
static class GraphicsSession
{
    static readonly Encoding Codec = new UnicodeEncoding(false, false, true);
    // Off in the headset. The depth of field softens everything near the camera, as the own arms are from the seat.
    static readonly string[] Options = {"Antialiasing","MotionBlur","DepthOfField"};
    static readonly string[] WindowOptions = {"ScreenMode","Resolution-WindowScreenWidth","Resolution-WindowScreenHeight"};
    static string Backup(string file) { return file+".ac6vr-original"; }
    static string WindowBackup(string file) { return Backup(file)+".window"; }
    static string Read(string file) { return Codec.GetString(File.ReadAllBytes(file)); }
    static string Value(string xml, string tag)
    {
        var hits=Regex.Matches(xml,"<"+tag+">([A-Z0-9_]+)</"+tag+">");
        if(hits.Count!=1) throw new InvalidDataException("GraphicsConfig.xml / "+tag);
        return hits[0].Groups[1].Value;
    }
    static string Change(string xml, string tag, string value)
    {
        string old=Value(xml,tag);
        return xml.Replace("<"+tag+">"+old+"</"+tag+">","<"+tag+">"+value+"</"+tag+">");
    }
    static void Write(string file,string xml,string backup)
    {
        string temp=file+"."+Guid.NewGuid().ToString("N")+".tmp";
        try {
            // On the disk before it takes the old one's place: a PC that stops here must not leave an empty file.
            using(var s=new FileStream(temp,FileMode.CreateNew)){
                byte[] all=Codec.GetBytes(xml);
                s.Write(all,0,all.Length);
                s.Flush(true);
            }
            File.Replace(temp,file,backup);
        } finally { File.Delete(temp); }
    }
    // Cut off or emptied, as a PC that stopped in the middle of a write leaves it. The game writes the end tag.
    static bool Whole(string file)
    {
        try { return Read(file).TrimEnd().EndsWith("</config>",StringComparison.Ordinal); }
        catch(ArgumentException) { return false; }
    }
    // AC6VR_GRAPHICS="ShadowQuality=MEDIUM,SSAO=HIGH": picture settings for one session, put back after it. A setting
    // the player changes in the game meanwhile stays as changed.
    static readonly string[] Qualities={"SSAO","DepthOfField","ShadowQuality","LightingQuality","EffectsQuality","DecalQuality",
        "ReflectionQuality","WaterSurfaceQuality","ShadeQuality","VolumetricEffectQuality"};
    static readonly string[] Levels={"DISABLE","LOW","MEDIUM","HIGH","MAX"};
    static string QualityBackup(string file) { return Backup(file)+".quality"; }
    static void BeginQuality(string file,string wanted)
    {
        string xml=Read(file), after=xml, notes="";
        foreach(string part in (wanted??"").Split(new[]{',',';',' '},StringSplitOptions.RemoveEmptyEntries)){
            string[] pair=part.Split('=');
            if(pair.Length!=2 || Array.IndexOf(Qualities,pair[0])<0 || Array.IndexOf(Levels,pair[1])<0 ||
               !xml.Contains("<"+pair[0]+">") || notes.Contains(pair[0]+" ")) continue;
            string before=Value(xml,pair[0]);
            if(before==pair[1]) continue;
            notes+=pair[0]+" "+before+" "+pair[1]+"\n";
            after=Change(after,pair[0],pair[1]);
        }
        if(notes=="") return;
        File.WriteAllText(QualityBackup(file),notes); // first: without it nobody could put the settings back
        Write(file,after,null);
    }
    static void RestoreQuality(string file)
    {
        if(!File.Exists(QualityBackup(file))) return;
        if(File.Exists(file)){
            string now=Read(file), before=now;
            foreach(string line in File.ReadAllLines(QualityBackup(file))){
                string[] note=line.Split(' ');
                if(note.Length==3 && Value(now,note[0])==note[2]) now=Change(now,note[0],note[1]);
            }
            if(now!=before) Write(file,now,null);
        }
        File.Delete(QualityBackup(file));
    }
    // What a session needs and does not find: null: nothing, "": there is no file yet, or the name of a line. After an interrupted
    // session Restore comes first, so nothing is said then.
    public static string Lacks(string file)
    {
        foreach(string kept in new[]{Backup(file)+".hd",Backup(file),WindowBackup(file)}) if(File.Exists(kept)) return null;
        if(!File.Exists(file)) return "";
        try {
            string xml=Read(file);
            foreach(string tag in new[]{Options[0],Options[1],WindowOptions[0],WindowOptions[1],WindowOptions[2]}) Value(xml,tag);
            return null;
        } catch(ArgumentException) { return "GraphicsConfig.xml"; } catch(InvalidDataException e) { return e.Message; }
    }
    // Another program may hold one of the files for a moment. Each step can be done again: what is back already stays so.
    public static void Restore(string file)
    {
        for(int n=0;;++n) {
            try {
                RestorePicture(file); // may put a missing file back, with the session's qualities still in it
                RestoreQuality(file);
                return;
            } catch(IOException) { if(n==20) throw; } catch(UnauthorizedAccessException) { if(n==20) throw; }
            System.Threading.Thread.Sleep(100);
        }
    }
    static void RestorePicture(string file)
    {
        foreach(string kept in new[]{Backup(file)+".hd",Backup(file),WindowBackup(file)})
            if(File.Exists(file) && File.Exists(kept) && !Whole(file) && Whole(kept)) Write(file,Read(kept),null);
        string windowBackup=WindowBackup(file);
        if(File.Exists(windowBackup)){
            if(!File.Exists(file)) File.Move(windowBackup,file);
            else {
                string source=Read(windowBackup), active=Read(file);
                // Preserve changes made by the game. Only undo our own mode.
                if(Value(active,"ScreenMode")=="WINDOW")
                    Write(file,Change(active,"ScreenMode",Value(source,"ScreenMode")),null);
                File.Delete(windowBackup);
            }
        }
        bool hd=File.Exists(Backup(file)+".hd");
        string backup=Backup(file)+(hd?".hd":"");
        if(!File.Exists(backup)) return;
        if(!File.Exists(file)) { File.Move(backup,file); return; }
        string previous=Read(backup), current=Read(file), restored=current;
        foreach(string tag in Options)
            if(current.Contains("<"+tag+">") && previous.Contains("<"+tag+">") && Value(current,tag)=="DISABLE")
                restored=Change(restored,tag,Value(previous,tag));
        // Another mode than ours: the user has set the screen since then (a session that ended by force).
        if(hd && Value(current,"ScreenMode")=="WINDOW") foreach(string tag in WindowOptions)
            restored=Change(restored,tag,Value(previous,tag));
        if(restored!=current) Write(file,restored,null);
        File.Delete(backup);
    }
    public static void BeginWindow(string file)
    {
        Restore(file);
        BeginQuality(file,Environment.GetEnvironmentVariable("AC6VR_GRAPHICS"));
        string before=Read(file);
        string after=Change(before,"ScreenMode","WINDOW");
        if(after!=before) Write(file,after,WindowBackup(file));
        if(Value(Read(file),"ScreenMode")!="WINDOW")
            throw new InvalidDataException("Garage requires windowed mode.");
    }
    // Window sizes of the game's own list that a session may ask for.
    public static readonly string[] Sizes={"2560x1440","3200x1800","3840x2160"};
    // Sizes for measurements only: the game's 16:10 entry, and the AC TEST's own.
    public static string Size(string wanted)
    {
        return Array.IndexOf(Sizes,wanted)>=0 || wanted=="2560x1600" || wanted=="1920x1080"?wanted:Sizes[0];
    }
    public static void Begin(string file,bool hd=false,string size=null)
    {
        Restore(file);
        BeginQuality(file,Environment.GetEnvironmentVariable("AC6VR_GRAPHICS"));
        string before=Read(file), after=before;
        string wanted=Environment.GetEnvironmentVariable("AC6VR_GRAPHICS")??"";
        // On the monitor (DISPLAY=1) there is one eye: only what softens the cabin itself goes.
        bool monitor=Environment.GetEnvironmentVariable("AC6VR_DISPLAY")=="1";
        foreach(string tag in Options)
            if(!monitor && tag!="DepthOfField" || tag=="DepthOfField" && before.Contains("<"+tag+">") && !wanted.Contains(tag+"=")) after=Change(after,tag,"DISABLE");
        if(hd){
            after=Change(after,"ScreenMode","WINDOW");
            string[] pixels=Size(size).Split('x');
            after=Change(after,WindowOptions[1],pixels[0]);
            after=Change(after,WindowOptions[2],pixels[1]);
        }
        if(after!=before) Write(file,after,Backup(file)+(hd?".hd":""));
    }
    public static void Test()
    {
        string f=Path.GetTempFileName();
        try {
            foreach(string bom in new[]{"","\uFEFF"}){
                string original=bom+"<config>\r\n<Antialiasing>HIGH</Antialiasing><MotionBlur>LOW</MotionBlur><SSAO>MAX</SSAO></config>";
                File.WriteAllBytes(f,Codec.GetBytes(original));
                Begin(f);
                if(Read(Backup(f))!=original || Read(f)!=original.Replace("HIGH","DISABLE").Replace("LOW","DISABLE")) throw new Exception("Apply failed");
                Restore(f);
                if(Read(f)!=original || File.Exists(Backup(f))) throw new Exception("Restore failed");
                Begin(f);
                Begin(f); // stale backup after an interrupted session
                Write(f,Read(f).Replace("MAX","LOW"),null);
                Restore(f);
                if(Read(f)!=original.Replace("MAX","LOW")) throw new Exception("Game settings lost");
                // Each of the two files in use for a moment.
                foreach(bool own in new[]{true,false}) foreach(FileShare share in new[]{FileShare.None,FileShare.Read}) {
                    File.WriteAllBytes(f,Codec.GetBytes(original));
                    Begin(f);
                    var held=new FileStream(own?f:Backup(f),FileMode.Open,FileAccess.Read,share);
                    using(new System.Threading.Timer(delegate { held.Dispose(); },null,400,-1)) Restore(f);
                    if(Read(f)!=original || File.Exists(Backup(f))) throw new Exception("Restore gave up on a file in use");
                }
                string full=original.Replace("</config>","<ScreenMode>FULLSCREEN</ScreenMode><Resolution-WindowScreenWidth>1920</Resolution-WindowScreenWidth><Resolution-WindowScreenHeight>1080</Resolution-WindowScreenHeight></config>");
                File.WriteAllBytes(f,Codec.GetBytes(full));
                Begin(f,true);
                if(Value(Read(f),"ScreenMode")!="WINDOW" || Value(Read(f),WindowOptions[2])!="1440") throw new Exception("HD failed");
                Write(f,Read(f).Replace("2560","1600"),null);
                Restore(f);
                if(Read(f)!=full || File.Exists(Backup(f)+".hd")) throw new Exception("HD restore failed");
                foreach(string size in new[]{"3840x2160","2560x1600","1920x1080","9999x9999",null}){
                    Begin(f,true,size);
                    string got=Value(Read(f),WindowOptions[1])+"x"+Value(Read(f),WindowOptions[2]);
                    if(got!=(size=="3840x2160" || size=="2560x1600" || size=="1920x1080"?size:"2560x1440")) throw new Exception("Size failed");
                    Restore(f);
                    if(Read(f)!=full) throw new Exception("Size restore failed");
                }
                Begin(f,true);
                string chosen=Read(f).Replace(">WINDOW<",">BORDERLESS<").Replace("2560","1280").Replace("1440","720");
                File.WriteAllBytes(f,Codec.GetBytes(chosen));
                Restore(f);
                if(Read(f)!=chosen.Replace("<Antialiasing>DISABLE","<Antialiasing>HIGH").Replace("<MotionBlur>DISABLE","<MotionBlur>LOW") ||
                   File.Exists(Backup(f)+".hd")) throw new Exception("New user screen lost");
                foreach(byte[] cut in new[]{new byte[0],new byte[1200],Codec.GetBytes(full.Substring(0,40)),new byte[]{60,0,99}})
                    foreach(bool high in new[]{true,false}){
                        File.WriteAllBytes(f,Codec.GetBytes(full));
                        if(high) Begin(f,true); else BeginWindow(f);
                        File.WriteAllBytes(f,cut);
                        Restore(f);
                        if(Read(f)!=full || File.Exists(Backup(f)+".hd") || File.Exists(WindowBackup(f))) throw new Exception("Broken file not replaced");
                    }
                string rich=full.Replace("</config>","<ShadowQuality>MAX</ShadowQuality><DecalQuality>HIGH</DecalQuality></config>");
                string asked=Environment.GetEnvironmentVariable("AC6VR_GRAPHICS");
                try {
                    // Unknown names and levels, and a setting asked for twice, change nothing more.
                    Environment.SetEnvironmentVariable("AC6VR_GRAPHICS","ShadowQuality=MEDIUM,SSAO=LOW,SSAO=MAX,DecalQuality=BEST,ScreenMode=LOW,ShadeQuality=LOW");
                    File.WriteAllBytes(f,Codec.GetBytes(rich));
                    Begin(f,true);
                    string light=Read(f);
                    if(Value(light,"ShadowQuality")!="MEDIUM" || Value(light,"SSAO")!="LOW" || Value(light,"DecalQuality")!="HIGH" ||
                       Value(light,"ScreenMode")!="WINDOW") throw new Exception("Quality failed");
                    Begin(f,true); // stale notes after an interrupted session
                    Restore(f);
                    if(Read(f)!=rich || File.Exists(QualityBackup(f))) throw new Exception("Quality restore failed");
                    Begin(f,true);
                    File.Delete(f); // the game's own file lost: the backup comes back, and then the qualities
                    Restore(f);
                    if(Read(f)!=rich || File.Exists(QualityBackup(f))) throw new Exception("Quality lost with the file");
                    BeginWindow(f);
                    Write(f,Read(f).Replace("<SSAO>LOW<","<SSAO>MEDIUM<"),null); // the player's own change
                    Restore(f);
                    if(Read(f)!=rich.Replace("<SSAO>MAX<","<SSAO>MEDIUM<")) throw new Exception("Quality choice lost");
                    // The depth of field goes off for the headset, unless a test run names its own level.
                    string deep=rich.Replace("</config>","<DepthOfField>MAX</DepthOfField></config>");
                    string display=Environment.GetEnvironmentVariable("AC6VR_DISPLAY");
                    try {
                        Environment.SetEnvironmentVariable("AC6VR_DISPLAY","1");
                        Environment.SetEnvironmentVariable("AC6VR_GRAPHICS","");
                        File.WriteAllBytes(f,Codec.GetBytes(deep));
                        Begin(f);
                        if(Read(f)!=deep.Replace("<DepthOfField>MAX","<DepthOfField>DISABLE")) throw new Exception("Monitor changes more than the depth of field");
                        Restore(f);
                        if(Read(f)!=deep) throw new Exception("Monitor restore failed");
                    } finally { Environment.SetEnvironmentVariable("AC6VR_DISPLAY",display); }
                    foreach(string level in new[]{"","DepthOfField=LOW"}){
                        Environment.SetEnvironmentVariable("AC6VR_GRAPHICS",level);
                        File.WriteAllBytes(f,Codec.GetBytes(deep));
                        Begin(f,true);
                        if(Value(Read(f),"DepthOfField")!=(level==""?"DISABLE":"LOW")) throw new Exception("Depth of field failed");
                        Restore(f);
                        if(Read(f)!=deep) throw new Exception("Depth of field restore failed");
                    }
                    Environment.SetEnvironmentVariable("AC6VR_GRAPHICS","");
                    File.WriteAllBytes(f,Codec.GetBytes(rich));
                    Begin(f,true);
                    if(File.Exists(QualityBackup(f)) || Value(Read(f),"ShadowQuality")!="MAX") throw new Exception("Quality without a wish");
                    Restore(f);
                } finally { Environment.SetEnvironmentVariable("AC6VR_GRAPHICS",asked); }
                foreach(string mode in new[]{"FULLSCREEN","BORDERLESS","WINDOW"}){
                    string initial=full.Replace("FULLSCREEN",mode);
                    File.WriteAllBytes(f,Codec.GetBytes(initial));
                    BeginWindow(f);
                    if(Read(f)!=full.Replace("FULLSCREEN","WINDOW") ||
                       File.Exists(WindowBackup(f))!=(mode!="WINDOW")) throw new Exception("Garage mode failed");
                    BeginWindow(f); // recover from an interrupted session
                    Restore(f);
                    if(Read(f)!=initial || File.Exists(WindowBackup(f))) throw new Exception("Garage recovery failed");
                }
                File.WriteAllBytes(f,Codec.GetBytes(full));
                BeginWindow(f);
                File.WriteAllBytes(f,Codec.GetBytes(Read(f).Replace("SSAO>MAX","SSAO>LOW")));
                Restore(f);
                if(Read(f)!=full.Replace("SSAO>MAX","SSAO>LOW")) throw new Exception("Garage edited unrelated option");
                BeginWindow(f);
                File.WriteAllBytes(f,Codec.GetBytes(Read(f).Replace(">WINDOW<",">BORDERLESS<")));
                Restore(f);
                if(Value(Read(f),"ScreenMode")!="BORDERLESS") throw new Exception("New user mode lost");
                File.WriteAllBytes(f,Codec.GetBytes(original));
                bool failed=false;
                try { BeginWindow(f); } catch(InvalidDataException) { failed=true; }
                if(!failed || Read(f)!=original || File.Exists(WindowBackup(f))) throw new Exception("Missing mode accepted");
                File.WriteAllBytes(f,Codec.GetBytes("<config/>"));
                try { Begin(f); throw new Exception("Malformed XML accepted"); }
                catch(InvalidDataException) {}
                if(Read(f)!="<config/>" || File.Exists(Backup(f))) throw new Exception("Malformed XML changed");
            }
        } finally { File.Delete(f); File.Delete(Backup(f)); File.Delete(Backup(f)+".hd"); File.Delete(WindowBackup(f)); File.Delete(QualityBackup(f)); }
    }
}
