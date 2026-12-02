# scripts/

Automated setup for the hyperviseur project. Follow `AGENT_SETUP.md` at
the repo root; this directory only holds the executables and templates
that runbook calls.

```
scripts/
  windows/
    _common.ps1               shared helpers (logging, winget, downloads)
    00_preflight.ps1          verify Windows/admin/VT-x/disk/net
    01_disable_hyperv.ps1     disable Hyper-V/HVCI/VBS  (reboot)
    02_install_tools.ps1      VS 2022 + WinDbg + Sysinternals + git
    03_install_wdk.ps1        Windows Driver Kit
    04_install_vmware.ps1     VMware Workstation Pro
    05_configure_bcd.ps1      test signing + kdnet        (reboot)
    06_create_cert.ps1        test-sign certificate (self-signed, 3y)
    08_setup_wsl_bochs.ps1    WSL Ubuntu + Bochs with VMX=2
    09_build.ps1              generate sln/vcxproj, msbuild driver + hvctl
    10_deploy_and_run.ps1     push into VM, sc create/start, hvctl vmx-check
    bootstrap.ps1             run 00..04 in sequence
    templates/                MSBuild templates for the driver + usermode
  vm/
    07_create_vm.ps1          create VMware VM with nested VT-x + EPT
  wsl/
    build_bochs.sh            Bochs 2.8 with --enable-vmx=2
```

All scripts refuse to run without admin, log with `[hv]` prefix, and exit
non-zero on failure. They are safe to re-run (idempotent).

The `secrets/` and `build/` directories at the repo root are created on
demand and are gitignored. They hold the test cert, the kdnet key, the
WDK installer, the Windows 10 ISO, and all MSBuild output.
