# Phase 7: provision a Windows 10 LTSC target VM in VMware Workstation with
# nested VT-x + EPT + perf counters on. Does NOT install Windows for you;
# it just builds the VM, attaches the ISO, and patches the .vmx. Boot the VM
# once, run the Windows installer, take a snapshot named 'clean'.

[CmdletBinding()]
param(
    [string]$VmName = 'hyperviseur-target',
    [string]$VmDir  = 'C:\VMs',
    [string]$IsoUrl = 'https://software-download.microsoft.com/download/pr/19043.928.210409-1212.20h1_release_svc_refresh_CLIENTENTERPRISEEVAL_OEMRET_x64FRE_en-us.iso',
    [int]   $Cpus   = 4,
    [int]   $MemMB  = 8192,
    [int]   $DiskGB = 60
)

. (Join-Path $PSScriptRoot '..\windows\_common.ps1')
Assert-Admin

Log-Info "Phase 7 - create VM '$VmName'"

$vmrun = (Get-ChildItem 'C:\Program Files*\VMware\VMware Workstation' -Filter vmrun.exe -ErrorAction SilentlyContinue |
          Select-Object -First 1).FullName
if (-not $vmrun) { throw 'vmrun.exe not found. Run Phase 4 first.' }
$vmwareBase = Split-Path $vmrun -Parent

Ensure-Dir $VmDir
$vmFolder = Join-Path $VmDir $VmName
Ensure-Dir $vmFolder

# Download ISO if needed.
$iso = Join-Path $script:BuildDir 'win10-ltsc.iso'
if (-not (Test-Path $iso)) {
    Fetch-File $IsoUrl $iso
} else {
    Log-Ok "ISO already at $iso"
}

$vmdk = Join-Path $vmFolder "$VmName.vmdk"
$vmx  = Join-Path $vmFolder "$VmName.vmx"

# Create the disk.
if (-not (Test-Path $vmdk)) {
    $vdisk = Join-Path $vmwareBase 'vmware-vdiskmanager.exe'
    if (-not (Test-Path $vdisk)) { throw "vmware-vdiskmanager.exe not found at $vdisk" }
    & $vdisk -c -s "${DiskGB}GB" -a lsilogic -t 0 "$vmdk" | Out-Null
    Log-Ok "created disk $vmdk"
} else {
    Log-Ok "disk already at $vmdk"
}

# Write the .vmx.
$vmxContent = @"
.encoding = "windows-1252"
config.version = "8"
virtualHW.version = "21"
displayName = "$VmName"
guestOS = "windows9-64"
firmware = "efi"
memsize = "$MemMB"
numvcpus = "$Cpus"
cpuid.coresPerSocket = "$Cpus"

# Nested VT-x + EPT, perf counters, and hide the outer hypervisor.
vhv.enable = "TRUE"
vpmc.enable = "TRUE"
hypervisor.cpuid.v0 = "FALSE"
monitor.virtual_exec = "hardware"
monitor.virtual_mmu  = "hardware"

# Disk + CD
scsi0.present = "TRUE"
scsi0.virtualDev = "lsilogic"
scsi0:0.present = "TRUE"
scsi0:0.fileName = "$($VmName).vmdk"
sata0.present = "TRUE"
sata0:1.present = "TRUE"
sata0:1.fileName = "$iso"
sata0:1.deviceType = "cdrom-image"

# NIC bridged
ethernet0.present = "TRUE"
ethernet0.virtualDev = "e1000e"
ethernet0.connectionType = "bridged"

# USB + sound off for now, snapshot friendly
usb.present = "FALSE"
sound.present = "FALSE"
tools.syncTime = "TRUE"

# Enable serial COM1 captured to a file (useful if kdnet dies).
serial0.present = "TRUE"
serial0.fileType = "file"
serial0.fileName = "$($VmName)-com1.log"

bios.bootOrder = "cdrom,hdd"
"@
$vmxContent | Out-File -FilePath $vmx -Encoding ASCII
Log-Ok "wrote $vmx"

Log-Ok 'Phase 7 done.'
Write-Host ''
Write-Host "Next steps (manual, in VMware GUI):" -ForegroundColor Yellow
Write-Host "  1. File / Open / $vmx"
Write-Host "  2. Power On the VM, install Windows 10 LTSC normally"
Write-Host "  3. Inside the guest, as admin:"
Write-Host "     bcdedit /set testsigning on"
Write-Host "     bcdedit /set debug on"
Write-Host "     bcdedit /dbgsettings net hostip:<dev-host-ip> port:50000 key:<key from secrets\kdnet.key>"
Write-Host "  4. Install .\secrets\hv-test.cer into guest 'Trusted Root CA' and 'Trusted Publishers' stores"
Write-Host "  5. VM / Snapshot / Take Snapshot -> name it 'clean'"
