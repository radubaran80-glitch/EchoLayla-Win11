using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Threading;

namespace EchoConsole {
    public class ConsoleWindow : Window {
        static readonly Brush Bg=Color("#101317"), Panel=Color("#191E25"), BorderColor=Color("#303844"),
            Ink=Color("#F4F7FB"), Muted=Color("#9BA8BA"), Accent=Color("#FF766B"),
            EchoRed=Color("#DF3020"), ActionRed=Color("#C82B20");
        readonly List<Button> navigation=new List<Button>();
        EchoDevice device;
        StackPanel mixer, channels, deviceDetails, compatibility;
        Grid pages;
        TextBlock status, statusDetail, nameLabel, rateLabel, message, channelLabel;
        ComboBox clockChoice, deviceChoice;
        Button applyClock, refresh;
        DispatcherTimer timer;
        bool busy, closed;
        string previewPath;
        [DllImport("dwmapi.dll")] static extern int DwmSetWindowAttribute(IntPtr hwnd,int attr,ref int value,int size);

        public ConsoleWindow(string preview) {
            previewPath=preview;
            Title="Echo Console · Experimental"; Width=1200; Height=780; MinWidth=920; MinHeight=640;
            Background=Bg; Foreground=Ink; FontFamily=new FontFamily("Segoe UI"); FontSize=14;
            WindowStartupLocation=WindowStartupLocation.CenterScreen;
            Build();
            SourceInitialized+=delegate {
                try { int dark=1,round=2; IntPtr h=new WindowInteropHelper(this).Handle;
                    DwmSetWindowAttribute(h,20,ref dark,4); DwmSetWindowAttribute(h,33,ref round,4); } catch { }
            };
            Loaded+=async delegate {
                if (previewPath==null) await Connect();
                else {
                    await Task.Delay(150); UpdateLayout();
                    RenderTargetBitmap b=new RenderTargetBitmap((int)ActualWidth,(int)ActualHeight,96,96,PixelFormats.Pbgra32);
                    b.Render(this); PngBitmapEncoder e=new PngBitmapEncoder(); e.Frames.Add(BitmapFrame.Create(b));
                    using (FileStream f=File.Create(previewPath)) e.Save(f); Close();
                }
            };
            Closing+=delegate { closed=true; if(timer!=null)timer.Stop(); if(device!=null)device.Dispose(); };
            timer=new DispatcherTimer(); timer.Interval=TimeSpan.FromSeconds(2);
            timer.Tick+=async delegate { await ReadRate(); };
        }
        static Brush Color(string hex) { return new SolidColorBrush((Color)ColorConverter.ConvertFromString(hex)); }
        static TextBlock Text(string text,double size,Brush brush) {
            return new TextBlock { Text=text,FontSize=size,Foreground=brush,TextWrapping=TextWrapping.Wrap };
        }
        static Border Card(UIElement child,Thickness margin) {
            return new Border { Background=Panel,BorderBrush=BorderColor,BorderThickness=new Thickness(1),
                CornerRadius=new CornerRadius(14),Padding=new Thickness(22),Margin=margin,Child=child };
        }
        static Button Button(string text,bool primary) {
            Button b=new Button { Content=text,Padding=new Thickness(16,9,16,9),Margin=new Thickness(0,0,10,0),
                Background=primary?ActionRed:Color("#27313D"),Foreground=Ink,
                BorderThickness=new Thickness(0),Cursor=System.Windows.Input.Cursors.Hand,MinHeight=36 };
            // Template keeps readable dark controls on all Windows themes.
            FrameworkElementFactory border=new FrameworkElementFactory(typeof(Border));
            border.SetValue(Border.CornerRadiusProperty,new CornerRadius(7));
            border.SetBinding(Border.BackgroundProperty,new System.Windows.Data.Binding("Background") { RelativeSource=System.Windows.Data.RelativeSource.TemplatedParent });
            FrameworkElementFactory content=new FrameworkElementFactory(typeof(ContentPresenter));
            content.SetValue(ContentPresenter.HorizontalAlignmentProperty,HorizontalAlignment.Center);
            content.SetValue(ContentPresenter.VerticalAlignmentProperty,VerticalAlignment.Center);
            content.SetValue(ContentPresenter.MarginProperty,new Thickness(16,9,16,9)); border.AppendChild(content);
            b.Template=new ControlTemplate(typeof(Button)) { VisualTree=border };
            b.IsEnabledChanged+=delegate { b.Opacity=b.IsEnabled?1:0.35; };
            return b;
        }
        static StackPanel Stack(params UIElement[] children) { StackPanel p=new StackPanel();foreach(UIElement e in children)p.Children.Add(e);return p; }
        void Build() {
            Grid shell=new Grid(); shell.ColumnDefinitions.Add(new ColumnDefinition { Width=new GridLength(212) });
            shell.ColumnDefinitions.Add(new ColumnDefinition()); Content=shell;
            DockPanel rail=new DockPanel { Background=Color("#15191F"),Margin=new Thickness(0) }; shell.Children.Add(rail);
            TextBlock foot=Text("CONSOLE 0.1\nExperimental · Windows 11",12,Muted); foot.Margin=new Thickness(24,16,12,24);
            DockPanel.SetDock(foot,Dock.Bottom);rail.Children.Add(foot);
            StackPanel nav=new StackPanel { Margin=new Thickness(22,28,12,0) }; rail.Children.Add(nav);
            // Preserve Echo's familiar white wordmark on a red rectangular field.
            // Vector text stays sharp at Windows display scaling; no screenshot asset.
            TextBlock brand=Text("E C H O",28,Brushes.White);brand.FontWeight=FontWeights.Normal;
            brand.HorizontalAlignment=HorizontalAlignment.Center;brand.VerticalAlignment=VerticalAlignment.Center;
            nav.Children.Add(new Border { Background=EchoRed,Width=150,Height=96,
                HorizontalAlignment=HorizontalAlignment.Left,Child=brand,Margin=new Thickness(0,0,0,10) });
            StackPanel product=new StackPanel { Orientation=Orientation.Horizontal,Margin=new Thickness(2,0,0,28) };
            TextBlock layla=Text("LAYLA",21,Muted);layla.FontWeight=FontWeights.SemiBold;
            TextBlock generation=Text("3G",21,Color("#E8C449"));generation.FontWeight=FontWeights.Bold;
            generation.Margin=new Thickness(3,0,0,0);product.Children.Add(layla);product.Children.Add(generation);nav.Children.Add(product);
            AddNav(nav,"Mixer",0);AddNav(nav,"Dispozitiv",1);AddNav(nav,"Compatibilitate",2);

            DockPanel main=new DockPanel { Margin=new Thickness(30,26,30,22) }; Grid.SetColumn(main,1);shell.Children.Add(main);
            message=Text("Setările se schimbă doar când folosești comenzile de aplicare.",12,Muted);
            message.Margin=new Thickness(0,14,0,0);DockPanel.SetDock(message,Dock.Bottom);main.Children.Add(message);
            StackPanel top=new StackPanel(); DockPanel.SetDock(top,Dock.Top); main.Children.Add(top);
            DockPanel title=new DockPanel(); refresh=Button("Reîmprospătează",false);refresh.Click+=async delegate { await Connect(); };
            DockPanel.SetDock(refresh,Dock.Right);title.Children.Add(refresh);title.Children.Add(Text("Echo Console",28,Ink));top.Children.Add(title);
            TextBlock intro=Text("Control direct pentru interfața ta audio",14,Muted);intro.Margin=new Thickness(0,6,0,22);top.Children.Add(intro);

            Grid identity=new Grid();identity.ColumnDefinitions.Add(new ColumnDefinition());identity.ColumnDefinitions.Add(new ColumnDefinition { Width=new GridLength(190) });
            nameLabel=Text("Layla 3G",20,Ink);status=Text("Placa nu este conectată",14,Accent);status.Margin=new Thickness(0,8,0,0);
            statusDetail=Text("Conectează placa, apoi reîmprospătează lista.",12,Muted);statusDetail.Margin=new Thickness(0,5,0,0);
            identity.Children.Add(Stack(nameLabel,status,statusDetail));
            rateLabel=Text("—",28,Ink);channelLabel=Text("Rată de eșantionare",12,Muted);
            StackPanel rate=Stack(channelLabel,rateLabel);Grid.SetColumn(rate,1);identity.Children.Add(rate);
            top.Children.Add(Card(identity,new Thickness(0,0,0,20)));

            pages=new Grid();main.Children.Add(new ScrollViewer { Content=pages,VerticalScrollBarVisibility=ScrollBarVisibility.Auto });
            mixer=new StackPanel();deviceDetails=new StackPanel { Visibility=Visibility.Collapsed };compatibility=new StackPanel { Visibility=Visibility.Collapsed };
            pages.Children.Add(mixer);pages.Children.Add(deviceDetails);pages.Children.Add(compatibility);
            mixer.Children.Add(Text("Ieșiri",22,Ink));
            TextBlock expl=Text("Nivel și mute pentru fiecare ieșire fizică. Valorile sunt citite din driver.",13,Muted);
            expl.Margin=new Thickness(0,6,0,15);mixer.Children.Add(expl);
            channels=new StackPanel();mixer.Children.Add(channels);EmptyMixer();
            BuildDevice();BuildCompatibility();
        }
        void AddNav(StackPanel nav,string label,int index) {
            Button b=Button(label,false);b.Margin=new Thickness(0,0,0,10);b.HorizontalContentAlignment=HorizontalAlignment.Left;
            navigation.Add(b);if(index==0)b.Background=ActionRed;
            b.Click+=delegate { mixer.Visibility=index==0?Visibility.Visible:Visibility.Collapsed;
                deviceDetails.Visibility=index==1?Visibility.Visible:Visibility.Collapsed;
                compatibility.Visibility=index==2?Visibility.Visible:Visibility.Collapsed;
                for(int i=0;i<navigation.Count;i++)navigation[i].Background=i==index?ActionRed:Color("#27313D"); };
            nav.Children.Add(b);
        }
        void EmptyMixer() {
            channels.Children.Clear();
            TextBlock icon=Text("◌",60,Color("#455363"));icon.HorizontalAlignment=HorizontalAlignment.Center;
            TextBlock title=Text("Mixerul așteaptă placa",20,Ink);title.HorizontalAlignment=HorizontalAlignment.Center;
            TextBlock body=Text("După conectare, aici apar canalele și nivelurile reale.\nNicio setare audio nu este modificată la pornire.",14,Muted);
            body.TextAlignment=TextAlignment.Center;body.Margin=new Thickness(20,12,20,25);
            channels.Children.Add(Card(Stack(icon,title,body),new Thickness(0)));
        }
        void BuildDevice() {
            deviceDetails.Children.Add(Text("Dispozitiv și sincronizare",22,Ink));
            TextBlock d=Text("Alege placa și verifică sincronizarea. Rata curentă este afișată în partea de sus.",13,Muted);
            d.Margin=new Thickness(0,8,0,18);deviceDetails.Children.Add(d);
            deviceChoice=new ComboBox { MinHeight=34,Margin=new Thickness(0,10,0,15),Foreground=Color("#101317"),Background=Color("#E8EDF3") };
            Button choose=Button("Conectează placa selectată",true);choose.Click+=async delegate { await ConnectSelected(); };
            deviceDetails.Children.Add(Card(Stack(Text("Plăci detectate",15,Ink),deviceChoice,choose),new Thickness(0,0,0,15)));
            clockChoice=new ComboBox { MinHeight=34,Margin=new Thickness(0,12,0,16),IsEnabled=false,Foreground=Color("#101317"),Background=Color("#E8EDF3") };
            applyClock=Button("Disponibil după validarea hardware",false);applyClock.IsEnabled=false;
            deviceDetails.Children.Add(Card(Stack(Text("Sursa de ceas",16,Ink),
                Text("Versiunea experimentală folosește ceasul intern. Schimbarea sursei este dezactivată până la testarea plăcii.",12,Muted),clockChoice,applyClock),new Thickness(0)));
        }
        void BuildCompatibility() {
            compatibility.Children.Add(Text("Stadiul versiunii",22,Ink));
            TextBlock info=Text("Interfață nouă, protocol Echo original",18,Ink);info.Margin=new Thickness(0,0,0,12);
            compatibility.Children.Add(Card(Stack(info,
                Text("• Nivel și mute pe ieșiri, informații despre placă și afișarea sursei de ceas.\n\n"+
                "• Fără aplicare automată a setărilor la pornire.\n\n"+
                "• Compatibilitatea audio și adaptorul PCIe–PCI se verifică după montarea plăcii.\n\n"+
                "• ASIO, rutarea completă, salvarea presetărilor și setările Windows audio nu sunt controlate de această versiune a interfeței.\n\n"+
                "Consola Echo 8.6 originală se păstrează separat pentru testele comparative. Această aplicație nu include executabile Echo.",14,Muted)),new Thickness(0,18,0,0)));
        }
        sealed class Choice { public int Id;public string Name;public override string ToString(){return Name;} }
        sealed class DeviceChoice {public string Path;public string Name;public override string ToString(){return Name;}}
        sealed class Connection {
            public EchoDevice Device;public int[] Levels,Mutes;public int Clock;public int Rate;
        }
        async Task Connect() {
            if(busy)return;busy=true;refresh.IsEnabled=false;timer.Stop();
            try {
                if(device!=null){device.Dispose();device=null;}EmptyMixer();rateLabel.Text="—";
                clockChoice.IsEnabled=false;applyClock.IsEnabled=false;
                List<string> paths=await Task.Run(delegate { return EchoDevice.Enumerate(); });
                deviceChoice.Items.Clear();for(int i=0;i<paths.Count;i++)deviceChoice.Items.Add(new DeviceChoice {Path=paths[i],Name="Placă Echo "+(i+1)});
                if(paths.Count==0) { status.Text="Placa nu este conectată";statusDetail.Text="Driverul nu expune momentan o placă Echo disponibilă.";return; }
                deviceChoice.SelectedIndex=0;
                await LoadConnection(paths[0]);
            } catch(Exception e){ShowError(e);}finally {busy=false;refresh.IsEnabled=true;}
        }
        async Task ConnectSelected() {
            if(busy || deviceChoice.SelectedItem==null)return;
            busy=true;timer.Stop();
            try {if(device!=null){device.Dispose();device=null;}await LoadConnection(((DeviceChoice)deviceChoice.SelectedItem).Path);}
            catch(Exception e){ShowError(e);}finally{busy=false;}
        }
        async Task LoadConnection(string path) {
            status.Text="Se citește placa…";
            Connection c=await Task.Run(delegate {
                EchoDevice d=new EchoDevice(path);
                try {
                    Connection r=new Connection { Device=d,Levels=new int[d.Caps.Outputs],Mutes=new int[d.Caps.Outputs] };
                    // Reads only: no meter-enable, clock, rate, level or mute writes.
                    for(ushort i=0;i<d.Caps.Outputs;i++){r.Levels[i]=d.ReadValue(2,0,i);r.Mutes[i]=d.ReadValue(15,0,i);}
                    r.Clock=d.ReadValue(8,0xffff,0xffff);r.Rate=d.ReadValue(32,0xffff,0xffff);return r;
                } catch {d.Dispose();throw;}
            });
            if(closed){c.Device.Dispose();return;}
            device=c.Device;nameLabel.Text=device.Caps.Name;
            status.Text="Conectată · control disponibil";
            statusDetail.Text=device.Caps.Inputs+" intrări · "+device.Caps.Outputs+" ieșiri · driver "+VersionText(device.Version);
            rateLabel.Text=c.Rate>0?c.Rate.ToString("N0",CultureInfo.GetCultureInfo("ro-RO"))+" Hz":"—";
            channels.Children.Clear();for(ushort i=0;i<device.Caps.Outputs;i++)AddChannel(i,c.Levels[i],c.Mutes[i]!=0);
            clockChoice.Items.Clear();string[] names={"Intern","Word Clock","Super Clock","S/PDIF","ADAT","ESync","ESync96","MTC"};
            for(int i=0;i<names.Length;i++)if((device.Caps.InputClocks&(1u<<i))!=0){Choice choice=new Choice {Id=i,Name=names[i]};clockChoice.Items.Add(choice);if(c.Clock==i)clockChoice.SelectedItem=choice;}
            clockChoice.IsEnabled=false;applyClock.IsEnabled=false;message.Text="Conectare realizată. Nu au fost schimbate setările audio.";timer.Start();
        }
        void AddChannel(ushort channel,int initial,bool muted) {
            Grid row=new Grid();row.ColumnDefinitions.Add(new ColumnDefinition {Width=new GridLength(110)});
            row.ColumnDefinitions.Add(new ColumnDefinition());row.ColumnDefinitions.Add(new ColumnDefinition {Width=new GridLength(180)});
            row.Children.Add(Stack(Text("OUT "+(channel+1).ToString("00"),16,Ink),Text("Ieșire fizică",11,Muted)));
            StackPanel volume=new StackPanel {Margin=new Thickness(12,0,22,0)};
            TextBlock value=Text(LevelText(initial),12,Accent);volume.Children.Add(value);
            Slider slider=new Slider {Minimum=-128,Maximum=6,Value=initial/256.0,TickFrequency=1,IsSnapToTickEnabled=false,Foreground=Accent,Margin=new Thickness(0,8,0,0)};
            slider.ValueChanged+=delegate {value.Text=slider.Value<=-128?"−∞ dB":slider.Value.ToString("0.0",CultureInfo.InvariantCulture)+" dB";};volume.Children.Add(slider);Grid.SetColumn(volume,1);row.Children.Add(volume);
            StackPanel actions=new StackPanel {Orientation=Orientation.Horizontal,VerticalAlignment=VerticalAlignment.Center};
            Button apply=Button("Aplică",true);apply.Click+=delegate {RunWrite(delegate {device.SetValue(3,0,channel,(int)Math.Round(slider.Value*256));},"Nivel aplicat pe ieșirea "+(channel+1)+".");};
            Button mute=Button(muted?"Unmute":"Mute",false);bool currentMute=muted;
            mute.Click+=delegate {bool wanted=!currentMute;if(RunWrite(delegate {device.SetValue(16,0,channel,wanted?1:0);},wanted?"Ieșire oprită (mute).":"Ieșire reactivată.")){currentMute=wanted;mute.Content=wanted?"Unmute":"Mute";}};
            actions.Children.Add(apply);actions.Children.Add(mute);Grid.SetColumn(actions,2);row.Children.Add(actions);
            channels.Children.Add(Card(row,new Thickness(0,0,0,10)));
        }
        bool RunWrite(Action write,string success) {
            if(device==null || busy){message.Text="Placa nu este disponibilă.";return false;}
            try{write();message.Text=success;return true;}catch(Exception e){message.Text="Setarea nu a fost aplicată: "+e.Message;return false;}
        }
        async Task ReadRate() {
            if(busy || device==null || closed)return;busy=true;
            EchoDevice d=device;
            try {int value=await Task.Run(delegate{return d.ReadValue(32,0xffff,0xffff);});if(!closed)rateLabel.Text=value.ToString("N0",CultureInfo.GetCultureInfo("ro-RO"))+" Hz";}
            catch(Exception e){if(!closed){timer.Stop();ShowError(e);}}finally{busy=false;}
        }
        void ShowError(Exception e) {
            status.Text="Conectarea nu a reușit";statusDetail.Text=e.Message;
            message.Text="Nicio valoare demonstrativă. Verifică driverul și reîmprospătează.";
            clockChoice.IsEnabled=false;applyClock.IsEnabled=false;
        }
        static string LevelText(int value){return value<=-32768?"−∞ dB":(value/256.0).ToString("0.0",CultureInfo.InvariantCulture)+" dB";}
        public static string VersionText(uint v){return ((v>>16)&255)+"."+((v>>8)&255);}
    }

