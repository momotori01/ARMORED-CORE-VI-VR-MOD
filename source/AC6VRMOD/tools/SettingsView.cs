using System;
using System.Collections.Generic;
using System.Drawing;
using System.Globalization;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using System.Windows.Forms;

// The settings window's parts, after the Enshrouded VR MOD's program: every setting has a bold name, a line or two in
// plain words of what it does and when to choose it, and its choices at the right (docs/launcher.md).
static class Look
{
    public static readonly Color Back=Color.FromArgb(21,26,32), Bar=Color.FromArgb(28,35,43), Line=Color.FromArgb(44,53,64);
    public static readonly Color Text=Color.WhiteSmoke, Note=Color.FromArgb(196,206,218), Accent=Color.FromArgb(132,222,221), Dark=Color.FromArgb(15,24,31);
    public static readonly Color Warn=Color.Khaki;
    public static string Face(bool ja) { return ja?"Yu Gothic UI":"Segoe UI"; }
}

// One value out of a few, all of them in sight: the chosen one is filled. Still readable while it cannot be changed.
sealed class Pick : Control
{
    readonly string[] names, notes;
    readonly int[] values;
    readonly int columns;
    int chosen, over=-1, instead=-1;
    bool tab;
    public event EventHandler CheckedChanged;
    // `notes`: a line or two beside each name (the MOD's switch).
    public Pick(string[] names,int[] values,int columns=0,string[] notes=null)
    {
        this.names=names;
        this.values=values;
        this.notes=notes;
        this.columns=columns<1?names.Length:columns;
        SetStyle(ControlStyles.AllPaintingInWmPaint|ControlStyles.OptimizedDoubleBuffer|ControlStyles.UserPaint|ControlStyles.ResizeRedraw|ControlStyles.Selectable,true);
        TabStop=true;
        AccessibleRole=AccessibleRole.RadioButton;
    }
    public static Pick OnOff(bool ja) { return new Pick(ja?new[]{"入","切"}:new[]{"On","Off"},new[]{1,0}); }
    public int Value
    {
        get { return values[chosen]; }
        set {
            int next=Array.IndexOf(values,value);
            if(next<0 || next==chosen) return;
            chosen=next;
            AccessibleDescription=names[chosen];
            Invalidate();
            if(CheckedChanged!=null) CheckedChanged(this,EventArgs.Empty);
        }
    }
    // For the choices that are only on and off.
    public bool Checked { get { return Value==1; } set { Value=value?1:0; } }
    public string Shown { get { return names[Drawn]; } }
    public int Count { get { return names.Length; } }
    // What counts now where the choice itself does not: it is shown as the chosen one, and Value stays. Below 0: none.
    public int Instead { set { int next=value<0?-1:Array.IndexOf(values,value);if(next==instead) return;instead=next;AccessibleDescription=names[Drawn];Invalidate(); } }
    int Drawn { get { return instead<0?chosen:instead; } }
    // As the tabs of the page below: the chosen one stands higher, is edged by the line that runs along the page, and is open to it.
    public const int TabHeight=48;
    public bool Tab { get { return tab; } set { tab=value;AccessibleRole=value?AccessibleRole.PageTabList:AccessibleRole.RadioButton;Invalidate(); } }
    Point[] Edge(Rectangle r,bool on)
    {
        int y=on?2:11, end=on?Height:Height-2, cut=on?13:10, right=r.Right-1;
        return new[]{new Point(r.X,end),new Point(r.X,y),new Point(right-cut,y),new Point(right,y+cut),new Point(right,end)};
    }
    void DrawTabs(Graphics g,Font bold)
    {
        g.Clear(Look.Bar);
        for(int pass=0;pass<2;++pass) {
            for(int i=0;i<names.Length;++i) if((i==chosen)==(pass==1)) {
                bool on=i==chosen;
                var r=Cell(i);
                var edge=Edge(r,on);
                g.SmoothingMode=System.Drawing.Drawing2D.SmoothingMode.AntiAlias;
                using(var b=new SolidBrush(on?Look.Back:i==over?Color.FromArgb(40,50,61):Color.FromArgb(14,18,23))) g.FillPolygon(b,edge);
                using(var p=new Pen(on?Look.Accent:Color.FromArgb(74,88,104),on?2:1)) g.DrawLines(p,edge);
                g.SmoothingMode=System.Drawing.Drawing2D.SmoothingMode.None;
                if(on) {
                    using(var b=new SolidBrush(Look.Accent)) g.FillRectangle(b,r.X-1,1,r.Width-13,4);
                    using(var b=new SolidBrush(Look.Back)) g.FillRectangle(b,r.X+1,Height-4,r.Width-3,4);
                }
                int from=on?4:11;
                TextRenderer.DrawText(g,names[i],on?bold:Font,new Rectangle(r.X,from,r.Width,Height-2-from),on?Look.Accent:i==over?Look.Text:Color.FromArgb(172,184,198),TextFormatFlags.HorizontalCenter|TextFormatFlags.VerticalCenter|TextFormatFlags.NoPrefix);
                if(on && Focused && ShowFocusCues) using(var p=new Pen(Color.White,1)) g.DrawRectangle(p,r.X+7,10,r.Width-22,Height-18);
            }
            if(pass==0) using(var b=new SolidBrush(Look.Accent)) g.FillRectangle(b,0,Height-2,Width,2);
        }
    }
    // Where the notes begin: beside the longest name.
    int Beside(Font bold)
    {
        int most=0;
        foreach(string name in names) most=Math.Max(most,TextRenderer.MeasureText(name,bold,Size.Empty,TextFormatFlags.NoPrefix).Width);
        return 38+most+8;
    }

