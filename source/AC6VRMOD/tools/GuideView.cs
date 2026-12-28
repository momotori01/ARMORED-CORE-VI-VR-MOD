using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Globalization;
using System.IO;
using System.Windows.Forms;

// The guide to the controls, as in the pause menu of the game (src/pause_menu_layer.hpp): a page for each place of the cockpit, its
// picture with a number on each part, and what the chosen part does. The texts: GuideText.cs.
sealed class GuidePicture : Control
{
    static readonly Color Lit=Color.FromArgb(190,255,246), Rest=Color.FromArgb(98,160,154);
    readonly Image picture;
    readonly string[][] page;
    int pick;
    public event Action<int> Chosen;
    public int Pick { set { pick=value;Invalidate(); } }
    public GuidePicture(Image picture,string[][] page)
    {
        this.picture=picture;
        this.page=page;
        SetStyle(ControlStyles.AllPaintingInWmPaint|ControlStyles.OptimizedDoubleBuffer|ControlStyles.UserPaint,true);
        BackColor=Look.Bar;
    }
    // A part has one box, or two: the same thing on both sticks.
    int Of(int i,int side,int k) { return int.Parse(page[i+1][4+5*side+k],CultureInfo.InvariantCulture); }
    Rectangle Box(int i,int side)
    {
        return new Rectangle(Of(i,side,0)*Width/1000,Of(i,side,1)*Height/1000,Of(i,side,2)*Width/1000,Of(i,side,3)*Height/1000);
    }
    Rectangle Number(int i,int side)
    {
        var b=Box(i,side);
        int r=i==pick?15:12, corner=Of(i,side,4);
        return new Rectangle(Math.Max(0,Math.Min(Width-2*r,((corner&1)!=0?b.Right+6:b.X-6)-r)),Math.Max(0,Math.Min(Height-2*r,((corner&2)!=0?b.Bottom+6:b.Y-6)-r)),2*r,2*r);
    }
    // The smallest one there: the buttons of a stick are inside its own box.
    int At(Point p)
    {
        int best=-1, least=int.MaxValue;
        for(int i=0;i<page.Length-1;++i) for(int side=0;side<2;++side){
            var b=Box(i,side);
            if(b.Width==0) continue;
            int size=Number(i,side).Contains(p)?0:Rectangle.Inflate(b,6,6).Contains(p)?b.Width*b.Height:int.MaxValue;
            if(size<least) { least=size;best=i; }
        }
        return best;
    }
    protected override void OnMouseMove(MouseEventArgs e) { Cursor=At(e.Location)<0?Cursors.Default:Cursors.Hand;base.OnMouseMove(e); }
    protected override void OnMouseDown(MouseEventArgs e)
    {
        int i=At(e.Location);
        if(i>=0 && Chosen!=null) Chosen(i);
        base.OnMouseDown(e);
    }
    protected override void OnPaint(PaintEventArgs e)
    {
        var g=e.Graphics;
        g.InterpolationMode=InterpolationMode.HighQualityBicubic;
        g.SmoothingMode=SmoothingMode.AntiAlias;
        g.DrawImage(picture,ClientRectangle);
        using(var font=new Font("Segoe UI",10,FontStyle.Bold))
        for(int pass=0;pass<2;++pass) for(int i=0;i<page.Length-1;++i) for(int side=0;side<2;++side){
            var b=Box(i,side);
            if(b.Width==0 || (i==pick)!=(pass==1)) continue;
            var c=i==pick?Lit:Rest;
            b.Inflate(5,5);
            if(i==pick){
                using(var glow=new SolidBrush(Color.FromArgb(22,121,255,236))) g.FillRectangle(glow,b);
                using(var wide=new Pen(Color.FromArgb(90,121,255,236),7)) g.DrawRectangle(wide,b);
            }
            using(var line=new Pen(i==pick?c:Color.FromArgb(150,121,203,194),i==pick?2.5f:1.5f)) g.DrawRectangle(line,b);
            Disc(g,Number(i,side),c,font,i+1);
        }
    }
    public static void Disc(Graphics g,Rectangle r,Color c,Font font,int number)
    {
        using(var edge=new SolidBrush(Color.FromArgb(220,6,9,11))) g.FillEllipse(edge,Rectangle.Inflate(r,2,2));
        using(var fill=new SolidBrush(c)) g.FillEllipse(fill,r);
        TextRenderer.DrawText(g,number.ToString(CultureInfo.InvariantCulture),font,r,Look.Dark,TextFormatFlags.HorizontalCenter|TextFormatFlags.VerticalCenter|TextFormatFlags.NoPadding);
    }
}
// The names of the parts of a page, with their numbers.
sealed class GuideList : Control
{
    const int High=36;
    readonly string[][] page;
    readonly int word;
    int pick;
    public event Action<int> Chosen;
    public int Pick { set { pick=value;AccessibleDescription=page[pick+1][word];Invalidate(); } }
    public GuideList(string[][] page,int word)
    {
        this.page=page;
        this.word=word;
        Height=High*(page.Length-1);
        SetStyle(ControlStyles.AllPaintingInWmPaint|ControlStyles.OptimizedDoubleBuffer|ControlStyles.UserPaint|ControlStyles.Selectable,true);
        TabStop=true;
        AccessibleRole=AccessibleRole.List;
    }
    protected override bool IsInputKey(Keys k) { return k==Keys.Up || k==Keys.Down || base.IsInputKey(k); }
    protected override void OnKeyDown(KeyEventArgs e)
    {
        int step=e.KeyCode==Keys.Down?1:e.KeyCode==Keys.Up?-1:0, n=page.Length-1;
        if(step!=0 && Chosen!=null) Chosen((pick+step+n)%n);
        base.OnKeyDown(e);
    }
    protected override void OnMouseDown(MouseEventArgs e)
    {
        Focus();
        if(Chosen!=null) Chosen(Math.Max(0,Math.Min(page.Length-2,e.Y/High)));
        base.OnMouseDown(e);
    }
    public string Overflow()
    {
        using(var bold=new Font(Font,FontStyle.Bold)) for(int i=1;i<page.Length;++i) if(TextRenderer.MeasureText(page[i][word],bold).Width>Width-46) return page[i][word];
        return null;
    }
    protected override void OnPaint(PaintEventArgs e)
    {
        var g=e.Graphics;
        g.SmoothingMode=SmoothingMode.AntiAlias;
        g.Clear(BackColor);
        using(var bold=new Font(Font,FontStyle.Bold)) using(var small=new Font("Segoe UI",10,FontStyle.Bold))
        for(int i=0;i<page.Length-1;++i){
            var r=new Rectangle(0,i*High,Width,High-3);
            bool on=i==pick;
            if(on) using(var b=new SolidBrush(Color.FromArgb(62,75,91))) g.FillRectangle(b,r);
            GuidePicture.Disc(g,new Rectangle(8,r.Y+5,23,23),on?Color.FromArgb(190,255,246):Look.Accent,small,i+1);
            TextRenderer.DrawText(g,page[i+1][word],on?bold:Font,new Rectangle(42,r.Y,Width-42,r.Height),Look.Text,TextFormatFlags.VerticalCenter|TextFormatFlags.NoPrefix);
        }
    }
}
sealed class GuideWindow : Form
{
    const int Side=20, Wide=876, High=613, Column=Side+Wide+20, Span=424;
    readonly bool ja;
    readonly Panel body=new Panel();
    readonly Font bold;
    Image picture;
    public int Page { get; private set; }
    // What the add-on beside this program can do (Launcher.Knows). An older one, or one that is still without a part, must not be explained wrongly.
    public static Func<string,bool> Knows=delegate { return true; };
    static string[][] Known(int number)
    {
        var known=new System.Collections.Generic.List<string[]>();
        foreach(var e in GuideText.Pages[number]) {
            if(e.Length<17 || e[14]=="" || Knows(e[14])) { known.Add(e);continue; }
            if(e[15]=="") continue;
            var other=(string[])e.Clone();
            other[2]=e[15];other[3]=e[16];
            known.Add(other);
        }
        return known.ToArray();
    }
    public GuideWindow(bool ja,int page=0)
    {
        this.ja=ja;
        Text=ja?"AC6VR 操作説明":"AC6VR controls";
        Font=new Font(Look.Face(ja),10);
        bold=new Font(Font.FontFamily,12,FontStyle.Bold);
        BackColor=Look.Back;
        ForeColor=Look.Text;
        AutoScaleMode=AutoScaleMode.Dpi;
        FormBorderStyle=FormBorderStyle.FixedSingle;
        MaximizeBox=MinimizeBox=false;
        ShowInTaskbar=false;
        StartPosition=FormStartPosition.CenterScreen;
        ClientSize=new Size(Column+Span+Side,64+High+Side);
        AutoScroll=true;
        var names=new System.Collections.Generic.List<string>();
        var firsts=new System.Collections.Generic.List<int>();
        for(int i=0;i<GuideText.Pages.Length;++i) if(names.Count==0 || names[names.Count-1]!=Group(i)) { names.Add(Group(i));firsts.Add(i); }
        groups=new Pick(names.ToArray(),firsts.ToArray()){Font=Font,AccessibleName=ja?"操作の種類":"Kind of controls",Value=First(page)};
        groups.SetBounds(Side,16,Kinds,34);
        groups.CheckedChanged+=delegate { Open(groups.Value); };
        Controls.Add(groups);
        body.SetBounds(0,64,ClientSize.Width,High+Side);
        Controls.Add(body);
        Open(page);
    }
    // offline/guide/, the same files as in the game. They show bought models, which have other terms than this GPL program: so
    // they are not a part of it. Without them a page is its text alone.
    static Func<string,Image> photo=FromFile;
    static Image FromFile(string name)
    {
        try {
            using(var data=new MemoryStream(File.ReadAllBytes(Path.Combine(AppDomain.CurrentDomain.BaseDirectory,"offline","guide",name))))
            using(var made=Image.FromStream(data)) return new Bitmap(made);
        } catch(IOException) {} catch(UnauthorizedAccessException) {} catch(ArgumentException) {}
        return null;
    }
    const int Kinds=480;
    readonly Pick groups;
    Pick places;
    string Group(int page) { return GuideText.Pages[page][0][ja?3:4]; }
    int First(int page) { while(page>0 && Group(page-1)==Group(page)) --page;return page; }
    // The pages of the group that is shown; one alone needs no choice.
    void Places()
    {
        int from=First(Page), n=1;
        while(from+n<GuideText.Pages.Length && Group(from+n)==Group(from)) ++n;
        if(places!=null) { places.Dispose();places=null; }
        if(n<2) return;
        var names=new System.Collections.Generic.List<string>();
        var values=new System.Collections.Generic.List<int>();
        for(int i=from;i<from+n;++i) if(Known(i).Length>1) { names.Add(GuideText.Pages[i][0][ja?0:1]);values.Add(i); }       // a page of what the add-on has not is left out
        places=new Pick(names.ToArray(),values.ToArray()){Font=Font,AccessibleName=ja?"場所":"Place",Value=Page};
        places.SetBounds(Side+Kinds+24,16,Column+Span-Side-Kinds-24,34);
        places.CheckedChanged+=delegate { Open(places.Value); };
        Controls.Add(places);
    }
    void Open(int number)
    {
        bool other=places==null || First(number)!=First(Page);
        Page=number;
        if(other) Places();
        var page=Known(number);
        while(body.Controls.Count>0) body.Controls[0].Dispose();
        if(picture!=null) picture.Dispose();
        picture=page[0][2]==""?null:photo(page[0][2]);
        GuidePicture view=null;
        if(picture!=null){
            view=new GuidePicture(picture,page);
            view.SetBounds(Side,0,Wide,High);
            body.Controls.Add(view);
        }
        int x=picture==null?Side:Column, w=picture==null?440:Span;
        var list=new GuideList(page,ja?0:1){Font=Font,BackColor=Look.Back,AccessibleName=page[0][ja?0:1]};
        list.SetBounds(x,0,w,list.Height);
        body.Controls.Add(list);
        // Beside the list where there is no picture, below it otherwise.
        int tx=picture==null?x+w+24:x, ty=picture==null?0:list.Bottom+16, tw=ClientSize.Width-Side-tx;
        var box=new Panel{BackColor=Look.Bar,Bounds=new Rectangle(tx,ty,tw,picture==null?260:High-ty)};
        body.Controls.Add(box);
        var name=new Label{Font=bold,ForeColor=Look.Accent,UseMnemonic=false,AutoSize=false,Bounds=new Rectangle(14,12,tw-28,26)};
        var help=new Label{ForeColor=Look.Text,UseMnemonic=false,AutoSize=false,Bounds=new Rectangle(14,46,tw-28,box.Height-56)};
        box.Controls.Add(name);
        box.Controls.Add(help);
        Action<int> choose=delegate(int i) {
            list.Pick=i;
            if(view!=null) view.Pick=i;
            name.Text=page[i+1][ja?0:1];
            help.Text=page[i+1][ja?2:3];
        };
        list.Chosen+=choose;
        if(view!=null) view.Chosen+=choose;
        choose(0);
    }
    protected override void Dispose(bool all)
    {
        if(all && picture!=null) picture.Dispose();
        base.Dispose(all);
    }
    // Every text fits, with the pictures and without them.
    public static void Test()
    {
        var known=Knows;
        Knows=delegate { return true; };
        if(FromFile("no such picture.jpg")!=null) throw new Exception("Guide picture from nowhere");
        try {
            photo=delegate { return new Bitmap(16,16); };
            TestPages();
            photo=delegate { return null; };
            TestPages();
            var needs=new System.Collections.Generic.HashSet<string>();
            foreach(var page in GuideText.Pages) foreach(var e in page) if(e.Length>14 && e[14]!="") needs.Add(e[14]);
            foreach(string one in needs) { string missing=one;Knows=w=>w!=missing;TestPages(); }
            int whole=0, less=0;
            using(var w=new GuideWindow(true)) whole=w.places.Count;
            Knows=w=>w!="AC6VR_STICK_DETACH";
            using(var w=new GuideWindow(true)) less=w.places.Count;
            if(whole!=6 || less!=5) throw new Exception("Guide: the page of the detached levers: "+whole+", "+less);
            Knows=delegate { return false; };
            TestPages();
            string all="";
            for(int n=0;n<GuideText.Pages.Length;++n) foreach(var e in Known(n)) all+=string.Join("\n",e,0,Math.Min(4,e.Length))+"\n";
            foreach(string later in new[]{"VR MENU","後ろに倒すと上","(tilt back)","いつも当たる","always hit"}) if(all.Contains(later)) throw new Exception("Guide: told to a version without it: "+later);
        } finally { photo=FromFile;Knows=known; }
    }
    static void TestPages()
    {
        foreach(bool ja in new[]{true,false}) for(int n=0;n<GuideText.Pages.Length;++n) if(Known(n).Length>1)
            using(var w=new GuideWindow(ja,n)){
                var page=Known(n);
                foreach(var pick in new[]{w.groups,w.places}) if(pick!=null && (pick.Overflow()!=null || pick.Right>w.ClientSize.Width-Side)) throw new Exception("Guide: a name at the top is cut off: "+pick.Overflow());
                if(w.Group(w.groups.Value)!=w.Group(n) || (w.places!=null?w.places.Value!=n:w.First(n)!=n || n+1<GuideText.Pages.Length && w.Group(n+1)==w.Group(n))) throw new Exception("Guide: another page than chosen at the top: "+page[0][1]);
                w.groups.Value=0;w.groups.Value=w.First(GuideText.Pages.Length-1);
                if(w.Page!=GuideText.Pages.Length-1 || w.places!=null) throw new Exception("Guide: the last group");
                w.groups.Value=0;
                if(w.Page!=0 || w.places==null) throw new Exception("Guide: the first group");
                w.places.Value=1;
                if(w.Page!=1) throw new Exception("Guide: the second page");
                w.Open(n);
                foreach(Control c in w.body.Controls){
                    if(c.Right>w.ClientSize.Width || c.Bottom>w.body.Height) throw new Exception("Guide part outside: "+page[0][1]);
                    var list=c as GuideList;
                    string cut=list==null?null:list.Overflow();
                    if(cut!=null) throw new Exception("Guide text cut off: "+cut);
                    if(!(c is Panel)) continue;
                    for(int i=1;i<page.Length;++i){
                        var name=(Label)c.Controls[0];
                        var help=(Label)c.Controls[1];
                        string text=page[i][ja?2:3];
                        if(TextRenderer.MeasureText(page[i][ja?0:1],name.Font).Width>name.Width) throw new Exception("Guide name cut off: "+page[i][ja?0:1]);
                        var size=TextRenderer.MeasureText(text,help.Font);
                        if(size.Width>help.Width || size.Height>help.Height) throw new Exception("Guide help cut off: "+text);
                        if(!ja) foreach(char k in page[i][1]+text) if(k>=0x3000 && k<=0x9FFF) throw new Exception("Guide text not in English: "+text);
                    }
                }
            }
    }
}
