#!/usr/bin/env python3
"""Point-and-click Tkinter GUI builder for Spyro the Dragon (New 3DS / PSX2CTR)."""

import subprocess
import sys
import threading
import tkinter as tk
from pathlib import Path
from tkinter import filedialog, messagebox, scrolledtext

ROOT = Path(__file__).resolve().parent.parent


class SpyroBuilderGUI(tk.Tk):
    def __init__(self) -> None:
        super().__init__()
        self.title("Spyro the Dragon — New 3DS Builder (PSX2CTR)")
        self.geometry("720x520")
        self.configure(bg="#141028")
        self.resizable(True, True)

        self.disc_var = tk.StringVar()
        self.sd_var = tk.StringVar()
        self.fetch_runner_var = tk.BooleanVar(value=True)
        self.clean_var = tk.BooleanVar(value=False)
        self._proc = None

        self._build_ui()
        self._auto_detect_disc()

    def _build_ui(self) -> None:
        fg = "#ffe440"
        sub = "#d4d8e8"
        bg = "#141028"
        card = "#1e183c"

        tk.Label(
            self, text="Spyro the Dragon — New 3DS Builder",
            font=("Segoe UI", 15, "bold"), fg=fg, bg=bg,
        ).pack(pady=(12, 2))
        tk.Label(
            self, text="Builds game.p2c + hooks.p2c once from your SCUS-94228 .bin disc (future updates via OTA)",
            font=("Segoe UI", 9), fg=sub, bg=bg,
        ).pack(pady=(0, 10))

        frm = tk.Frame(self, bg=card, padx=12, pady=10, highlightbackground="#a4acbc", highlightthickness=1)
        frm.pack(fill="x", padx=14, pady=4)

        # Disc picker
        tk.Label(frm, text="Spyro Disc (.bin):", fg=fg, bg=card, font=("Segoe UI", 9, "bold")).grid(row=0, column=0, sticky="w")
        tk.Entry(frm, textvariable=self.disc_var, width=56, bg="#0d0a1c", fg="#ffffff", insertbackground="#ffffff").grid(row=0, column=1, padx=6, sticky="ew")
        tk.Button(frm, text="Browse...", command=self._pick_disc, bg="#2c2458", fg="#ffffff").grid(row=0, column=2)

        # SD card picker (optional)
        tk.Label(frm, text="3DS SD Card (optional):", fg=sub, bg=card, font=("Segoe UI", 9)).grid(row=1, column=0, sticky="w", pady=(8, 0))
        tk.Entry(frm, textvariable=self.sd_var, width=56, bg="#0d0a1c", fg="#ffffff", insertbackground="#ffffff").grid(row=1, column=1, padx=6, pady=(8, 0), sticky="ew")
        tk.Button(frm, text="Browse...", command=self._pick_sd, bg="#2c2458", fg="#ffffff").grid(row=1, column=2, pady=(8, 0))

        frm.columnconfigure(1, weight=1)

        opts = tk.Frame(self, bg=bg)
        opts.pack(fill="x", padx=16, pady=(8, 4))
        tk.Checkbutton(
            opts, text="Download latest PSX2CTR Runner (.cia + .3dsx)",
            variable=self.fetch_runner_var, fg=sub, bg=bg, selectcolor=card, activebackground=bg, activeforeground=fg,
        ).pack(side="left")
        tk.Checkbutton(
            opts, text="Clean rebuild",
            variable=self.clean_var, fg=sub, bg=bg, selectcolor=card, activebackground=bg, activeforeground=fg,
        ).pack(side="left", padx=(20, 0))

        self.build_btn = tk.Button(
            self, text="Build Spyro for New 3DS",
            font=("Segoe UI", 11, "bold"), bg="#ffd42c", fg="#141028",
            padx=18, pady=6, command=self._start_build,
        )
        self.build_btn.pack(pady=8)

        self.log_box = scrolledtext.ScrolledText(
            self, bg="#0b0818", fg="#e8ecf8", font=("Consolas", 9), height=16, state="disabled",
        )
        self.log_box.pack(fill="both", expand=True, padx=14, pady=(2, 12))

    def _auto_detect_disc(self) -> None:
        discs = ROOT / "discs"
        if discs.is_dir():
            for p in sorted(discs.glob("*.bin")):
                self.disc_var.set(str(p))
                break

    def _pick_disc(self) -> None:
        p = filedialog.askopenfilename(
            title="Select Spyro the Dragon (SCUS-94228) .bin",
            filetypes=[("PS1 Disc Image", "*.bin *.iso"), ("All files", "*.*")],
        )
        if p:
            self.disc_var.set(p)

    def _pick_sd(self) -> None:
        p = filedialog.askdirectory(title="Select 3DS SD Card Root (optional)")
        if p:
            self.sd_var.set(p)

    def _append_log(self, text: str) -> None:
        self.log_box.configure(state="normal")
        self.log_box.insert("end", text)
        self.log_box.see("end")
        self.log_box.configure(state="disabled")

    def _start_build(self) -> None:
        disc = self.disc_var.get().strip()
        if not disc:
            messagebox.showwarning("Missing Disc", "Please select your Spyro the Dragon (.bin) disc image.")
            return

        cmd = [sys.executable, str(ROOT / "build.py"), "--disc", disc]
        sd = self.sd_var.get().strip()
        if sd:
            cmd += ["--sd", sd]
        if self.fetch_runner_var.get():
            cmd.append("--fetch-runner")
        if self.clean_var.get():
            cmd.append("--clean")

        self.build_btn.configure(state="disabled", text="Building...")
        self._append_log(f"Running: {' '.join(cmd)}\n\n")
        threading.Thread(target=self._run_worker, args=(cmd,), daemon=True).start()

    def _run_worker(self, cmd: list[str]) -> None:
        rc = 1
        try:
            proc = subprocess.Popen(
                cmd, cwd=str(ROOT),
                stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                text=True, bufsize=1,
            )
            self._proc = proc
            assert proc.stdout is not None
            for line in proc.stdout:
                self.after(0, self._append_log, line)
            rc = proc.wait()
        except Exception as e:
            self.after(0, self._append_log, f"\n[ERROR] {e}\n")
        finally:
            self.after(0, self._on_done, rc)

    def _on_done(self, rc: int) -> None:
        self.build_btn.configure(state="normal", text="Build Spyro for New 3DS")
        if rc == 0:
            messagebox.showinfo("Build Complete", "Spyro game.p2c & hooks.p2c built successfully!")
        else:
            messagebox.showerror("Build Failed", f"Build exited with code {rc}. Check the log for details.")


if __name__ == "__main__":
    SpyroBuilderGUI().mainloop()
