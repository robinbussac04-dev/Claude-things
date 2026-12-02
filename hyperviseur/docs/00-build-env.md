# Build environment

Three environments, used in order as the project matures. Install them all
up front so a new milestone never waits on tooling.

## Windows dev box

1. **Visual Studio 2022** — Workloads:
   - Desktop development with C++
   - Linux and embedded development with C++ (optional, for clang-format)
2. **Windows SDK** 10.0.22621 or newer (installer in VS).
3. **Windows Driver Kit** matching the SDK version. Grab the `.msi`, run it
   after VS is installed, let it finish the integration step.
4. **Spectre-mitigated libs** — VS Installer / Individual Components / search
   "Spectre", install the MSVC v143 x64 ones.
5. Confirm with: `where ml64` (MASM), `where cl` (MSVC), `where signtool`.

Enable test signing + kernel debug on the target:

```powershell
bcdedit /set testsigning on
bcdedit /debug on
bcdedit /dbgsettings serial debugport:1 baudrate:115200
# or net: bcdedit /dbgsettings net hostip:<ip> port:50000 key:a.b.c.d
```

Reboot. Confirm "Test Mode" watermark in the bottom-right corner.

Produce a signing certificate once:

```powershell
makecert -r -pe -ss PrivateCertStore -n "CN=HyperviseurTest" hv-test.cer
signtool sign /v /s PrivateCertStore /n HyperviseurTest /t http://timestamp.digicert.com hyperviseur.sys
```

## Bochs (software full-VMX emulation)

Linux or WSL2. See `tools/bochs/bochsrc` for the config, build flags above
the file. Put a Windows 10 install ISO at `tools/bochs/images/win10.iso`
and a blank 40 GB flat disk at `tools/bochs/images/win10.img`:

```bash
bximage -q -hd=40 -mode=flat -sectsize=512 images/win10.img
```

## VMware Workstation

Disable Hyper-V on the Windows host:

```powershell
bcdedit /set hypervisorlaunchtype off
# plus: Settings / Core Isolation / Memory Integrity -> Off (reboot)
```

Edit the target VM `.vmx` with the fragment in
`tools/vmware/nested.vmx.patch`. In VMware GUI:

- Processors → Virtualize Intel VT-x/EPT or AMD-V/RVI: **on**
- Processors → Virtualize CPU performance counters: **on**
