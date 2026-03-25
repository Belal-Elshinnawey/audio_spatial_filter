
## Warning!!! This visualizer is built by AI, I have no idea what is in it, 
# I gave claud the dashboard design and the ports to read from, and it built this
# 
import socket
import struct
import wave
import threading
import numpy as np
import matplotlib.pyplot as plt
import matplotlib.animation as animation
import matplotlib.gridspec as gridspec
import matplotlib.widgets as widgets

# ── Config ────────────────────────────────────────────────────────────────────
PI_IP          = "192.168.178.214"
CTRL_PORT      = 5005
CHAN_PORT       = 5006
BEAM_PORT      = 5007
RAW_PORT       = 5008

CHANNELS       = 8
SAMPLES        = 128
BEAM_SIZE      = SAMPLES * 2
POWER_SIZE     = CHANNELS * 4
FRAG_PAYLOAD   = 1024
FRAG_HEADER    = 8
FRAG_SIZE      = FRAG_HEADER + FRAG_PAYLOAD
BURST_PAYLOAD  = SAMPLES * CHANNELS * 2
SAMPLE_RATE    = 43403

RECORD_SECONDS = 20
WAV_FILE       = "beamformed.wav"
RECORD_GAIN    = 10.0
DEFAULT_ANGLE  = 0.0

HP_ALPHA       = 0.995
DB_MIN         = -80
DB_MAX         = 0

# Fixed y-limits (no per-frame set_ylim — this is what makes blit work)
BEAM_YLIM      = 500        # ±500 for beam time plot
CH_YLIM        = 500        # ±500 for channel plots

MIC_ANGLES_DEG = np.array([i * 360.0 / CHANNELS for i in range(CHANNELS)])
MIC_ANGLES_RAD = np.deg2rad(MIC_ANGLES_DEG)
MIC_LABELS     = [f"m{i}\n{int(MIC_ANGLES_DEG[i])}°" for i in range(CHANNELS)]

BAR_WIDTH      = 2 * np.pi / CHANNELS * 0.7
POWER_ALPHA    = 0.85
DB_FLOOR       = -80
# ─────────────────────────────────────────────────────────────────────────────

def fmt_amp(x, _):
    v = int(x)
    return f"{v/1000:.1f}k" if abs(v) >= 1000 else str(v)

def fmt_freq(x, _):
    return f"{x/1000:.1f}k" if x >= 1000 else f"{int(x)}"


class UdpReceiver:
    def __init__(self):
        self.running = True
        self.power   = None
        self.beam    = None
        self.raw_ch  = None
        self.rec_queue = []
        self._pending  = {}
        self._last_id  = -1

        self.chan_sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.chan_sock.bind(("", CHAN_PORT))
        self.chan_sock.settimeout(0.002)

        self.beam_sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.beam_sock.bind(("", BEAM_PORT))
        self.beam_sock.settimeout(0.002)

        self.raw_sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.raw_sock.bind(("", RAW_PORT))
        self.raw_sock.settimeout(0.002)

    def run(self):
        while self.running:
            try:
                while True:
                    r = self.chan_sock.recv(POWER_SIZE + 64)
                    if len(r) >= POWER_SIZE:
                        self.power = np.frombuffer(r[:POWER_SIZE], dtype="<f4").copy()
            except socket.timeout:
                pass

            try:
                while True:
                    r = self.beam_sock.recv(BEAM_SIZE + 64)
                    if len(r) >= BEAM_SIZE:
                        a = np.frombuffer(r[:BEAM_SIZE], dtype="<i2").copy()
                        self.beam = a
                        self.rec_queue.append(a)
            except socket.timeout:
                pass

            try:
                while True:
                    r = self.raw_sock.recv(FRAG_SIZE + 64)
                    if len(r) < FRAG_HEADER:
                        continue
                    bid, fi, ft, _, _ = struct.unpack_from("<IBBBB", r, 0)
                    stale = [k for k in self._pending if k < bid - 4]
                    for k in stale:
                        del self._pending[k]
                    frags = self._pending.setdefault(bid, {})
                    frags[fi] = r[FRAG_HEADER:]
                    if len(frags) == ft and bid != self._last_id:
                        data = b"".join(frags[i] for i in range(ft))
                        if len(data) >= BURST_PAYLOAD:
                            self.raw_ch = np.frombuffer(
                                data[:BURST_PAYLOAD], dtype="<i2"
                            ).reshape(SAMPLES, CHANNELS).copy()
                        self._last_id = bid
                        del self._pending[bid]
            except socket.timeout:
                pass

    def close(self):
        self.running = False
        self.chan_sock.close()
        self.beam_sock.close()
        self.raw_sock.close()


