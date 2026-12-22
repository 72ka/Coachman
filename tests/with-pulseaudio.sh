#!/bin/sh
# Runs a test with a PulseAudio of its own, laid out like a Sailfish phone's: the
# default output is a silent "sink.null", and music plays on "sink.primary_output".
set -e
dir=$(mktemp -d)
export HOME="$dir" XDG_RUNTIME_DIR="$dir" XDG_CONFIG_HOME="$dir" PULSE_RUNTIME_PATH="$dir/pulse"
unset PULSE_SERVER DBUS_SESSION_BUS_ADDRESS
export PULSE_SERVER="unix:$dir/native"
pulseaudio -n --daemonize=no --exit-idle-time=-1 --use-pid-file=no --disable-shm=yes \
    -L "module-null-sink sink_name=sink.null rate=48000" \
    -L "module-null-sink sink_name=sink.primary_output rate=48000" \
    -L "module-native-protocol-unix socket=$dir/native auth-anonymous=1" 2> "$dir/log" &
pulse=$!
trap 'kill $pulse 2>/dev/null || true; rm -rf "$dir"' EXIT
i=0
until pactl info > /dev/null 2>&1; do
    i=$((i + 1))
    if [ $i -gt 50 ]; then cat "$dir/log"; exit 1; fi
    sleep 0.1
done
pactl set-default-sink sink.null
"$@"
