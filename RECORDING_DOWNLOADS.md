# Download roast audio

After installing v0.11.3, refresh the Cubean Wi-Fi dashboard and open **Roast Files → Roast recordings**. Use a phone or computer connected to the same Cubean network as the dashboard.

Choose **Download WAV** for the sound recording. Choose **Crack CSV** from the same row for its timing and detection data. **Roast JSON** appears when the normal roast export exists. The browser saves each file under its original name and shows transfer progress. Keep connected until the download finishes; then open the WAV/CSV pair in `Cubean_FC_Review.html`.

Existing FC2–FC4 recordings are supported. The files remain at the card’s root, not inside `/roast_files`. Downloads do not modify or remove them. The current boot’s last recording appears first and is marked **Last recorded**. After reboot, ordering uses file timestamps where available; random filename order does not indicate roast order when timestamps tie.

## Missing or incomplete recording

- Before CHARGE, enable **Settings → Sound → Roast audio → Record next roast**. Crack assist alone saves no audio. This setting is one-shot and is cleared at reboot.
- After DROP or Stop recording, wait for **Saved to SD**. Refresh the recording list if needed.
- **Incomplete recording — may need recovery** means the WAV header, duration or matching CSV completion marker is missing/inconsistent. You can download those original files for inspection. The download does not repair them or establish that all audio was captured.
- If there is no card or no recording, the page explains that. If the card cannot be read, refresh after checking the device. A recording never made cannot be recovered through the download page.

## Availability

A recording can be downloaded once capture/finalization has finished and the controller is not roasting, heating, calibrating, updating or changing its network. Cooling alone is allowed. Starting another roast interrupts an ongoing download. Retry the entire download afterward. One recording transfer runs at a time across clients. A slow or interrupted transfer fails instead of being marked complete.

The page keeps the controller’s live connection available and uses the browser’s download manager rather than loading the entire WAV into the page’s memory. Recordings can include nearby voices; choose which files to share.

## Developer details

`GET /api/recordings` returns a bounded list of SD-root WAV families. `GET /api/recordings?name=roast_12345678.wav` streams a file as an attachment. The corresponding `_fc.csv` and `.json` are accepted only if that WAV family exists. No uploads, deletion, recording enablement or control commands are added.

Exact `roast_` plus eight hexadecimal digits and one supported suffix are required. Origin checks and cross-site fetch checks apply. Responses are not cached. A single asynchronous reader, a 4 KiB streaming buffer, periodic scheduling yields, per-chunk activity checks and a 30-minute request limit bound the work. Enumeration examines at most 4096 directory entries and returns up to 100 recordings; the page indicates truncation. Interrupted or growing/shrinking files do not receive a successful chunked-response terminator.

Completed-file labeling requires the existing 48 kHz mono PCM16 WAV layout, matching byte sizes and the final CSV COMPLETE timestamp. It is a format/finalization check, not an acoustic-quality check. The parser reads only the WAV header and a bounded CSV tail. Other roast/history file routes are unchanged.
