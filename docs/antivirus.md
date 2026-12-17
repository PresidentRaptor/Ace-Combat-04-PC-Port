# Antivirus and VirusTotal warnings

Some antivirus engines flag the Windows setup executable. The 2.2.3 Beta
installer was reported at 11-24 of about 70 VirusTotal engines (#7, #11), with
generic names such as `Trojan.GenericKD`, `Trojan:Win32/Yomal!rfn` (Microsoft's
machine-learning detection) and `malicious_confidence_90%`. These are
heuristic and machine-learning verdicts, not matches for a known malware family.

## Why the installer looks suspicious to scanners

The setup program is small, new and unsigned, and its job looks like a dropper's:

- It is not code-signed, and every release has a new hash with no download
  reputation. Microsoft SmartScreen and cloud ML engines treat this as high risk.
- Up to 2.2.3 it carried the runtime as a maximum-compression ZIP inside a .NET
  resource: a large high-entropy blob that hides the executables it writes.
- It writes executables and DLLs to disk and then offers to start one.
- Up to 2.2.3 it made the desktop shortcut by scripting `WScript.Shell` through
  late-bound reflection, a pattern common in script-based malware.
- The executables had little or no version information (company, description).

Many engines on VirusTotal reuse one detection engine (for example, the
Bitdefender `GenericKD` family appears under several vendor names), so one
heuristic verdict can show up as many detections.

## What changed after 2.2.3

- The payload ZIP is stored uncompressed, so scanners can read the embedded
  runtime files directly. The installer is larger as a result.
- The shortcut is created through the shell's typed `IShellLinkW` interface,
  not `WScript.Shell` scripting.
- `ac4.exe`, the launcher and setup carry full version information.

These changes remove the most common heuristic triggers but cannot guarantee a
clean scan. Signing the installer and reporting false positives to vendors
remain the most effective steps.

## Checking a download yourself

1. Download only from this repository's
   [Releases](https://github.com/PresidentRaptor/Ace-Combat-04-PC-Port/releases) page.
2. Compare the file's hash with `SHA256SUMS.txt` from the same release:
   `Get-FileHash .\Ace-Combat-04-PC-Port-<version>-Setup.exe -Algorithm SHA256`
3. If you would rather not run the installer, build from source with the steps
   in the [README](../README.md#build-and-run). The installer is built from
   [`packaging/ac4/installer`](../packaging/ac4/installer) in this repository.

A checksum proves the file is the one the maintainer uploaded. It is not a
signature or proof that software is safe.

## For maintainers: clearing a flagged release

- Submit the exact installer as a false positive to Microsoft
  (<https://www.microsoft.com/en-us/wdsi/filesubmission>, "Software developer")
  and to the other vendors that flag it, starting with the engines whose
  detections are reused by others (Bitdefender, CrowdStrike).
- Rebuild on a clean machine. Never use executable packers such as UPX.
- Sign the installer, launcher and `ac4.exe` when a code-signing route is
  available (for example a free open-source signing programme or Azure
  Trusted Signing). Signing with a consistent identity lets reputation carry
  across releases.
- Link the VirusTotal report and the vendor submissions in the release notes.
