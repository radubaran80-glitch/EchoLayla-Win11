// Native Echo 8.6 control client. No original Echo executable is embedded.
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Runtime.InteropServices;
using System.Text;
using Microsoft.Win32.SafeHandles;

namespace EchoConsole {
    public sealed class EchoCaps {
        public string Name;
        public ushort CardType, Outputs, Inputs, OutputPipes, InputPipes;
        public uint InputClocks, DigitalModes;
        public static EchoCaps Parse(byte[] b) {
            if (b == null || b.Length != 680) throw new ArgumentException("Capabilități incomplete.");
            EchoCaps c = new EchoCaps();
            int nameLength=Array.IndexOf<byte>(b,0,0,128);
            c.Name = Encoding.ASCII.GetString(b, 0, nameLength<0?128:nameLength);
            c.CardType = BitConverter.ToUInt16(b,128);
            c.InputClocks = BitConverter.ToUInt32(b,136);
            c.DigitalModes = BitConverter.ToUInt32(b,140);
            c.OutputPipes = BitConverter.ToUInt16(b,148);
            c.InputPipes = BitConverter.ToUInt16(b,150);
            c.Outputs = BitConverter.ToUInt16(b,152);
            c.Inputs = BitConverter.ToUInt16(b,154);
            if (c.Outputs > 32 || c.Inputs > 32 || c.OutputPipes > 32 || c.InputPipes > 32)
                throw new ArgumentException("Număr de canale invalid.");
            return c;
        }
    }
    public sealed class EchoDevice : IDisposable {
        public static readonly Guid InterfaceGuid = new Guid("9781a3c4-ffb1-45ac-b47c-965ca3482c90");
        public const int FunctionBytes = 1056, BatchBytes = 1060;
        private SafeFileHandle handle;
        private readonly object ioSync=new object();
        public readonly string Path;
        public readonly uint Version;
        public readonly EchoCaps Caps;
        private bool mixerOpen;
        [StructLayout(LayoutKind.Sequential)]
        private struct InterfaceData { public int size; public Guid guid; public uint flags; public UIntPtr reserved; }
        [DllImport("setupapi.dll",CharSet=CharSet.Unicode,SetLastError=true)]
        private static extern IntPtr SetupDiGetClassDevs(ref Guid guid, string enumerator, IntPtr parent,uint flags);
        [DllImport("setupapi.dll",SetLastError=true)]
        private static extern bool SetupDiEnumDeviceInterfaces(IntPtr set,IntPtr info,ref Guid guid,uint index,ref InterfaceData data);
        [DllImport("setupapi.dll",CharSet=CharSet.Unicode,SetLastError=true)]
        private static extern bool SetupDiGetDeviceInterfaceDetail(IntPtr set,ref InterfaceData data,IntPtr detail,uint size,out uint required,IntPtr info);
        [DllImport("setupapi.dll")] private static extern bool SetupDiDestroyDeviceInfoList(IntPtr set);
        [DllImport("kernel32.dll",CharSet=CharSet.Unicode,SetLastError=true)]
        private static extern SafeFileHandle CreateFile(string name,uint access,uint share,IntPtr security,uint disposition,uint flags,IntPtr template);
        [DllImport("kernel32.dll",SetLastError=true)]
        private static extern bool DeviceIoControl(SafeFileHandle h,uint code,byte[] input,uint inputSize,byte[] output,uint outputSize,out uint returned,IntPtr overlapped);

