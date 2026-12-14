# Lists the processes that have a file open, using Windows' Restart Manager. Use it when linking fails with
# "Permission denied" or a file can't be replaced.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\who-locks.ps1 build\bin\SalesManager.exe

param([Parameter(Mandatory = $true, ValueFromRemainingArguments = $true)][string[]]$Path)

$code = @'
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
public static class WhoLocks {
    [StructLayout(LayoutKind.Sequential)]
    struct RM_UNIQUE_PROCESS { public int dwProcessId; public System.Runtime.InteropServices.ComTypes.FILETIME ProcessStartTime; }
    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    struct RM_PROCESS_INFO {
        public RM_UNIQUE_PROCESS Process;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 256)] public string strAppName;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 64)] public string strServiceShortName;
        public int ApplicationType; public uint AppStatus; public uint TSSessionId;
        [MarshalAs(UnmanagedType.Bool)] public bool bRestartable;
    }
    [DllImport("rstrtmgr.dll", CharSet = CharSet.Unicode)] static extern int RmStartSession(out uint handle, int flags, string key);
    [DllImport("rstrtmgr.dll")] static extern int RmEndSession(uint handle);
    [DllImport("rstrtmgr.dll", CharSet = CharSet.Unicode)]
    static extern int RmRegisterResources(uint handle, uint files, string[] names, uint apps, RM_UNIQUE_PROCESS[] procs, uint services, string[] serviceNames);
    [DllImport("rstrtmgr.dll")]
    static extern int RmGetList(uint handle, out uint needed, ref uint count, [In, Out] RM_PROCESS_INFO[] info, ref uint reasons);
    public static List<int> Pids(string path) {
        var result = new List<int>();
        uint handle;
        if (RmStartSession(out handle, 0, Guid.NewGuid().ToString()) != 0) return result;
        try {
            RmRegisterResources(handle, 1, new[] { path }, 0, null, 0, null);
            uint needed = 0, count = 0, reasons = 0;
            RmGetList(handle, out needed, ref count, null, ref reasons);
            if (needed > 0) {
                var info = new RM_PROCESS_INFO[needed];
                count = needed;
                RmGetList(handle, out needed, ref count, info, ref reasons);
                foreach (var i in info) result.Add(i.Process.dwProcessId);
            }
        } finally { RmEndSession(handle); }
        return result;
    }
}
'@
Add-Type -TypeDefinition $code

foreach ($p in $Path) {
    $full = (Resolve-Path $p).Path
    $pids = [WhoLocks]::Pids($full)
    if ($pids.Count -eq 0) {
        "$full`: nothing has it open"
        continue
    }
    foreach ($procId in $pids) {
        $proc = Get-CimInstance Win32_Process -Filter "ProcessId = $procId"
        "$full`: PID $procId, $($proc.Name), started $($proc.CreationDate)`n    $($proc.CommandLine)"
    }
}