    int Rows { get { return (names.Length+columns-1)/columns; } }
    Rectangle Cell(int i)
    {
        const int gap=4;
        if(tab) { int one=(Width-48-gap*(columns-1))/columns;return new Rectangle(24+i*(one+gap),0,one,Height); }        // 24: the window's margins
        int w=(Width-gap*(columns-1))/columns, h=(Height-gap*(Rows-1))/Rows;
        return new Rectangle(i%columns*(w+gap),i/columns*(h+gap),w,h);
    }
    int At(Point p)
    {
        for(int i=0;i<names.Length;++i) if(Cell(i).Contains(p)) return i;
        return -1;
    }
    protected override void OnPaint(PaintEventArgs e)
    {
        var g=e.Graphics;
        g.Clear(BackColor);
        using(var bold=new Font(Font.FontFamily,notes==null?Font.Size:Font.Size+2.5f,FontStyle.Bold))
        if(tab) DrawTabs(g,bold);
        else for(int i=0;i<names.Length;++i){
            var r=Cell(i);
            bool on=i==Drawn;
            Color back=on?(Enabled?Look.Accent:Color.FromArgb(78,104,112)):Enabled?(i==over?Color.FromArgb(62,75,91):Color.FromArgb(44,54,66)):Color.FromArgb(32,39,47);
            Color text=on?(Enabled?Look.Dark:Color.White):Enabled?Look.Text:Color.FromArgb(150,160,170);
            using(var b=new SolidBrush(back)) g.FillRectangle(b,r);
            if(on && Focused && ShowFocusCues) using(var p=new Pen(Color.White,2)) g.DrawRectangle(p,r.X+2,r.Y+2,r.Width-5,r.Height-5);
            if(notes==null) TextRenderer.DrawText(g,names[i],on?bold:Font,r,text,TextFormatFlags.HorizontalCenter|TextFormatFlags.VerticalCenter|TextFormatFlags.NoPrefix);
            else {
                // The mark says which one counts without the colour.
                int y=r.Y+r.Height/2-8, at=Beside(bold), high=TextRenderer.MeasureText(notes[i],Font,new Size(r.Width-at-6,0),TextFormatFlags.WordBreak|TextFormatFlags.NoPrefix).Height;
                using(var p=new Pen(text,2)) g.DrawEllipse(p,r.X+13,y,16,16);
                if(on) using(var b=new SolidBrush(text)) g.FillEllipse(b,r.X+17,y+4,9,9);
                TextRenderer.DrawText(g,names[i],bold,new Rectangle(r.X+36,r.Y,at-36,r.Height-1),text,TextFormatFlags.Left|TextFormatFlags.VerticalCenter|TextFormatFlags.NoPrefix);
                TextRenderer.DrawText(g,notes[i],Font,new Rectangle(r.X+at,r.Y+(r.Height-high)/2,r.Width-at-6,high),text,TextFormatFlags.Left|TextFormatFlags.WordBreak|TextFormatFlags.NoPrefix);
            }
        }
    }
    // The widest text of a cell, for the test that nothing is cut off in either language.
    public string Overflow()
    {
        using(var bold=new Font(Font.FontFamily,notes==null?Font.Size:Font.Size+2.5f,FontStyle.Bold))
        for(int i=0;i<names.Length;++i){
            var r=Cell(i);
            if(TextRenderer.MeasureText(names[i],bold,Size.Empty,TextFormatFlags.NoPrefix).Width>r.Width-(tab?26:0)) return names[i];
            // Four lines at most, and each as it was written: none is broken in the middle.
            if(notes!=null && (notes[i].Split('\n').Length>4 || TextRenderer.MeasureText(notes[i],Font,Size.Empty,TextFormatFlags.NoPrefix).Width>r.Width-Beside(bold)-6 || TextRenderer.MeasureText(notes[i],Font,Size.Empty,TextFormatFlags.NoPrefix).Height>r.Height)) return notes[i];
        }
        return null;
    }
    protected override void OnMouseMove(MouseEventArgs e) { int i=At(e.Location);if(i!=over) { over=i;Invalidate(); } base.OnMouseMove(e); }
    protected override void OnMouseLeave(EventArgs e) { over=-1;Invalidate();base.OnMouseLeave(e); }
    protected override void OnMouseDown(MouseEventArgs e)
    {
        Focus();
        int i=At(e.Location);
        if(e.Button==MouseButtons.Left && i>=0) Value=values[i];
        base.OnMouseDown(e);
    }
    protected override bool IsInputKey(Keys key)
    {
        return key==Keys.Left || key==Keys.Right || key==Keys.Up || key==Keys.Down || base.IsInputKey(key);
    }
    protected override void OnKeyDown(KeyEventArgs e)
    {
        int step=e.KeyCode==Keys.Right?1:e.KeyCode==Keys.Left?-1:e.KeyCode==Keys.Down?columns:e.KeyCode==Keys.Up?-columns:0;
        if(e.KeyCode==Keys.Space && names.Length==2) step=chosen==0?1:-1;
        int next=chosen+step;
        if(step!=0) {
            e.Handled=true;
            if(next>=0 && next<names.Length) Value=values[next];
        }
        base.OnKeyDown(e);
    }
    protected override void OnGotFocus(EventArgs e) { Invalidate();base.OnGotFocus(e); }
    protected override void OnLostFocus(EventArgs e) { Invalidate();base.OnLostFocus(e); }
    protected override void OnEnabledChanged(EventArgs e) { Invalidate();base.OnEnabledChanged(e); }
}