def main():
    t_axis  = np.arange(SAMPLES) / SAMPLE_RATE * 1000
    freqs   = np.fft.rfftfreq(SAMPLES, d=1.0 / SAMPLE_RATE)
    n_freqs = len(freqs)
    hann    = np.hanning(SAMPLES)

    rx = UdpReceiver()
    threading.Thread(target=rx.run, daemon=True).start()

    # ══ Single figure, GridSpec layout ════════════════════════════════════════
    # 12 rows × 2 cols
    # Top-left  [0:2, 0]: beam time     Top-right [0:4, 1]: polar
    # Mid-left  [2:4, 0]: beam freq
    # Bottom    [4:12, :]: 8 channels (full width, 1 row each)
    fig = plt.figure("Beamformer", figsize=(14, 16))
    gs  = gridspec.GridSpec(12, 2, hspace=0.4, wspace=0.3,
                            height_ratios=[1,1,1,1, 0.8,0.8,0.8,0.8,0.8,0.8,0.8,0.8])

    # ── Beam time ─────────────────────────────────────────────────────────────
    ax_bt = fig.add_subplot(gs[0:2, 0])
    ln_bt, = ax_bt.plot(t_axis, np.zeros(SAMPLES), lw=0.8, color="steelblue",
                         animated=True)
    ax_bt.set_ylim(-BEAM_YLIM, BEAM_YLIM)
    ax_bt.set_xlim(t_axis[0], t_axis[-1])
    ax_bt.set_ylabel("amp", fontsize=7)
    ax_bt.set_xlabel("time (ms)", fontsize=7)
    ax_bt.axhline(0, color="gray", lw=0.3, linestyle="--")
    ax_bt.tick_params(labelsize=6)
    ax_bt.yaxis.set_major_formatter(plt.FuncFormatter(fmt_amp))

    # ── Beam freq ─────────────────────────────────────────────────────────────
    ax_bf = fig.add_subplot(gs[2:4, 0])
    ln_bf, = ax_bf.plot(freqs, np.full(n_freqs, DB_MIN), lw=0.8, color="crimson",
                         animated=True)
    ax_bf.set_ylim(DB_MIN, DB_MAX)
    ax_bf.set_xlim(0, SAMPLE_RATE / 2)
    ax_bf.set_ylabel("dB", fontsize=7)
    ax_bf.set_xlabel("freq (Hz)", fontsize=7)
    ax_bf.xaxis.set_major_formatter(plt.FuncFormatter(fmt_freq))
    ax_bf.tick_params(labelsize=6)

    # ── Polar power ───────────────────────────────────────────────────────────
    ax_pol = fig.add_subplot(gs[0:4, 1], polar=True)
    ax_pol.set_theta_zero_location("N")
    ax_pol.set_theta_direction(-1)
    bar_colors = ["mediumseagreen"] * CHANNELS
    bar_colors[0] = "steelblue"
    pbars = ax_pol.bar(MIC_ANGLES_RAD, np.ones(CHANNELS) * 0.1,
                       width=BAR_WIDTH, bottom=0,
                       color=bar_colors, edgecolor="white", linewidth=0.5,
                       alpha=0.85, animated=True)
    ax_pol.set_ylim(0, -DB_FLOOR)
    ax_pol.set_yticks([20, 40, 60, 80])
    ax_pol.set_yticklabels(["−60", "−40", "−20", "0"], fontsize=5)
    ax_pol.set_xticks(MIC_ANGLES_RAD)
    ax_pol.set_xticklabels(MIC_LABELS, fontsize=7)

    # ── 8 channel waveforms ───────────────────────────────────────────────────
    ch_lines = []
    ch_axes  = []
    for ch in range(CHANNELS):
        ax = fig.add_subplot(gs[4 + ch, :])
        ln, = ax.plot(t_axis, np.zeros(SAMPLES), lw=0.5, color=f"C{ch}",
                       animated=True)
        ax.set_ylim(-CH_YLIM, CH_YLIM)
        ax.set_xlim(t_axis[0], t_axis[-1])
        ax.set_ylabel(f"ch{ch}", fontsize=6, rotation=0, labelpad=20)
        ax.axhline(0, color="gray", lw=0.2, linestyle="--")
        ax.tick_params(labelsize=5)
        ax.yaxis.set_major_formatter(plt.FuncFormatter(fmt_amp))
        ax.yaxis.set_major_locator(plt.MaxNLocator(nbins=3, symmetric=True))
        if ch < CHANNELS - 1:
            ax.set_xticklabels([])
        else:
            ax.set_xlabel("time (ms)", fontsize=6)
        ch_lines.append(ln)
        ch_axes.append(ax)

    fig.suptitle(f"Beamformer  —  {SAMPLE_RATE} Hz  —  {DEFAULT_ANGLE:.0f}°",
                 fontsize=11, y=0.99)

    # ── Steer textbox ─────────────────────────────────────────────────────────
    steer_ax  = fig.add_axes([0.42, 0.955, 0.07, 0.018])
    steer_box = widgets.TextBox(steer_ax, "Steer ° ", initial=str(DEFAULT_ANGLE))

    # ── Record button + progress ──────────────────────────────────────────────
    rec_btn_ax = fig.add_axes([0.08, 0.955, 0.06, 0.018])
    rec_btn    = widgets.Button(rec_btn_ax, "Record", color="lightcoral",
                                 hovercolor="red")
    rec_ax = fig.add_axes([0.08, 0.005, 0.84, 0.01])
    rec_bar = rec_ax.barh(0, 0, color="gray", height=1, animated=True)
    rec_ax.set_xlim(0, RECORD_SECONDS)
    rec_ax.set_ylim(-0.5, 0.5)
    rec_ax.axis("off")
    rec_label = rec_ax.text(RECORD_SECONDS / 2, 0, "Press Record",
                            ha="center", va="center", fontsize=6,
                            color="white", fontweight="bold", animated=True)

    # ── Control socket ────────────────────────────────────────────────────────
    ctrl_sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    ctrl_sock.sendto(f"SUBSCRIBE {DEFAULT_ANGLE}".encode(), (PI_IP, CTRL_PORT))
    print(f"Subscribed, steering to {DEFAULT_ANGLE}°")

    def on_steer(text):
        try:
            angle = float(text) % 360
            ctrl_sock.sendto(f"STEER {angle:.1f}".encode(), (PI_IP, CTRL_PORT))
            fig.suptitle(
                f"Beamformer  —  {SAMPLE_RATE} Hz  —  {angle:.0f}°",
                fontsize=11, y=0.99)
        except ValueError:
            pass
    steer_box.on_submit(on_steer)

    # ── Recording state ───────────────────────────────────────────────────────
    rec = {"active": False, "done": False, "n": 0, "wav": None, "armed": False}
    rec_total = SAMPLE_RATE * RECORD_SECONDS

    def on_record(_):
        if not rec["armed"] or rec["active"] or rec["done"]:
            return
        # Flush any stale beam packets accumulated before pressing Record
        rx.rec_queue.clear()
        rec["active"] = True
        rec["n"] = 0
        rec["wav"] = wave.open(WAV_FILE, "wb")
        rec["wav"].setnchannels(1)
        rec["wav"].setsampwidth(2)
        rec["wav"].setframerate(SAMPLE_RATE)
        rec_bar[0].set_color("crimson")
        rec_btn.label.set_text("...")
        rec_btn.color = "lightgray"
        rec_btn.hovercolor = "lightgray"
        print(f"Recording {RECORD_SECONDS}s → '{WAV_FILE}'...")
    rec_btn.on_clicked(on_record)

    # ── State ─────────────────────────────────────────────────────────────────
    dc_beam    = np.float32(0)
    dc_chan    = np.zeros(CHANNELS, dtype=np.float32)
    pwr_smooth = np.full(CHANNELS, float(DB_FLOOR), dtype=np.float64)
    last_pwr   = None
    last_bm    = None
    last_rc    = None

    all_artists = [ln_bt, ln_bf] + list(pbars) + ch_lines + [rec_bar[0], rec_label]

    # ── Init func for blit ────────────────────────────────────────────────────
    def init():
        ln_bt.set_ydata(np.zeros(SAMPLES))
        ln_bf.set_ydata(np.full(n_freqs, DB_MIN))
        for ln in ch_lines:
            ln.set_ydata(np.zeros(SAMPLES))
        for b in pbars:
            b.set_height(0.1)
        return all_artists

    # ── Update (no set_ylim, no socket work) ──────────────────────────────────
    def update(_frame):
        nonlocal dc_beam, dc_chan, pwr_smooth, last_pwr, last_bm, last_rc

        # Arm record button after first frame (ignores spurious clicks during init)
        rec["armed"] = True

        # Power → polar bars
        p = rx.power
        if p is not None and p is not last_pwr:
            last_pwr = p
            db = 20.0 * np.log10(np.maximum(p / 32768.0, 1e-10))
            pwr_smooth = POWER_ALPHA * pwr_smooth + (1 - POWER_ALPHA) * db
            for ch in range(CHANNELS):
                pbars[ch].set_height(max(pwr_smooth[ch] - DB_FLOOR, 0))

        # Beam → time + freq
        b = rx.beam
        if b is not None and b is not last_bm:
            last_bm = b
            bf = b.astype(np.float32)
            for s in range(SAMPLES):
                dc_beam = HP_ALPHA * dc_beam + (1 - HP_ALPHA) * bf[s]
                bf[s]  -= dc_beam
            bf = np.clip(bf, -32768, 32767)

            ln_bt.set_ydata(bf)

            mag    = np.abs(np.fft.rfft(bf * hann))
            mag_db = 20 * np.log10(np.maximum(mag / 32768.0, 1e-10))
            ln_bf.set_ydata(mag_db)

        # Recording
        if rec["active"] and not rec["done"]:
            while rx.rec_queue:
                a = rx.rec_queue.pop(0)
                bf_r = a.astype(np.float32)
                left = rec_total - rec["n"]
                tw   = min(SAMPLES, left)
                g    = np.clip(bf_r[:tw] * RECORD_GAIN, -32768, 32767)
                rec["wav"].writeframes(np.round(g).astype("<i2").tobytes())
                rec["n"] += tw
                if rec["n"] >= rec_total:
                    rec["done"] = True
                    rec["wav"].close()
                    rec_bar[0].set_color("forestgreen")
                    rec_label.set_text(f"Saved '{WAV_FILE}'  ✓")
                    print(f"Recording complete → '{WAV_FILE}'")
                    break
            if rec["active"] and not rec["done"]:
                el = rec["n"] / SAMPLE_RATE
                rec_bar[0].set_width(el)
                rec_label.set_text(f"Rec  {el:.1f} / {RECORD_SECONDS}.0 s")

        # Raw 8-ch → channel lines
        r = rx.raw_ch
        if r is not None and r is not last_rc:
            last_rc = r
            sf = r.astype(np.float32)
            for s in range(SAMPLES):
                dc_chan[:] = HP_ALPHA * dc_chan + (1 - HP_ALPHA) * sf[s]
                sf[s]    -= dc_chan
            sf = np.clip(sf, -32768, 32767)
            for ch in range(CHANNELS):
                ch_lines[ch].set_ydata(sf[:, ch])

        return all_artists

    ani = animation.FuncAnimation(
        fig, update, init_func=init,
        interval=50, blit=True, cache_frame_data=False)

    try:
        plt.show()
    finally:
        rx.close()
        if rec["active"] and not rec["done"]:
            rec["wav"].close()
            print(f"Partial recording saved to '{WAV_FILE}'")
        ctrl_sock.sendto(b"UNSUBSCRIBE", (PI_IP, CTRL_PORT))
        ctrl_sock.close()
        print("Unsubscribed, sockets closed.")


if __name__ == "__main__":
    main()