// Optional garage workaround for issue #10. Build in a writable folder with cmd.exe:
// "%SystemRoot%\Microsoft.NET\Framework64\v4.0.30319\csc.exe" /nologo AC6Garage.cs
// Put AC6Garage.exe next to the Game and AC6VRMOD folders or pass the root path:
// AC6Garage.exe "D:\Games\ARMORED CORE VI FIRES OF RUBICON"
// Start before sortie, in solo VR with stereo enabled. Wait for "stereo OFF".
// Q in this console restores stereo if we suspended it. F8 can override in game.
// The garage stays flat. Restore at mission loading, before manual start.
// This depends on the 0.9.09 Scene log format, mission IDs and manual-reset event.
// Diagnostic only: AC6Garage.exe --replay AC6VR.log (never attaches to a game).
// AC6VR 0.9.09, Windows .NET Framework 4. No keyboard simulation, injection or file writes.
using System;
using System.IO;
using System.Diagnostics;
using System.Threading;
using System.Text;
using System.Text.RegularExpressions;
class Garage {
    public bool InGarage, Ready, Intro, MissionLoad;
    public int Mission=-1;
    public long Since;
    public void Read(string line,long ms) {
        int p=line.IndexOf("Scene: known=",StringComparison.Ordinal);
        if(p<0)return;
        var m=Regex.Match(line.Substring(p),@"^Scene: known=1 scene=(\d+) cut=(\d+) loading=(\d+) paused=\d+ control=(\d+) .*?cinema=(\d+) sortie=\d+ .*?film=(\d+) mission=(-?\d+)");
        if(!m.Success){InGarage=Ready=MissionLoad=false;return;}
        int id=int.Parse(m.Groups[7].Value);
        if(id!=Mission){Ready=Intro=false;Mission=id;}
        bool loading=m.Groups[3].Value!="0", cut=m.Groups[2].Value!="0"||m.Groups[5].Value!="0"||m.Groups[6].Value!="0";
        bool idle=!loading&&!cut&&m.Groups[1].Value=="0";
        InGarage=id==9001 && idle && m.Groups[4].Value=="0";
        if(id>0&&id!=9001&&cut&&!loading)Intro=true;
        // Require a positive destination and a clean transition out of the garage movie.
        MissionLoad=loading && !cut && id>0 && id!=9001 && m.Groups[1].Value=="0";
        bool playable=id>0&&id!=9001&&idle&&m.Groups[4].Value=="1";
        if(playable&&!Ready)Since=ms;
        Ready=playable;
    }
    public bool CanResume(long ms){return MissionLoad || (Ready && ms-Since >= (Intro?650:6000));}
}
class Assistant {
    static volatile bool quit;
    static string path=AppDomain.CurrentDomain.BaseDirectory;
    static void Note(string msg){Console.WriteLine("{0:HH:mm:ss}  {1}",DateTime.Now,msg);}
    static bool Stop(){
        if(!Console.IsInputRedirected && Console.KeyAvailable && Console.ReadKey(true).Key==ConsoleKey.Q)quit=true;
        return quit;
    }
    static void Run(Process game,EventWaitHandle stereo,string log) {
        var timer=Stopwatch.StartNew();var state=new Garage();
        bool owned=false,manual=false;
        Note("Connected to AC6VR. Waiting for garage.");
        try {
            using(var file=new FileStream(log,FileMode.Open,FileAccess.Read,FileShare.ReadWrite|FileShare.Delete))
            using(var reader=new StreamReader(file)){
                string fragment="";
                var buffer=new char[32768];
                while(!Stop()&&!game.HasExited) {
                    if(file.Length<file.Position)throw new IOException("Log restarted. Restart helper.");
                    int count;
                    while((count=reader.Read(buffer,0,buffer.Length))>0){
                        var lines=(fragment+new string(buffer,0,count)).Split('\n');
                        fragment=lines[lines.Length-1];
                        for(int i=0;i<lines.Length-1;i++)state.Read(lines[i],timer.ElapsedMilliseconds);
                    }
                    bool on=stereo.WaitOne(0);
                    if(!state.InGarage)manual=false;
                    if(owned && on) {
                        owned=false;manual=true;Note("External switch detected. Manual override.");
                    }
                    if(state.InGarage&&!manual&&!owned&&on){
                        stereo.Reset(); owned=true;
                        Note("Garage: stereo OFF. Ready to launch.");
                    }else if(owned && state.CanResume(timer.ElapsedMilliseconds)){
                        stereo.Set(); owned=false;
                        Note((state.MissionLoad?"Loading ":"Fallback ")+state.Mission+": stereo ON.");
                    }
                    Thread.Sleep(25);
                }
            }
        }finally{
            if(owned&&!game.HasExited&&!stereo.WaitOne(0)){stereo.Set();Note("Restored stereo.");}
        }
    }
    static void Replay(string name){
        var g=new Garage();long now=0;bool on=true;
        foreach(string line in File.ReadLines(name)){
            if(line.Length<12)continue;
            TimeSpan ts;
            if(!TimeSpan.TryParseExact(line.Substring(0,12),@"hh\:mm\:ss\:fff",null,out ts))continue;
            now=(long)ts.TotalMilliseconds;
            g.Read(line,now);
            if(g.InGarage&&on){Console.WriteLine(line.Substring(0,12)+" OFF");on=false;}
            if(!on&&g.CanResume(now)){Console.WriteLine(line.Substring(0,12)+" ON "+g.Mission);on=true;}
        }
    }
    static int Main(string[] args) {
        if(args.Length==2&&args[0]=="--replay"){Replay(args[1]);return 0;}
        if(args.Length==1)path=Path.GetFullPath(args[0]);
        bool first;
        using(var single=new Mutex(true,@"Local\AC6GarageStereoHelper_v2",out first)){
            if(!first){Note("Already running.");return 1;}
            try{
                Console.Title="AC6VR Garage | Q to exit";
                Console.CancelKeyPress+=(s,e)=>{e.Cancel=true;quit=true;};
                string mod=Path.Combine(path,"AC6VRMOD"), log=Path.Combine(mod,@"offline\addons\AC6VR.log");
                if(!File.Exists(Path.Combine(path,@"Game\armoredcore6.exe"))||!Directory.Exists(mod))throw new IOException("Game not found. Pass the game's root folder as an argument.");
                Note("Start AC6VR in VR mode. Leave this window open. Q or Ctrl+C to stop.");
                var wait=Stopwatch.StartNew();
                while(!Stop()&&wait.Elapsed.TotalMinutes<30){
                    foreach(var game in Process.GetProcessesByName("armoredcore6"))using(game){
                        try {
                            if(game.HasExited||!File.Exists(log)||File.GetLastWriteTimeUtc(log)<game.StartTime.ToUniversalTime())continue;
                            if(!string.Equals(Path.GetFullPath(game.MainModule.FileName),Path.Combine(path,@"Game\armoredcore6.exe"),StringComparison.OrdinalIgnoreCase))continue;
                            if(!File.ReadAllText(Path.Combine(mod,"AC6VR.last-start.txt")).Contains("MODE=vr"))continue;
                            EventWaitHandle sw;
                            if(!EventWaitHandle.TryOpenExisting(@"Local\AC6VR.Mission."+game.Id,out sw))continue;
                            using(sw)Run(game,sw,log);
                            return 0;
                        }catch(InvalidOperationException){if(game.HasExited)return 0;throw;}
                    }
                    Thread.Sleep(450);
                }
                return 0;
            }catch(Exception ex){Note(ex.Message);Thread.Sleep(5500);return 2;}
        }
    }
}
