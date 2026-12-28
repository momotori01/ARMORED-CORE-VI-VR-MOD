using System;
using System.ComponentModel;
using System.Drawing;
using System.Windows.Forms;

// What the player sees while the MOD takes what it needs from the game (GameData.cs), usually once, for some seconds: what is being
// done, how far it is, and if it does not work, why, what to do about it, and what the game is like without it.
sealed class GameDataWindow : Form
{
    // How far: a filled line.
    sealed class Bar : Control
    {
        float part;
        public float Part { get { return part; } set { if(part==value) return;part=value;Invalidate(); } }
        public Bar() { SetStyle(ControlStyles.AllPaintingInWmPaint|ControlStyles.OptimizedDoubleBuffer|ControlStyles.UserPaint|ControlStyles.ResizeRedraw,true);TabStop=false; }
        protected override void OnPaint(PaintEventArgs e)
        {
            e.Graphics.Clear(Look.Line);
            using(var b=new SolidBrush(Look.Accent)) e.Graphics.FillRectangle(b,0,0,(int)(Width*part+.5f),Height);
        }
    }
    const int Side=24, Wide=560;
    readonly bool ja;
    readonly GameData.Job job;
    readonly Label head=new Label(), what=new Label(), text=new Label();
    readonly Bar bar=new Bar();
    readonly Push again=new Push(), go=new Push();
    readonly Timer look=new Timer{Interval=60};
    readonly Font large;
    BackgroundWorker work;
    string L(string j,string e) { return ja?j:e; }

