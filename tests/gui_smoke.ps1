# Run with PowerShell 7 in a fresh process from the repository root.
$ErrorActionPreference = 'Stop'
if (Get-Process -Name keychron-mouse-gui -ErrorAction SilentlyContinue) { throw 'Close the existing GUI first.' }
Add-Type -AssemblyName UIAutomationClient,UIAutomationTypes
Add-Type @'
using System;
using System.Runtime.InteropServices;
public static class SuiteWindow {
 [DllImport("user32.dll")] public static extern IntPtr SetThreadDpiAwarenessContext(IntPtr context);
 [DllImport("user32.dll",EntryPoint="SendMessageW")] public static extern IntPtr SetFocusMessage(IntPtr h,int m,IntPtr w,IntPtr l);
 [StructLayout(LayoutKind.Sequential)] public struct GUIINFO {
   public int size,flags;
   public IntPtr active,focus,capture,menu,move,caret;
   public int x,y,r,b;
 }
 [DllImport("user32.dll")] public static extern bool GetGUIThreadInfo(int thread,ref GUIINFO info);
 public static bool HasFocus(IntPtr h) {
   int pid;
   GUIINFO info=new GUIINFO();
   info.size=Marshal.SizeOf(info);
   return GetGUIThreadInfo(GetWindowThreadProcessId(h,out pid),ref info) && info.focus==h;
 }
 public delegate bool Callback(IntPtr h,IntPtr data);
 [DllImport("user32.dll")] public static extern bool EnumThreadWindows(int id,Callback cb,IntPtr data);
 [DllImport("user32.dll")] public static extern int GetClassName(IntPtr h,System.Text.StringBuilder name,int n);
 [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h,int code);
 public static IntPtr Locate(int tid,string cls) {
   IntPtr found=IntPtr.Zero;
   EnumThreadWindows(tid,(h,d)=>{var buf=new System.Text.StringBuilder(128); GetClassName(h,buf,128);
     if(buf.ToString()==cls)found=h;return true;},IntPtr.Zero);
   return found;
 }
 [DllImport("user32.dll")] public static extern IntPtr SendMessage(IntPtr h,int message,int w,int l);
 [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h,int message,int w,int l);
 [DllImport("user32.dll")] public static extern IntPtr GetDlgItem(IntPtr h,int id);
 [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
 [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr h,IntPtr z,int x,int y,int w,int height,uint flags);
 [DllImport("user32.dll")] public static extern int GetWindowThreadProcessId(IntPtr h,out int process);
}
'@
function Find-SuiteWindow($name) {
    $process.Refresh()
    foreach ($thread in $process.Threads) {
        $handle=[SuiteWindow]::Locate($thread.Id,$name)
        if ($handle -ne [IntPtr]::Zero) { return $handle }
    }
    throw "No window for $name"
}
function Assert-SuiteOwner([IntPtr]$window) {
    $ownerId=0
    [void][SuiteWindow]::GetWindowThreadProcessId($window,[ref]$ownerId)
    if ($ownerId -ne $process.Id) { throw 'Window is not owned by the test process.' }
}
$oldData=$env:APPDATA
$env:APPDATA=(New-Item -ItemType Directory -Path ("build-suite/check-"+[Guid]::NewGuid())).FullName
$main=[IntPtr]::Zero
try {
    $process=Start-Process -FilePath build-suite/keychron-mouse-gui.exe -WindowStyle Hidden -PassThru
    Start-Sleep -Seconds 3
    $window=Find-SuiteWindow 'KeychronMouseGuiWnd'
    Assert-SuiteOwner $window
    $main=$window
    [void][SuiteWindow]::ShowWindow($main,4)
    # Match the per-monitor-aware GUI so SetWindowPos receives physical pixels.
    $previous=[SuiteWindow]::SetThreadDpiAwarenessContext([IntPtr](-4))
    if (!$previous.ToInt64()) { throw 'Per-monitor DPI context unavailable' }
    foreach ($dpi in 96,120,144,192,96) {
        # Simulate WM_DPICHANGED with no suggested rectangle. No system display settings change.
        [void][SuiteWindow]::SendMessage($main,736,($dpi*65537),0)
        [void][SuiteWindow]::SetWindowPos($main,[IntPtr]::Zero,0,0,[int](1080*$dpi/96),[int](720*$dpi/96),22)
        foreach ($compact in $false,$true) {
            foreach ($id in 120..128) {
                $button=[SuiteWindow]::GetDlgItem($main,$id)
                $element=[Windows.Automation.AutomationElement]::FromHandle($button)
                [void][SuiteWindow]::SetFocusMessage($main,40,$button,[IntPtr]1)
                $info=$element.Current
                if (!$info.Name -or ($id -lt 122 -and !$info.Name.Contains(" and ")) -or ![SuiteWindow]::HasFocus($button) -or !$info.IsEnabled -or
                    ![SuiteWindow]::IsWindowVisible($button) -or $info.BoundingRectangle.Width -le 0) {
                    throw "Inaccessible navigation button $id at $dpi DPI name=$($info.Name), enabled=$($info.IsEnabled), keyboard=$($info.IsKeyboardFocusable), bounds=$($info.BoundingRectangle), visible=$([SuiteWindow]::IsWindowVisible($button))"
                }
                # Exercise Space activation on the focused control.
                [void][SuiteWindow]::PostMessage($button,256,32,1)
                [void][SuiteWindow]::PostMessage($button,257,32,-1073741823)
                Start-Sleep -Milliseconds 60
                $page=[SuiteWindow]::GetDlgItem($main,($id-120))
                if (![SuiteWindow]::IsWindowVisible($page)) { throw "Page $id did not open" }
            }
            [void][SuiteWindow]::SendMessage($main,273,4451,0)
        }
        "DPI $dpi - all nine navigation controls accessible in both layouts"
    }
    [void][SuiteWindow]::SendMessage($main,32815,15,0)
    $preview=Find-SuiteWindow 'KcSensitivityPreview'
    Assert-SuiteOwner $preview
    $start=[Windows.Automation.AutomationElement]::FromHandle([SuiteWindow]::GetDlgItem($preview,1))
    $close=[SuiteWindow]::GetDlgItem($preview,2)
    if ($start.Current.IsEnabled -or !$start.Current.Name -or ![SuiteWindow]::IsWindowVisible($close)) {
        throw 'Incorrect trial controls on unqualified hardware'
    }
    [void][SuiteWindow]::PostMessage($close,256,27,0)
    Start-Sleep -Milliseconds 350
    if ([SuiteWindow]::IsWindowVisible($preview)) { throw 'Escape failed' }
    'Preview gate and Escape passed'
} finally {
    if ($previous) { [void][SuiteWindow]::SetThreadDpiAwarenessContext($previous) }
    $env:APPDATA=$oldData
    if ($main -ne [IntPtr]::Zero -and !$process.HasExited) {
        Assert-SuiteOwner $main
        [void][SuiteWindow]::PostMessage($main,16,0,0)
        if (!$process.WaitForExit(5000)) { throw 'GUI did not close' }
    }
}
