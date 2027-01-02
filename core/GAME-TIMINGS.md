# Measure game response on the X4 Classic

Use the Daily build with Developer tools. Recording is off by default.

1. From a home tab choose **Menu → Settings**, then press **Right** for **Developer tools**. Press **Turn on**. You can unplug before or after this step.
2. Play **Cold Orbit**, **Breakwater** or **Starboard**. Try a few isolated taps and a quick sequence. Use **Back** twice to save and exit each game. Normal sleep also saves timings.
3. Leave the setting on. When convenient, connect a USB data cable to a trusted computer and wake the Classic. No pairing, special screen or download mode is needed.
4. After reading the log, **Turn off** stops recording and blocks USB requests for saved timings. **Right → Clear** asks for confirmation, then clears the log and turns recording off. Game saves are separate.

Developer tools shows the press count and most recent response. The setting follows the card across sleep and restarts. The most recent 512 arcade presses fit in about 12 KiB at `/Folio/core/game-time.bin`. A turn updates RAM only. Exiting the board or sleeping writes a checked snapshot. Resetting mid-game can lose the latest turns.

While recording is on, any connected computer can request those timings. Anyone with the card can read the file. This recorder excludes menus, books, account details and Wi-Fi entry. It never uploads logs to Relay. The separate live serial console still runs when wired.

## Read from a computer

Use Python 3 with pyserial installed. Close any serial monitor before running the command from the source directory.

```sh
python3 tools/game-log.py
```

Add `--csv session.csv` to save a verified copy under a new filename. If several boards are attached, select the Classic with `--port`. A read never erases the log. Pause while collecting it. If the cable slips or the log changes, reconnect and run the same command again.

The report groups samples by game. Total time runs from the first detected edge through debounce and queueing, drawing and the display driver's return. The panel may still settle afterwards. Each total is calculated before taking the median or 95th percentile. The CSV also shows the mapped button, time since boot in milliseconds, the first input after entering or resuming a board, refresh type and queue overflows observed between samples. A full queue can drop an input. Short or overlapping taps that never pass debounce are invisible. A recorded button can be a no-op under the rules of the current game.