    // Nothing to do: no window. `asked`: a start, which does not bring up again what the player has already been told.
    // It comes back when all is there, or when the player goes on without it.
    public static void Do(Form owner,GameData.Job job,bool asked,bool ja)
    {
        if(!job.Due(asked)) return;
        using(var w=new GameDataWindow(job,ja)) { if(owner==null) { w.TopMost=true;w.ShowInTaskbar=true;w.StartPosition=FormStartPosition.CenterScreen;w.ShowDialog(); } else w.ShowDialog(owner); }
    }
    public GameDataWindow(GameData.Job job,bool ja)
    {
        this.job=job;
        this.ja=ja;
        Text="AC6VR";
        AutoScaleMode=AutoScaleMode.Dpi;
        FormBorderStyle=FormBorderStyle.FixedSingle;
        MaximizeBox=MinimizeBox=ShowInTaskbar=false;
        StartPosition=FormStartPosition.CenterParent;
        BackColor=Look.Back;
        ForeColor=Look.Text;
        Font=new Font(Look.Face(ja),9.75f);
        large=new Font(Look.Face(ja),13f,FontStyle.Bold);
        head.Font=large;
        head.ForeColor=Look.Text;
        what.ForeColor=Look.Note;
        text.ForeColor=Look.Text;
        foreach(var l in new[]{head,what,text}) { l.UseMnemonic=false;l.AutoSize=false;Controls.Add(l); }
        bar.Height=6;
        Controls.Add(bar);
        again.Text=L("もう一度","Try again");
        go.Text=L("このまま続ける","Go on without it");
        again.Click+=delegate { Begin(); };
        go.Click+=delegate { Close(); };
        Controls.Add(again);
        Controls.Add(go);
        look.Tick+=delegate { Progress(); };
        Shown+=delegate { Begin(); };
        FormClosing+=delegate(object s,FormClosingEventArgs e) {      // never in the middle of a file
            if(work==null) return;
            job.Stop=true;
            e.Cancel=true;
            head.Text=L("中止中…","Stopping…");
        };
        Working();
        Progress();
    }
    protected override void Dispose(bool disposing) { if(disposing) { look.Dispose();large.Dispose(); } base.Dispose(disposing); }
    int Put(Label l,int y)
    {
        int h=l.Text==""?0:TextRenderer.MeasureText(l.Text,l.Font,new Size(Wide-2*Side,0),TextFormatFlags.WordBreak|TextFormatFlags.TextBoxControl|TextFormatFlags.NoPrefix).Height+2;
        l.SetBounds(Side,y,Wide-2*Side,h);
        return y+h;
    }
    void Working()
    {
        head.Text=L("ゲームのデータを準備中…","Preparing data from the game…");
        text.Text=L("この MOD に必要なデータを、ゲームから取り出している。ゲームのファイルは変更しない。\n初めての時と、ゲームか MOD を更新した後だけ行う。",
                    "The mod takes what it needs from your game. The game's files are not changed.\nThis is done once, and again after an update of the game or the mod.");
        text.ForeColor=Look.Text;
        what.Text=" ";
        int y=Put(what,Put(text,Put(head,20)+8)+14);
        bar.Visible=true;
        bar.SetBounds(Side,y+8,Wide-2*Side,6);
        again.Visible=go.Visible=false;
        ClientSize=new Size(Wide,bar.Bottom+24);
    }
    public void Progress()
    {
        var at=job.At;
        bar.Part=job.Count==0?1:(job.Done+(at==null?0:.5f))/job.Count;
        if(at!=null) what.Text=(job.Done+1)+" / "+job.Count+"　"+(ja?at.Ja:at.En);
    }
    // The cause, what to do, and what the game is like when nothing is done.
    public void Bad(GameData.Failure why)
    {
        head.Text=L("準備できないデータがある","Some data could not be prepared");
        text.Text=GameData.Words(why,ja);
        string without="";
        foreach(var i in job.Without) without+="\n"+(ja?i.WithoutJa:i.WithoutEn);
        what.Text=L("このまま続けても遊べる。その場合：","You can play without it. Then:")+without;
        bar.Visible=false;
        int y=Put(what,Put(text,Put(head,20)+8)+14)+20;
        go.SetBounds(Wide-Side-170,y,170,38);
        again.SetBounds(go.Left-10-140,y,140,38);
        again.Visible=go.Visible=true;
        again.BackColor=Look.Accent;
        again.ForeColor=Look.Dark;
        ClientSize=new Size(Wide,go.Bottom+20);
        ActiveControl=again;
    }
    void Begin()
    {
        if(work!=null) return;
        if(again.Visible && !job.Due(false)) { Close();return; }
        Working();
        job.Stop=false;
        look.Start();
        work=new BackgroundWorker();
        work.DoWork+=delegate { job.Run(); };
        work.RunWorkerCompleted+=delegate(object s,RunWorkerCompletedEventArgs e) {
            look.Stop();
            work=null;
            if(e.Error!=null || job.Failed!=null && !job.Stop) Bad(job.Failed??new GameData.Failure(GameData.Fault.Other,e.Error.Message));
            else Close();
        };
        work.RunWorkerAsync();
    }

    // Every text fits, in both languages.
    public static void Test()
    {
        foreach(bool ja in new[]{true,false}) foreach(GameData.Fault f in Enum.GetValues(typeof(GameData.Fault))){
            var job=GameData.Sample();
            using(var w=new GameDataWindow(job,ja)){
                w.Progress();
                Fits(w);
                w.Bad(new GameData.Failure(f,f==GameData.Fault.Room || f==GameData.Fault.Write?@"S:\Games\steamapps\common\ARMORED CORE VI FIRES OF RUBICON\AC6VRMOD\offline\addons":f==GameData.Fault.Version?"1.10.0.0":"Game\\oo2core_8_win64.dll",null,3<<20));
                Fits(w);
                if(!ja) foreach(char k in w.head.Text+w.text.Text+w.what.Text) if(k>=0x3000 && k<=0x9FFF) throw new Exception("Game data: not in English: "+w.text.Text);
            }
        }
    }
    static void Fits(GameDataWindow w)
    {
        foreach(Control c in w.Controls){
            if(!c.Visible && !(c is Push)) continue;
            if(c.Bottom>w.ClientSize.Height || c.Right>w.ClientSize.Width) throw new Exception("Game data: outside the window: "+c.Text);
            if(c is Push && TextRenderer.MeasureText(c.Text,c.Font).Width>Math.Max(c.Width,120)-12) throw new Exception("Game data: cut off: "+c.Text);
        }
    }
}