    public static class Program {
        [STAThread] public static int Main(string[] args) {
            try {
                if(args.Contains("--self-test")) {SelfTest();return 0;}
                int diagnostic=Array.IndexOf(args,"--diagnostic-json");
                if(diagnostic>=0){string result=Diagnostic();if(args.Length>diagnostic+1)File.WriteAllText(args[diagnostic+1],result);else System.Console.WriteLine(result);return 0;}
                int preview=Array.IndexOf(args,"--render-preview");
                string path=preview>=0&&args.Length>preview+1?args[preview+1]:null;
                Application app=new Application();app.Run(new ConsoleWindow(path));return 0;
            } catch(Exception e){System.Console.Error.WriteLine(e);return 1;}
        }
        static void Assert(bool condition,string text){if(!condition)throw new InvalidOperationException("TEST: "+text);}
        public static void SelfTest() {
            byte[] b=EchoDevice.BuildMixer(3,0,7,-3072);
            Assert(b.Length==1060 && BitConverter.ToInt32(b,0)==1,"batch size/count");
            Assert(BitConverter.ToUInt16(b,6)==7 && BitConverter.ToUInt32(b,8)==0,"channel offsets");
            Assert(BitConverter.ToInt32(b,12)==3 && BitConverter.ToInt32(b,20)==-3072,"operation/value offsets");
            Assert(BitConverter.ToUInt32(b,16)==0,"status offset");
            byte[] caps=new byte[680];EchoDevice.Put16(caps,128,0x100);EchoDevice.Put16(caps,152,16);EchoDevice.Put16(caps,154,16);
            EchoCaps parsed=EchoCaps.Parse(caps);Assert(parsed.CardType==0x100&&parsed.Outputs==16&&parsed.Inputs==16,"caps offsets");
            bool rejected=false;try{EchoCaps.Parse(new byte[679]);}catch(ArgumentException){rejected=true;}Assert(rejected,"short caps rejected");
            EchoDevice.Put16(caps,152,65535);rejected=false;try{EchoCaps.Parse(caps);}catch(ArgumentException){rejected=true;}Assert(rejected,"oversized channels rejected");
            Assert(ConsoleWindow.VersionText(0x80600)=="8.6","version");
            System.Console.WriteLine("PASS: 8 ABI serialization/parser checks; no device access or hardware writes.");
        }
        static string Json(string s){return "\""+s.Replace("\\","\\\\").Replace("\"","\\\"").Replace("\r","\\r").Replace("\n","\\n")+"\"";}
        static string Diagnostic() {
            List<string> entries=new List<string>();
            foreach(string path in EchoDevice.Enumerate()) {
                try {using(EchoDevice d=new EchoDevice(path)){entries.Add("{\"path\":"+Json(path)+",\"name\":"+Json(d.Caps.Name)+",\"version\":"+Json(ConsoleWindow.VersionText(d.Version))+",\"outputs\":"+d.Caps.Outputs+",\"inputs\":"+d.Caps.Inputs+"}");}}
                catch(Exception e){entries.Add("{\"path\":"+Json(path)+",\"error\":"+Json(e.Message)+"}");}
            }
            return "{\"schema\":1,\"interfaceGuid\":"+Json(EchoDevice.InterfaceGuid.ToString())+",\"readOnly\":true,\"devices\":["+String.Join(",",entries)+"]}";
        }
    }
}
