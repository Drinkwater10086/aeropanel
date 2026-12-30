using System;
using System.Diagnostics;
using System.Globalization;
using System.Runtime.InteropServices;
using LibreHardwareMonitor.Hardware;

internal static class HardwareSensors
{
    [StructLayout(LayoutKind.Sequential)]
    private struct MemoryStatus
    {
        public uint Length, Load;
        public ulong TotalPhysical, AvailablePhysical, TotalPageFile, AvailablePageFile,
            TotalVirtual, AvailableVirtual, AvailableExtendedVirtual;
    }

    [DllImport("kernel32.dll")]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool GlobalMemoryStatusEx(ref MemoryStatus status);

    private static float UsedMemoryMiB()
    {
        var status = new MemoryStatus { Length = (uint)Marshal.SizeOf<MemoryStatus>() };
        return GlobalMemoryStatusEx(ref status) && status.TotalPhysical >= status.AvailablePhysical
            ? (status.TotalPhysical - status.AvailablePhysical) / 1048576f
            : float.NaN;
    }

    private static float Get(ISensor[] sensors, SensorType type, string name)
    {
        if (sensors != null)
            foreach (var sensor in sensors)
                if (sensor.SensorType == type && sensor.Name == name && sensor.Value is float value)
                    return value;
        return float.NaN;
    }

