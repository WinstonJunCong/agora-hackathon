# Pothole relay web pages

Browser pages that turn the device's frames and detections into a live Agora
stream.

| File | Purpose |
| --- | --- |
| `relay.html` | Presenter page. Polls the device, draws boxes and a status banner on a 480x480 canvas, and publishes video plus mic and alert-tone audio to Agora. |
| `viewer.html` | Audience page. Joins the same channel and plays the stream. |
| `healthcheck.html` | Checks that the Agora config can join the channel. |
| `mock_device.py`, `mock/` | Fake device (stdlib only) for testing without the board. |
| `config.example.js` | Copy to `config.js` (gitignored) and fill in the App ID, optional temporary token, channel and device address. |

## Run locally

From this `web/` folder:

```sh
cp config.example.js config.js         # once, then edit
python3 -m http.server 8765 --bind 127.0.0.1
```

Serving from `127.0.0.1` keeps the pages in a secure context, which the
browser needs for the microphone and `captureStream`.

Optional fake device, in a second terminal:

```sh
python3 mock_device.py                 # http://127.0.0.1:8787
```

It cycles every 20 s through road clear, one pothole (83%), two potholes plus
one below threshold, and an error status.

Then open:

- Relay: http://127.0.0.1:8765/relay.html. Set the device address (for the
  mock, `http://127.0.0.1:8787`), wait for "Connected", then press Go live.
- Viewer: http://127.0.0.1:8765/viewer.html, then press Tap to join. It waits
  for the broadcast and starts playback when the relay goes live.

Keep the relay tab in the foreground while live; browsers slow timers in
background tabs, which lowers the stream frame rate.

## Real use

- The laptop running the relay and the device must be on the same network,
  for example a phone hotspot. The relay fetches `http://<device>/frame.jpg`
  and `http://<device>/detections.json` directly.
- The viewer can be on any network; it only needs Agora.
- To share the viewer beyond this laptop, host `viewer.html` and `config.js`
  on any HTTPS static host, or open it on another machine that has its own
  `config.js`.
- Temporary tokens expire. When joining fails with a token error, generate a
  new one in the Agora console and update `config.js`.
- If the microphone is blocked, the relay still publishes video and the alert
  tone, and shows "Mic unavailable".