        public static List<string> Enumerate() {
            List<string> result = new List<string>(); Guid g = InterfaceGuid;
            IntPtr set=SetupDiGetClassDevs(ref g,null,IntPtr.Zero,0x12);
            if (set==new IntPtr(-1)) throw new Win32Exception(Marshal.GetLastWin32Error());
            try {
                for (uint i=0;i<64;i++) {
                    InterfaceData data=new InterfaceData(); data.size=Marshal.SizeOf(typeof(InterfaceData));
                    if (!SetupDiEnumDeviceInterfaces(set,IntPtr.Zero,ref g,i,ref data)) {
                        int error=Marshal.GetLastWin32Error(); if (error==259) break;
                        throw new Win32Exception(error);
                    }
                    uint needed;
                    SetupDiGetDeviceInterfaceDetail(set,ref data,IntPtr.Zero,0,out needed,IntPtr.Zero);
                    if (needed<8 || needed>65536) throw new InvalidOperationException("Dimensiune SetupAPI invalidă.");
                    IntPtr detail=Marshal.AllocHGlobal((int)needed);
                    try {
                        Marshal.WriteInt32(detail,IntPtr.Size==8 ? 8 : 6);
                        if (!SetupDiGetDeviceInterfaceDetail(set,ref data,detail,needed,out needed,IntPtr.Zero))
                            throw new Win32Exception(Marshal.GetLastWin32Error());
                        string path=Marshal.PtrToStringUni(IntPtr.Add(detail,4));
                        if (!String.IsNullOrEmpty(path)) result.Add(path);
                    } finally { Marshal.FreeHGlobal(detail); }
                }
            } finally { SetupDiDestroyDeviceInfoList(set); }
            return result;
        }
        public EchoDevice(string path) {
            Path=path; handle=CreateFile(path,0xc0000000,3,IntPtr.Zero,3,0,IntPtr.Zero);
            if (handle.IsInvalid) throw new Win32Exception(Marshal.GetLastWin32Error());
            try {
                Version=BitConverter.ToUInt32(Call(0x1d2000,null,4),0);
                Caps=EchoCaps.Parse(Call(0x1d2004,null,680));
            } catch { handle.Dispose(); throw; }
        }
        public byte[] Call(uint code,byte[] input,int outputLength) {
            lock(ioSync) {
            if (handle==null || handle.IsClosed || handle.IsInvalid) throw new ObjectDisposedException("EchoDevice");
            byte[] output=new byte[outputLength]; uint returned;
            if (!DeviceIoControl(handle,code,input,(uint)(input==null?0:input.Length),output,(uint)outputLength,out returned,IntPtr.Zero))
                throw new Win32Exception(Marshal.GetLastWin32Error(),"Echo IOCTL 0x"+code.ToString("X")+" a eșuat");
            if (returned!=(uint)outputLength) throw new InvalidOperationException("Răspuns Echo trunchiat: "+returned+"/"+outputLength);
            return output;
            }
        }
        public void OpenMixer() {
            if (mixerOpen) return;
            uint token=BitConverter.ToUInt32(Call(0x1d2008,null,4),0);
            if (token==0) throw new InvalidOperationException("Driverul nu a deschis mixerul.");
            mixerOpen=true;
        }
        public static byte[] BuildMixer(int tag,uint type,ushort channel,int value) {
            byte[] request=new byte[BatchBytes];
            Put32(request,0,1); Put16(request,6,channel); Put32(request,8,type);
            Put32(request,12,unchecked((uint)tag)); Put32(request,20,unchecked((uint)value));
            return request;
        }
        public byte[] Mixer(int tag,uint type,ushort channel,int value) {
            byte[] result=Call(0x1d2010,BuildMixer(tag,type,channel,value),BatchBytes);
            uint status=BitConverter.ToUInt32(result,16);
            if (status!=0) throw new InvalidOperationException("Mixer Echo: cod "+status+" (funcția "+tag+").");
            return result;
        }
        public int ReadValue(int tag,uint type,ushort channel) { return BitConverter.ToInt32(Mixer(tag,type,channel,0),20); }
        public void SetValue(int tag,uint type,ushort channel,int value) { Mixer(tag,type,channel,value); }
        public byte[] Poll() { return Call(0x1d2014,null,1052); }
        public static void Put32(byte[] b,int at,uint v) { Array.Copy(BitConverter.GetBytes(v),0,b,at,4); }
        public static void Put16(byte[] b,int at,ushort v) { Array.Copy(BitConverter.GetBytes(v),0,b,at,2); }
        public void Dispose() {
            lock(ioSync) {
            if (handle!=null) {
                if (mixerOpen) { try { Call(0x1d200c,new byte[4],0); } catch { } mixerOpen=false; }
                handle.Dispose(); handle=null;
            }
            }
        }
    }
}
