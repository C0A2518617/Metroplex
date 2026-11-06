# クラッシュ等のエラーダイアログ(「~.exe - アプリケーション エラー」など)を検出する監視。
# AIや自動実行は画面のダイアログを見られず、ダイアログが出たプロセスは OK 待ちで止まる。
# 検出したら out/error-dialogs.log に記録し、OK を押して止まったプロセスを解放し、終了コード 3 で終了する。
# バックグラウンドで起動しておけば、終了=ダイアログ検出の通知になる。
#   powershell -NoProfile -File scripts/watch_error_dialogs.ps1            # 検出まで監視
#   powershell -NoProfile -File scripts/watch_error_dialogs.ps1 -KeepWatching  # 検出後も監視を続ける
#   powershell -NoProfile -File scripts/watch_error_dialogs.ps1 -NoDismiss      # 記録だけ(OKを押さない)
param(
    [int]$IntervalMs = 500,
    [int]$TimeoutSeconds = 0,      # 0 = 無期限
    [switch]$KeepWatching,
    [switch]$NoDismiss,
    [string]$Log = (Join-Path (Split-Path $PSScriptRoot -Parent) 'out\error-dialogs.log')
)

Add-Type -TypeDefinition @'
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Text;
public static class DialogProbe {
    delegate bool EnumProc(IntPtr h, IntPtr l);
    [DllImport("user32.dll")] static extern bool EnumWindows(EnumProc p, IntPtr l);
    [DllImport("user32.dll")] static extern bool EnumChildWindows(IntPtr h, EnumProc p, IntPtr l);
    [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetWindowText(IntPtr h, StringBuilder s, int n);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetClassName(IntPtr h, StringBuilder s, int n);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
    [DllImport("user32.dll")] static extern IntPtr SendMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
    const uint BM_CLICK = 0x00F5, WM_CLOSE = 0x0010;
    public class Hit { public IntPtr Handle; public uint Pid; public string Title; public string Text; public IntPtr OkButton; }
    static string Str(Action<StringBuilder> f) { var s = new StringBuilder(1024); f(s); return s.ToString(); }
    public static List<Hit> Find(string titlePattern) {
        var re = new System.Text.RegularExpressions.Regex(titlePattern);
        var hits = new List<Hit>();
        EnumWindows((h, l) => {
            if (!IsWindowVisible(h)) return true;
            string cls = Str(s => GetClassName(h, s, s.Capacity));
            if (cls != "#32770") return true;
            string title = Str(s => GetWindowText(h, s, s.Capacity));
            if (!re.IsMatch(title)) return true;
            var hit = new Hit { Handle = h, Title = title };
            uint pid; GetWindowThreadProcessId(h, out pid); hit.Pid = pid;
            var text = new List<string>();
            EnumChildWindows(h, (c, l2) => {
                string ccls = Str(s => GetClassName(c, s, s.Capacity));
                string ctext = Str(s => GetWindowText(c, s, s.Capacity));
                if (ccls == "Static" && ctext.Length > 0) text.Add(ctext);
                if (ccls == "Button" && hit.OkButton == IntPtr.Zero && (ctext == "OK" || ctext == "OK" || ctext == "&OK")) hit.OkButton = c;
                return true;
            }, IntPtr.Zero);
            hit.Text = string.Join(" ", text);
            hits.Add(hit);
            return true;
        }, IntPtr.Zero);
        return hits;
    }
    public static void Dismiss(Hit hit) {
        if (hit.OkButton != IntPtr.Zero) SendMessage(hit.OkButton, BM_CLICK, IntPtr.Zero, IntPtr.Zero);
        else SendMessage(hit.Handle, WM_CLOSE, IntPtr.Zero, IntPtr.Zero);
    }
}
'@

# アプリケーション エラー / Application Error / 動作を停止 / has stopped working / WebView2 等のクラッシュ
$pattern = 'アプリケーション エラー|Application Error|動作を停止|has stopped working|が応答していません|Runtime Error'
New-Item -ItemType Directory -Force (Split-Path $Log -Parent) | Out-Null
$started = Get-Date
$seen = @{}
$found = 0

while ($true) {
    foreach ($hit in [DialogProbe]::Find($pattern)) {
        $key = [string]$hit.Handle
        if ($seen.ContainsKey($key)) { continue }
        $seen[$key] = $true
        $found++
        $proc = Get-Process -Id $hit.Pid -ErrorAction SilentlyContinue
        $name = if ($proc) { $proc.ProcessName } else { '?' }
        $line = '{0:yyyy-MM-dd HH:mm:ss} pid={1} process={2} title="{3}" text="{4}" dismissed={5}' -f
            (Get-Date), $hit.Pid, $name, $hit.Title, $hit.Text, (-not $NoDismiss)
        Add-Content -Path $Log -Value $line -Encoding UTF8
        Write-Output "ERROR DIALOG: $line"
        if (-not $NoDismiss) { [DialogProbe]::Dismiss($hit) }
    }
    if ($found -gt 0 -and -not $KeepWatching) { exit 3 }
    if ($TimeoutSeconds -gt 0 -and ((Get-Date) - $started).TotalSeconds -ge $TimeoutSeconds) { exit 0 }
    Start-Sleep -Milliseconds $IntervalMs
}
