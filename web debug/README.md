# PRO-X Web Debug v0.6.1

A local Node.js diagnostic workspace for viewing PSPLink lines and recording the PSP's analog audio input. Its MVC layout is `models/` for logs and sessions, `controllers/` for HTTP routes, and `views/` with `public/` for the browser interface.

## Start on Windows

Run this from the repository root with Node.js 20 or newer.

```powershell
Set-Location 'web debug'
npm start
```

Open [http://127.0.0.1:1717](http://127.0.0.1:1717). The same command starts the PSPLink host and capture script. There are no npm dependencies to install. If npm is unavailable, run `node server.js` from the same folder.

The required compiled PSPLink v3.2.1 files are under `PSPLink/bin/` locally. A fresh checkout retrieves the pinned original release assets on first launch, verifies their SHA-256 digests and extracts just the host executable, its three dependent DLLs and `usbhostfs.prx`. For an offline setup using those two original ZIPs, run `powershell.exe -NoProfile -File .\PSPLink\setup.ps1 -ArchiveDirectory 'C:\path\to\archives'` from `web debug`.

To capture PSPLink traffic, set up the compatible USB Type B driver on Windows and a PSPLink trace source on the PSP. The web server and PSPLink host ports listen on loopback.

## Record a session

1. Under **Fuentes de la sesión**, choose **Solo audio**, **Solo PSPLink** or **Audio y PSPLink**.
2. For audio, choose **Habilitar entradas**, select the intended input and use **Probar nivel**. The optional filter setting controls the browser's requested echo cancellation, noise suppression and automatic gain. For PSPLink, connect USB and look for live lines in the right pane.
3. Choose **Grabar**. **Marcar X** timestamps the browser button click. In a combined session, compare the mark with the PC timestamps in PSPLink and the elapsed position in the audio.
4. Choose **Detener** to play and download the selected files. PSPLink can continue if the audio input disconnects, and audio can continue if the PSPLink feed stops. A PSPLink-only session requires no microphone permission.

Recordings, raw PSPLink logs and session files stay under `.local/`. Source logs retain the timestamp from the capture script. Session metadata stores the browser start and stop times, each manual marker and its elapsed time, and the log files observed during capture. Leave the page open until saving completes.

Every audio capture saves a separate `audio.log` in JSON Lines format. It records start and stop times, manual marks, and meter samples at approximately 100 ms intervals while the browser runs the meter. Sample times use the PC clock at audio start plus elapsed time. Each sample reports RMS and peak levels in dBFS and an estimated dominant frequency in hertz. A quiet frame can have a null frequency. Measurements are estimates from the browser signal. Combined capture also saves the original PSPLink lines separately in `psplink.log`.

## Capture controls

`PSPLink/Capture.cmd` starts the same capture script on its own. Use one receiver per PSP. With an existing USBHostFS process, start the web server with `$env:PROX_PSP_LINK_LISTEN_ONLY='1'` and set `$env:PROX_PSP_LINK_PORT` to that receiver's base port. The default base port is `11780`. `$env:PROX_WEB_ONLY='1'` starts only the web server. These environment options apply to the current PowerShell session.

If an existing capture CMD is already writing a timestamped file, set `$env:PROX_PSP_LINK_LOG='C:\path\to\PROX-USB-capture.txt'` before `npm start`. Web Debug reads that file and saves its own session alongside the audio without starting a second receiver. If the CMD creates a new file, update the path before restarting Web Debug.

The capture script shares an empty local directory with PSPLink. The unmodified PSPLink executables and Windows runtime files are provisioned locally from the official [PSPLink v3.2.1 release](https://github.com/pspdev/psplinkusb/releases/tag/v3.2.1). Thanks to James F, Julian T, Rasmus B, John Kelley and the PSPDEV contributors for PSPLink and its Windows and PSP transport. Its license is included in [PSPLink/LICENSE-PSPLink.txt](PSPLink/LICENSE-PSPLink.txt).
