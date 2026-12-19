#!/usr/bin/env bash
# Optional real USB-MIDI test: run the upstream fm1-live emulator with --usb (which plugs an
# emulated FM-1 onto the host's MIDI bus as a virtual ALSA sequencer port) and talk to it with
# the core SysEx installer. Records SKIPPED (with the reason) when the host cannot run it.
#
# PASS / SKIPPED exit 0, FAIL exit 1.
set -u

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT" || exit 2

EMU="${FM1ZERO_TEST_EMU:-/tmp/fm1emu-x64/fm1-emu-0.6.0-linux-x86_64}"
PKG="${FM1ZERO_TEST_PKG:-/tmp/zp12.fwsc}"
CXX="${CXX:-g++}"

skip() { echo "SKIPPED: $*"; exit 0; }
fail() { echo "FAIL: $*"; exit 1; }

# 1. prerequisites: emulator binary, package, ALSA sequencer access
[ -x "$EMU/fm1-live" ] || skip "fm1-live not present at $EMU (set FM1ZERO_TEST_EMU)"
[ -f "$PKG" ] || skip "test package not present at $PKG (set FM1ZERO_TEST_PKG)"
if [ ! -r /dev/snd/seq ] || [ ! -w /dev/snd/seq ]; then
    skip "ALSA sequencer /dev/snd/seq not accessible as $(id -un); requires audio group or root"
fi

# 2. build the sequencer-MIDI probe (tests/usb_installer_probe.cpp)
BUILD="${TMPDIR:-/tmp}/fm1zero-usb-test.$$"
mkdir -p "$BUILD" || exit 2
EMU_PID=""
cleanup() {
    if [ -n "$EMU_PID" ]; then kill "$EMU_PID" 2>/dev/null || true; wait "$EMU_PID" 2>/dev/null || true; fi
    rm -rf "$BUILD"
}
trap cleanup EXIT

echo "building USB probe..."
if ! "$CXX" -std=c++17 -I "$ROOT/src/core" tests/usb_installer_probe.cpp \
        src/core/fm1_sysex.cpp src/core/fwsc.cpp src/core/sha256.cpp src/core/paths.cpp \
        -lasound -o "$BUILD/usb_probe"; then
    fail "cannot build usb_installer_probe (needs libasound headers, pkg-config alsa)"
fi

# 3. start the emulator with --usb; it needs a display (X11) and ALSA audio
echo "starting fm1-live --usb ..."
timeout 45 "$EMU/fm1-live" --fwsc "$PKG" --usb >"$BUILD/emu.log" 2>&1 &
EMU_PID=$!

port_ready=0
for _ in $(seq 1 20); do
    if aconnect -i -o 2>/dev/null | grep -q '(emu)'; then port_ready=1; break; fi
    if ! kill -0 "$EMU_PID" 2>/dev/null; then break; fi
    sleep 0.5
done
if [ "$port_ready" -ne 1 ]; then
    tail -5 "$BUILD/emu.log" | sed 's/^/  emu: /'
    skip "fm1-live --usb did not create a virtual MIDI port (needs X11/ALSA audio; see log above)"
fi
echo "virtual MIDI port:"
aconnect -i -o 2>/dev/null | grep '(emu)' | sed 's/^/  /'

# 4. handshake over the real ALSA sequencer routing
echo "probe handshake ..."
HS_OUT="$(timeout 15 "$BUILD/usb_probe" --handshake-only 2>&1)"
HS_RC=$?
echo "$HS_OUT" | sed 's/^/  /'
if [ "$HS_RC" -eq 2 ]; then
    skip "handshake not possible: $(echo "$HS_OUT" | tail -1)"
elif [ "$HS_RC" -ne 0 ]; then
    fail "handshake failed (rc=$HS_RC)"
fi

# 5. attempt the full install through installOverLink over the emulated USB-MIDI device.
#    The emulated FM-1 detaches on UPGRADE and re-enumerates a few seconds later (fm1-live log:
#    'USB: the device left the bus'), and the note says the emulator creates an ALSA sequencer
#    user client, not a /dev/snd/midiC*D* rawmidi node. Record that limitation as SKIPPED if
#    installOverLink cannot complete on this transport.
echo "probe install ..."
INST_OUT="$(timeout 35 "$BUILD/usb_probe" --install "$PKG" 2>&1)"
INST_RC=$?
echo "$INST_OUT" | sed 's/^/  /'
grep -q 'USB: the device left the bus' "$BUILD/emu.log" && \
    echo "  emu: device detached during UPGRADE (emulator re-enumerates after ~7 s)"

if [ "$INST_RC" -eq 0 ]; then
    echo "USB INSTALLER TEST PASSED"
    exit 0
fi

if echo "$INST_OUT" | grep -q 'the update loader did not appear'; then
    skip "handshake works over fm1-live --usb, but installOverLink waits for the loader on the same link; the emulated device detaches on UPGRADE and re-enumerates as a new ALSA client (host AlsaMidiLink requires /dev/snd/midiC*D* rawmidi, which fm1-live --usb does not create)"
fi
fail "install probe failed (rc=$INST_RC)"