// A flat button that is still readable while it cannot be pressed.
sealed class Push : Button
{
    bool over;
    double part=-1;         // how much of its work is done, as a bar along the lower edge; below 0: no bar
    public double Part { get { return part; } set { if(part!=value) { part=value;Invalidate(); } } }
    public Push() { SetStyle(ControlStyles.AllPaintingInWmPaint|ControlStyles.OptimizedDoubleBuffer|ControlStyles.UserPaint,true);BackColor=Color.FromArgb(44,54,66);ForeColor=Look.Text;UseMnemonic=false; }
    protected override void OnMouseEnter(EventArgs e) { over=true;Invalidate();base.OnMouseEnter(e); }
    protected override void OnMouseLeave(EventArgs e) { over=false;Invalidate();base.OnMouseLeave(e); }
    protected override void OnPaint(PaintEventArgs e)
    {
        var g=e.Graphics;
        g.Clear(!Enabled?Color.FromArgb(40,49,59):over?ControlPaint.Light(BackColor,BackColor.GetBrightness()>.5f?.6f:.12f):BackColor);
        TextRenderer.DrawText(g,Text,Font,ClientRectangle,Enabled?ForeColor:Color.FromArgb(170,180,190),TextFormatFlags.HorizontalCenter|TextFormatFlags.VerticalCenter|TextFormatFlags.NoPrefix);
        if(part>=0) {
            using(var b=new SolidBrush(Look.Dark)) g.FillRectangle(b,0,Height-7,Width,7);
            using(var b=new SolidBrush(Look.Accent)) g.FillRectangle(b,0,Height-7,(int)(Width*Math.Min(1,part)),7);
        }
        if(Focused && ShowFocusCues) using(var p=new Pen(ForeColor,2)) g.DrawRectangle(p,3,3,Width-7,Height-7);
    }
}

