// Optional host probe: talk to the emulated FM-1 over a real ALSA sequencer virtual MIDI port
// (fm1-live --usb creates one named "<product> (emu)").
// Usage: usb_installer_probe --handshake-only | --install PKG.fwsc [--device IDENTITY]
// Exit: 0 ok, 2 skipped (no port / permissions), 1 failed.
#include "fm1_sysex.h"

#include <alsa/asoundlib.h>
#include <poll.h>
#include <chrono>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

using namespace fm1;

class SeqMidiLink : public MidiLink {
public:
    SeqMidiLink() = default;
    ~SeqMidiLink() override { close(); }

    bool open(const std::string& nameFilter) {
        int rc = snd_seq_open(&seq_, "default", SND_SEQ_OPEN_DUPLEX, SND_SEQ_NONBLOCK);
        if (rc < 0) { error_ = std::string("snd_seq_open: ") + snd_strerror(rc); return false; }
        snd_seq_set_client_name(seq_, "fm1zero-usb-probe");
        port_ = snd_seq_create_simple_port(seq_, "probe",
                                           SND_SEQ_PORT_CAP_READ | SND_SEQ_PORT_CAP_WRITE |
                                           SND_SEQ_PORT_CAP_SUBS_READ | SND_SEQ_PORT_CAP_SUBS_WRITE,
                                           SND_SEQ_PORT_TYPE_MIDI_GENERIC | SND_SEQ_PORT_TYPE_APPLICATION);
        if (port_ < 0) { error_ = "cannot create seq port"; close(); return false; }

        // The emulator creates a pair of ports named "<product> (emu)": one write-only subscription
        // port (host -> device) and one read-only subscription port (device -> host). Find both.
        bool foundOut = false, foundIn = false;
        snd_seq_client_info_t* cinfo;
        snd_seq_port_info_t* pinfo;
        snd_seq_client_info_alloca(&cinfo);
        snd_seq_port_info_alloca(&pinfo);
        snd_seq_client_info_set_client(cinfo, -1);
        while (snd_seq_query_next_client(seq_, cinfo) >= 0) {
            const int client = snd_seq_client_info_get_client(cinfo);
            if (client == snd_seq_client_id(seq_)) continue;
            const char* cname = snd_seq_client_info_get_name(cinfo);
            snd_seq_port_info_set_client(pinfo, client);
            snd_seq_port_info_set_port(pinfo, -1);
            while (snd_seq_query_next_port(seq_, pinfo) >= 0) {
                const unsigned caps = snd_seq_port_info_get_capability(pinfo);
                const char* pname = snd_seq_port_info_get_name(pinfo);
                const std::string combined = std::string(cname ? cname : "") + " " + (pname ? pname : "");
                if (combined.find(nameFilter) == std::string::npos) continue;
                // midir virtual pair: the device input port is WRITE|SUBS_WRITE (0x42, host connects_to),
                // the device output port is READ|SUBS_READ (0x21, host connects_from).
                if ((caps & SND_SEQ_PORT_CAP_WRITE) && (caps & SND_SEQ_PORT_CAP_SUBS_WRITE) && !foundOut) {
                    outClient_ = client;
                    outPort_ = snd_seq_port_info_get_port(pinfo);
                    foundOut = true;
                }
                if ((caps & SND_SEQ_PORT_CAP_READ) && (caps & SND_SEQ_PORT_CAP_SUBS_READ) && !foundIn) {
                    inClient_ = client;
                    inPort_ = snd_seq_port_info_get_port(pinfo);
                    foundIn = true;
                }
                name_ = combined;
            }
        }
        if (!foundOut || !foundIn) {
            error_ = "emulator MIDI port pair not found for \"" + nameFilter + "\"";
            close();
            return false;
        }
        if (snd_seq_connect_to(seq_, port_, outClient_, outPort_) < 0) {
            error_ = "cannot subscribe probe -> emulator (" + std::to_string(outClient_) + ":" + std::to_string(outPort_) + ")";
            close();
            return false;
        }
        if (snd_seq_connect_from(seq_, port_, inClient_, inPort_) < 0) {
            error_ = "cannot subscribe emulator -> probe";
            close();
            return false;
        }
        return true;
    }

    void close() {
        if (seq_) { snd_seq_close(seq_); seq_ = nullptr; }
    }

