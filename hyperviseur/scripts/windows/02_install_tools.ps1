# Phase 2: install Visual Studio 2022 Community with the exact WDK-ready
# workloads, plus WinDbg, DebugView, the Sysinternals suite, and git/7zip.

. (Join-Path $PSScriptRoot '_common.ps1')
Assert-Admin

Log-Info 'Phase 2 - install build + debug tools'

# --- Visual Studio 2022 Community ---
$vsComponents = @(
    'Microsoft.VisualStudio.Workload.NativeDesktop',
    'Microsoft.VisualStudio.Workload.VisualStudioExtension',  # for MASM integration
    'Microsoft.VisualStudio.Component.VC.Tools.x86.x64',
    'Microsoft.VisualStudio.Component.VC.ATL',
    'Microsoft.VisualStudio.Component.VC.ATLMFC',
    'Microsoft.VisualStudio.Component.Windows11SDK.22621',
    'Microsoft.VisualStudio.Component.VC.Runtimes.x86.x64.Spectre',
    'Microsoft.VisualStudio.Component.VC.ATL.Spectre',
    'Microsoft.VisualStudio.Component.VC.ATLMFC.Spectre',
    'Microsoft.VisualStudio.Component.Windows11SDK.22621.Desktop',
    'Microsoft.Component.MSBuild',
    'Microsoft.VisualStudio.Component.Git'
)
$vsOverride = '--quiet --wait --norestart ' +
              '--add ' + ($vsComponents -join ' --add ') +
              ' --includeRecommended'

if (Is-Installed 'Visual Studio Community 2022*') {
    Log-Ok 'Visual Studio Community 2022 already installed (verify components in VS Installer)'
} else {
    Winget-Install 'Microsoft.VisualStudio.2022.Community' @('--override', $vsOverride)
}

# --- WinDbg (new UI) ---
if (Is-Installed 'WinDbg*') {
    Log-Ok 'WinDbg already installed'
} else {
    Winget-Install 'Microsoft.WinDbg'
}

# --- Sysinternals (DebugView, ProcExp, ProcMon, etc.) ---
if (Is-Installed 'Sysinternals Suite*') {
    Log-Ok 'Sysinternals suite already installed'
} else {
    Winget-Install '9P7KNL5RWT25' # msstore id for Sysinternals Suite
}

# --- Git, 7zip (used by later scripts) ---
Winget-Install 'Git.Git'
Winget-Install '7zip.7zip'

Log-Ok 'Phase 2 done.'
Log-Warn 'If the VS installer ran in the background, wait for it to finish before Phase 3.'
