# Internet radio

The speaker can play live MP3 radio streams from the web interface. Open the
device page and choose **Internet radio** to select a station, play or stop it,
or add, edit and delete station entries. The supplied GTA Radio streams are
preloaded; edits are saved in NVS and survive a restart.

Station URLs must use HTTPS. The receiver requests Icecast/Shoutcast metadata
and removes each ICY metadata block from the compressed stream before decoding,
so `StreamTitle` updates appear in the web status and on the display. If a
station has no current title, its station name is shown instead.

Decoded MP3 audio is buffered in PSRAM and passed through the normal output
path, at a fixed unity-gain output level. The output
sample rate follows the MP3 stream, with the same resampling support used by
other sources.

Playback starts once about 5.5 seconds of audio is buffered. If the buffer runs
dry, the receiver logs `Buffer underrun; rebuffering` and refills it before
playing again.

AirPlay takes priority over radio. Taking over stops the radio
request; it does not resume automatically when the other source stops. If the
stream ends or the connection drops, the receiver retries every two seconds.