    bool send(const std::vector<uint8_t>& msg) override {
        if (!seq_ || msg.empty()) return false;
        snd_seq_event_t ev;
        snd_seq_ev_clear(&ev);
        snd_seq_ev_set_source(&ev, port_);
        snd_seq_ev_set_dest(&ev, outClient_, outPort_);
        snd_seq_ev_set_direct(&ev);
        snd_seq_ev_set_sysex(&ev, msg.size(), const_cast<uint8_t*>(msg.data()));
        return snd_seq_event_output_direct(seq_, &ev) >= 0;
    }

    bool read(std::vector<uint8_t>& msg, int timeoutMs) override {
        if (!seq_) return false;
        const long long end = nowMs() + (timeoutMs < 0 ? 0 : timeoutMs);
        while (true) {
            snd_seq_event_t* ev = nullptr;
            const int rc = snd_seq_event_input(seq_, &ev);
            if (rc >= 0 && ev) {
                if (ev->type == SND_SEQ_EVENT_SYSEX && ev->data.ext.len > 0 && ev->data.ext.ptr) {
                    const uint8_t* p = static_cast<const uint8_t*>(ev->data.ext.ptr);
                    std::vector<uint8_t> raw(p, p + ev->data.ext.len);
                    if (!raw.empty() && raw.front() == 0xF0 && raw.back() == 0xF7) {
                        msg = raw;
                        return true;
                    }
                }
                continue;
            }
            if (rc != -EAGAIN) return false;
            const long long left = end - nowMs();
            if (left <= 0) return false;
            struct pollfd pfds[8];
            const int np = snd_seq_poll_descriptors(seq_, pfds, 8, POLLIN);
            if (::poll(pfds, static_cast<nfds_t>(np), static_cast<int>(left)) > 0) {
                // loop back to snd_seq_event_input
                continue;
            }
        }
    }

    void drain() override {
        if (!seq_) return;
        snd_seq_drain_output(seq_);
        snd_seq_event_t* ev = nullptr;
        while (snd_seq_event_input(seq_, &ev) >= 0) {}
    }

    std::string portName() const override { return name_; }
    const std::string& error() const { return error_; }

private:
    static long long nowMs() {
        return std::chrono::duration_cast<std::chrono::milliseconds>(
                   std::chrono::steady_clock::now().time_since_epoch()).count();
    }

    snd_seq_t* seq_{nullptr};
    int port_{-1};
    int outClient_{-1};
    int outPort_{-1};
    int inClient_{-1};
    int inPort_{-1};
    std::string name_;
    std::string error_;
};

int main(int argc, char** argv) {
    std::string pkg;
    bool handshakeOnly = false;
    std::string filter = "FM-1 (emu)";
    std::string deviceIdentity = "FM-1_918";
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--handshake-only") handshakeOnly = true;
        else if (a == "--install" && i + 1 < argc) pkg = argv[++i];
        else if (a == "--filter" && i + 1 < argc) filter = argv[++i];
        else if (a == "--device" && i + 1 < argc) deviceIdentity = argv[++i];
    }
    SeqMidiLink link;
    if (!link.open(filter)) {
        std::printf("SKIP no ALSA sequencer port: %s\n", link.error().c_str());
        return 2;
    }
    std::printf("port: %s\n", link.portName().c_str());
    Identity id;
    if (!askIdentity(link, id, 1500)) {
        std::printf("FAIL no identity reply on %s\n", link.portName().c_str());
        return 1;
    }
    std::printf("identity: text=%s model=%s version=%d flash=%06x loader=%d\n",
                id.text.c_str(), id.model.c_str(), id.version, id.flashJedec, (int)id.loader);
    if (handshakeOnly) {
        std::printf("USB HANDSHAKE OK\n");
        return 0;
    }
    if (pkg.empty()) { std::printf("FAIL --install PKG.fwsc required\n"); return 1; }
    PackageMeta meta;
    std::string err;
    if (!loadPackage(pkg, meta, err)) { std::printf("FAIL loadPackage: %s\n", err.c_str()); return 1; }
    InstallCallbacks cb;
    cb.log = [](const std::string& s) { std::printf("  log: %s\n", s.c_str()); };
    cb.progress = [](int pct, const std::string& stage) { std::printf("  progress: %3d%% %s\n", pct, stage.c_str()); };
    const auto res = installOverLink(link, meta, id.text.empty() ? deviceIdentity : id.text, cb);
    std::printf("install exit=%d msg=%s\n", res.exitCode, res.message.c_str());
    if (res.exitCode != 0) return 1;
    std::printf("USB INSTALL OK\n");
    return 0;
}