// The bar on the window's button in the taskbar. Without one (another shell) nothing happens.
static class TaskbarBar
{
    [ComImport,Guid("ea1afb91-9e28-4b86-90e9-9e9f8a5eefaf"),InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    interface IList3
    {
        void HrInit(); void AddTab(IntPtr w); void DeleteTab(IntPtr w); void ActivateTab(IntPtr w); void SetActiveAlt(IntPtr w);
        void MarkFullscreenWindow(IntPtr w,[MarshalAs(UnmanagedType.Bool)] bool full);
        void SetProgressValue(IntPtr w,ulong done,ulong all);
        void SetProgressState(IntPtr w,int state);         // 0: none, 2: as far as it is
    }
    static object list;
    static int last=-1;
    public static void Show(IntPtr window,double part)     // below 0: no bar
    {
        int now=part<0?-1:(int)(1000*Math.Min(1,part));
        if(now==last) return;
        try {
            if(list==null) { list=Activator.CreateInstance(Type.GetTypeFromCLSID(new Guid("56fdf344-fd6d-11d0-958a-006097c9a090")));((IList3)list).HrInit(); }
            ((IList3)list).SetProgressState(window,now<0?0:2);
            if(now>=0) ((IList3)list).SetProgressValue(window,(ulong)now,1000);
            last=now;
        } catch(COMException) {} catch(InvalidCastException) {}
    }
}

// Which language the window speaks: the game's. Steam keeps one for each game (its Properties, Language); the game's own
// options can choose another one for the text, and only the running game knows that (src/addon.cpp tells it).
static class GameLanguage
{
    // The value of "language" in the "UserConfig" of Steam's appmanifest_1888160.acf, or "".
    public static string Steam(string acf) { return SteamText.Value(acf,"UserConfig","language")??""; }
    public static string SteamOf(string root)
    {
        try {
            string file=Path.GetFullPath(Path.Combine(root,"..","..","..","appmanifest_1888160.acf"));
            return File.Exists(file) && new FileInfo(file).Length<1<<20?Steam(File.ReadAllText(file)):"";
        } catch(IOException) {} catch(UnauthorizedAccessException) {} catch(ArgumentException) {}
        return "";
    }
    static string Two(string steam) { return steam==""?"":steam=="japanese"?"ja":"en"; }
    // `seen`: what the game last showed ("ja", "en" or ""), `then`: Steam's language at that time. A game that differed
    // from Steam was set in its own options, and stays so. One that followed Steam follows it now.
    public static bool Japanese(string seen,string then,string now,bool windows)
    {
        if(seen!="" && (seen!=Two(then) || now=="")) return seen=="ja";
        return now==""?windows:Two(now)=="ja";
    }
    public static void Test()
    {
        Action<bool,string> need=delegate(bool ok,string what) { if(!ok) throw new Exception("Language: "+what); };
        const string acf="\"AppState\"\n{\n\t\"appid\"\t\t\"1888160\"\n\t\"language\"\t\"german\"\n\t\"InstalledDepots\"\n\t{\n\t\t\"1\"\n\t\t{\n\t\t\t\"language\"\t\"french\"\n\t\t}\n\t}\n"+
            "\t\"UserConfig\"\n\t{\n\t\t\"language\"\t\t\"japanese\"\n\t}\n\t\"MountedConfig\"\n\t{\n\t\t\"language\"\t\t\"english\"\n\t}\n}\n";
        need(Steam(acf)=="japanese","acf");
        need(Steam(acf.Replace("japanese","schinese"))=="schinese","another language");
        foreach(string bad in new[]{"","}","{","\"AppState\"","\"AppState\" { \"UserConfig\" { } }","\"AppState\" { \"UserConfig\" { \"language","\0\0\0"}) need(Steam(bad)=="","broken acf "+bad);
        need(SteamOf("Q:\\none\\a\\b\\c")=="","no acf");
        need(Japanese("","","japanese",false) && !Japanese("","","english",true) && !Japanese("","","schinese",true),"first start follows Steam");
        need(Japanese("","","",true) && !Japanese("","","",false),"no Steam file: Windows");
        need(!Japanese("ja","japanese","english",true) && Japanese("en","english","japanese",false),"Steam changed since");
        need(!Japanese("en","japanese","japanese",true) && Japanese("ja","english","english",false),"set in the game's options");
        need(Japanese("ja","japanese","",false),"Steam file gone");
    }
}
