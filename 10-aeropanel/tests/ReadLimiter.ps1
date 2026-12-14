Add-Type @"
using System.Runtime.InteropServices;
public class ReadOnlyProbe {
[DllImport("AeroFrameLimiter.dll", CallingConvention=CallingConvention.Cdecl,CharSet=CharSet.Unicode,ExactSpelling=true)]
public static extern int ReadDriverLimit(string name,out uint fps);
[DllImport("AeroFrameLimiter.dll",CallingConvention=CallingConvention.Cdecl)]
public static extern int ReadModes();
}
"@
[uint32]$fps=0
foreach($game in '', 'cs2.exe','AeroPanel-NoSuchTest.exe'){
 $rc=[ReadOnlyProbe]::ReadDriverLimit($game,[ref]$fps)
 "$game status=$rc fps=$fps"
}
[ReadOnlyProbe]::ReadModes()