    [DllImport("kernel32.dll",CharSet=CharSet.Unicode)]
    static extern uint GetPrivateProfileString(string section,string key,string def,System.Text.StringBuilder value,uint size,string file);
    static string Setting(string key){
        var b=new System.Text.StringBuilder(512);
        GetPrivateProfileString("Sources",key,"",b,512,System.IO.Path.GetFullPath("../../AeroPanel.ini",AppContext.BaseDirectory));
        return b.ToString();
    }
    static void Emit(string kind,string id,string name){
        Console.WriteLine("SRC,"+kind+","+id+","+name.Replace('\n',' ').Replace('\r',' '));
    }
    static int Rank(string name,bool graphics){
        string n=name.Trim().ToUpperInvariant();
        if(graphics)return n switch{
            "GPU CORE VOLTAGE" or "GPU CORE" or "VDDGFX" or "GPU VDDGFX" or "GPU VOLTAGE" or "VDDCR_GFX" => 1,_=>99};
        if(n.Contains("SOC")||n.Contains("GFX")||n.Contains("VDDIO"))return 99;
        if((n.Contains("CPU CORE")||n.Contains("VDDCR_CPU")||n.Contains("CPU VDDCR_VDD"))&&
           (n.Contains("SVI3")||n.Contains("SVI2"))&&!n.Contains("VID"))return 0;
        return n switch{
            "CPU VCORE" or "VCORE" or "CPU CORE VOLTAGE" or "VDDCR_CPU" => 1,
            "CORE VID" or "CORE VIDS" or "CPU VID" or "CPU CORE VID" => 3,_=>99};
    }
    sealed class VoltageSource {
        readonly string choice;
        readonly bool graphics;
        readonly System.Collections.Generic.List<(ISensor Sensor,int Rank)> candidates=new();
        public ISensor Active;
        readonly System.Collections.Generic.List<ISensor> vids=new();
        bool average;
        public VoltageSource(bool gpu,string id){graphics=gpu;choice=id;}
        public void Add(IHardware h,bool knownBoard=false){
            if(h==null)return;
            foreach(var sensor in h.Sensors){
                if(sensor.SensorType!=SensorType.Voltage)continue;
                string id=sensor.Identifier.ToString();
                Emit(graphics?"G":"C",id,h.Name+" / "+sensor.Name+" ["+id+"]");
                if(!graphics&&choice.Length==0&&h.HardwareType==HardwareType.Cpu&&sensor.Name.StartsWith("Core #")&&sensor.Name.EndsWith(" VID"))vids.Add(sensor);
                int rank=Rank(sensor.Name,graphics);
                if(knownBoard&&id=="/lpc/it8689e/0/voltage/0")rank=2;
                if(choice.Length!=0)rank=choice==id?0:99;
                if(rank<99)candidates.Add((sensor,rank));
            }
        }
        public bool Needs(IHardware chip){
            foreach(var entry in candidates)if(entry.Sensor.Hardware==chip)return true;
            return false;
        }
        public float Read(){
            float result=float.NaN;
            int rank=99;
            ISensor next=null;
            foreach(var entry in candidates){
                if(entry.Rank>=rank||entry.Sensor.Value is not float v||!float.IsFinite(v)||v<=0||v>3)continue;
                result=v;rank=entry.Rank;next=entry.Sensor;
            }
            bool useAverage=false;
            if(next==null&&vids.Count>0){
                double sum=0;int count=0;
                foreach(var vid in vids)if(vid.Value is float v&&v>0&&v<=3){sum+=v;count++;}
                if(count>0){useAverage=true;result=(float)(sum/count);}
            }
            if(next!=Active||average!=useAverage){
                average=useAverage;
                Active=next;
                Emit(graphics?"GPU":"CPU",next?.Identifier.ToString()??"",average?"Core VID (average)":next?.Name??"N/A");
            }
            return result;
        }
    }
    private static int Main(string[] args)
    {
        if ((args.Length != 1 && args.Length != 2) || !int.TryParse(args[0], out int pid))
            return 2;

        bool full = args.Length == 1;
        bool gpuOnly = !full && args[1]=="gpu-only";
        bool cpuOnly = !full && args[1]=="cpu-only";
        bool voltageOnly = !full && !gpuOnly && !cpuOnly;
        Console.OutputEncoding=new System.Text.UTF8Encoding(false);
        var chosen=Setting("Adapter");
        var cpuVoltage=new VoltageSource(false,Setting("CpuVoltage"));
        var gpuVoltage=new VoltageSource(true,Setting("GpuVoltage"));
        Emit("BEGIN","",full?"full":"cpu");
        using (var owner = Process.GetProcessById(pid))
        {
            var computer = new Computer { IsMotherboardEnabled = !gpuOnly, IsCpuEnabled = full || cpuOnly, IsGpuEnabled = full || gpuOnly };
            try
            {
                computer.Open();
                IHardware cpu = null, gpu = null, board = null;
                foreach (var device in computer.Hardware)
                {
                    switch (device.HardwareType)
                    {
                        case HardwareType.Motherboard: board ??= device; break;
                        case HardwareType.Cpu: cpu ??= device; break;
                        case HardwareType.GpuNvidia:
                        case HardwareType.GpuAmd:
                        case HardwareType.GpuIntel:
                            Emit("A",device.Identifier.ToString(),device.Name+" ["+device.Identifier+"]");
                            if(chosen.Length!=0&&chosen!=device.Identifier.ToString())continue;
                            device.Update();
                            float capacity = Get(device.Sensors, SensorType.SmallData, "GPU Memory Total");
                            if (gpu == null || capacity > Get(gpu?.Sensors, SensorType.SmallData, "GPU Memory Total") ||
                                (device.HardwareType == HardwareType.GpuNvidia && gpu.HardwareType != HardwareType.GpuNvidia &&
                                 !float.IsFinite(Get(gpu?.Sensors, SensorType.SmallData, "GPU Memory Total"))))
                                gpu = device;
                            break;
                    }
                }

                var chips=board?.SubHardware??Array.Empty<IHardware>();
                ISensor[] gpuSensors=null,cpuSensors=null;
                int refresh=0;
                bool discover=true;
                var values = new float[14];
                Array.Fill(values,float.NaN);
                bool boardOnly=false;
                Span<char> line = stackalloc char[240];
                do
                {
                    cpu?.Update();
                    gpu?.Update();
                    foreach(var chip in chips)if(discover||cpuVoltage.Needs(chip))chip.Update();
                    if(discover){
                        cpuVoltage.Add(cpu);
                        foreach(var chip in chips)cpuVoltage.Add(chip,board.Name.Contains("B650M AORUS ELITE AX ICE",StringComparison.OrdinalIgnoreCase));
                        gpuVoltage.Add(gpu);
                        if(voltageOnly){
                            boardOnly=float.IsFinite(cpuVoltage.Read()) &&
                                (Setting("CpuVoltage").Length!=0||board?.Name.Contains("B650M AORUS ELITE AX ICE",StringComparison.OrdinalIgnoreCase)==true);
                        }
                        Emit("END",gpu?.Identifier.ToString()??"",full?"full":"cpu");
                        discover=false;
                    }
                    if(voltageOnly){
                        values[13]=cpuVoltage.Read();
                        if(cpu==null&&(!boardOnly||!float.IsFinite(values[13]))){
                            computer.IsCpuEnabled=true;
                            foreach(var device in computer.Hardware)if(device.HardwareType==HardwareType.Cpu){cpu=device;break;}
                            cpu?.Update();
                            cpuVoltage.Add(cpu);
                            values[13]=cpuVoltage.Read();
                        }
                        boardOnly=float.IsFinite(values[13])&&cpuVoltage.Active!=null&&cpuVoltage.Active.Hardware!=cpu&&!cpuVoltage.Needs(cpu);
                    }else{
                    if(refresh++%15==0){
                        gpuSensors=gpu?.Sensors;
                        cpuSensors=cpu?.Sensors;
                    }
                    values[0] = Get(gpuSensors, SensorType.Temperature, "GPU Core");
                    values[1] = Get(gpuSensors, SensorType.Load, "GPU Core");
                    values[2] = Get(gpuSensors, SensorType.Load, "GPU Video Engine");
                    values[3] = Get(gpuSensors, SensorType.SmallData, "GPU Memory Used");
                    values[4] = Get(gpuSensors, SensorType.Clock, "GPU Core");
                    values[5] = Get(gpuSensors, SensorType.Clock, "GPU Memory");
                    values[6] = Get(gpuSensors, SensorType.Power, "GPU Package");
                    values[7] = gpuVoltage.Read();
                    if(full||cpuOnly){
                    values[8] = Get(cpuSensors, SensorType.Temperature, "Core (Tctl/Tdie)");
                    if (!float.IsFinite(values[8])) values[8] = Get(cpuSensors, SensorType.Temperature, "CPU Package");
                    values[9] = Get(cpuSensors, SensorType.Load, "CPU Total");
                    values[10] = Get(cpuSensors, SensorType.Clock, "Cores (Average)");
                    if(!float.IsFinite(values[10])&&cpuSensors!=null){
                        double sum=0;int count=0;
                        foreach(var sensor in cpuSensors)if(sensor.SensorType==SensorType.Clock&&sensor.Name.StartsWith("CPU Core #")&&sensor.Value is float mhz&&mhz>0){sum+=mhz;count++;}
                        if(count>0)values[10]=(float)(sum/count);
                    }
                    values[11] = Get(cpuSensors, SensorType.Power, "Package");
                    if (!float.IsFinite(values[11])) values[11] = Get(cpuSensors, SensorType.Power, "CPU Package");
                    values[12] = UsedMemoryMiB();
                    values[13] = cpuVoltage.Read();
                    }
                    }
                    "HW".AsSpan().CopyTo(line);
                    int length = 2;
                    foreach (float value in values)
                    {
                        line[length++] = ',';
                        if (float.IsFinite(value) &&
                            value.TryFormat(line[length..], out int written, "G9", CultureInfo.InvariantCulture))
                            length += written;
                        else
                        {
                            "nan".AsSpan().CopyTo(line[length..]);
                            length += 3;
                        }
                    }
                    Console.Out.WriteLine(line[..length]);
                } while (!owner.WaitForExit(2000));
            }
            finally
            {
                computer.Close();
            }
        }
        return 0;
    }
}
