#!/usr/bin/env python3
"""All-in-one GTK3 GUI for Infineon AURIX TC3x7: TAS server/client, ELF tools, and serial console."""

import glob
import os
import shutil
import signal
import subprocess
import threading

import gi

gi.require_version("Gtk", "3.0")
from gi.repository import GLib, Gtk, Pango  # noqa: E402

TAS_BIN_DIR = "/opt/Tools/TAS/8.5.0/bin"
DEFAULT_SERVER = os.path.join(TAS_BIN_DIR, "tas_server_console")
TRICORE_BIN_DIR = "/home/u2334631/aurix-ws/tricore-toolchain/tricore-gcc-13.4.1-linux/bin"
EXAMPLES_DIR = os.path.expanduser("~/aurix-ws/AURIX_code_examples/code_examples")
PROJECTS_DIR = os.path.expanduser("~/aurix-ws/projects")

CLIENTS = [
    ("mcd_basic_client", os.path.join(TAS_BIN_DIR, "mcd_basic_client")),
    ("tas_basic_client_rw", os.path.join(TAS_BIN_DIR, "tas_basic_client_rw")),
    ("tas_basic_client_chl", os.path.join(TAS_BIN_DIR, "tas_basic_client_chl")),
    ("tas_perfmeter", os.path.join(TAS_BIN_DIR, "tas_perfmeter")),
]

BAUD_RATES = ["115200", "921600", "57600", "38400", "9600"]


def find_tool(name: str):
    candidate = os.path.join(TRICORE_BIN_DIR, name)
    if os.path.isfile(candidate):
        return candidate
    return shutil.which(name)


class TasGuiWindow(Gtk.Window):
    def __init__(self):
        super().__init__(title="Infineon TAS Control — AURIX TC3x7")
        self.set_default_size(940, 640)
        self.set_border_width(10)

        self.server_proc = None
        self.client_proc = None
        self.active_project = None

        vbox = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8)
        self.add(vbox)

        # --- Row 1: TAS Server & Client controls ---
        row_tas = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=8)
        vbox.pack_start(row_tas, False, False, 0)

        self.btn_server_start = Gtk.Button(label="Start Server")
        self.btn_server_start.connect("clicked", self.on_start_server)
        row_tas.pack_start(self.btn_server_start, False, False, 0)

        self.btn_server_stop = Gtk.Button(label="Stop Server")
        self.btn_server_stop.set_sensitive(False)
        self.btn_server_stop.connect("clicked", self.on_stop_server)
        row_tas.pack_start(self.btn_server_stop, False, False, 0)

        self.lbl_server_status = Gtk.Label(label="Server: Stopped")
        row_tas.pack_start(self.lbl_server_status, False, False, 6)

        row_tas.pack_start(
            Gtk.Separator(orientation=Gtk.Orientation.VERTICAL), False, False, 4
        )

        self.client_combo = Gtk.ComboBoxText()
        for name, _ in CLIENTS:
            self.client_combo.append_text(name)
        self.client_combo.set_active(0)
        row_tas.pack_start(self.client_combo, False, False, 0)

        self.btn_client_connect = Gtk.Button(label="Connect Client")
        self.btn_client_connect.connect("clicked", self.on_connect_client)
        row_tas.pack_start(self.btn_client_connect, False, False, 0)

        self.btn_client_disconnect = Gtk.Button(label="Disconnect")
        self.btn_client_disconnect.set_sensitive(False)
        self.btn_client_disconnect.connect("clicked", self.on_disconnect_client)
        row_tas.pack_start(self.btn_client_disconnect, False, False, 0)

        self.lbl_client_status = Gtk.Label(label="Client: Disconnected")
        row_tas.pack_start(self.lbl_client_status, False, False, 6)

        btn_clear = Gtk.Button(label="Clear Log")
        btn_clear.connect("clicked", self.on_clear_log)
        row_tas.pack_end(btn_clear, False, False, 0)

        # --- Row 2: Project (Import Example / VS Code / Build) ---
        frame_proj = Gtk.Frame(label=" Project (Import / Edit / Build) ")
        vbox.pack_start(frame_proj, False, False, 0)
        row_proj = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=8)
        row_proj.set_border_width(6)
        frame_proj.add(row_proj)

        btn_import = Gtk.Button(label="Import Example")
        btn_import.connect("clicked", self.on_import_example)
        row_proj.pack_start(btn_import, False, False, 0)

        self.lbl_project = Gtk.Label(label="Project: (none)")
        self.lbl_project.set_ellipsize(Pango.EllipsizeMode.START)
        row_proj.pack_start(self.lbl_project, True, True, 4)

        btn_vscode = Gtk.Button(label="Open in VS Code")
        btn_vscode.connect("clicked", self.on_open_vscode)
        row_proj.pack_start(btn_vscode, False, False, 0)

        btn_build = Gtk.Button(label="Build")
        btn_build.connect("clicked", self.on_build_project)
        row_proj.pack_start(btn_build, False, False, 0)

        # --- Row 3: Firmware (.elf) Tools ---
        frame_fw = Gtk.Frame(label=" Firmware / ELF Tools ")
        vbox.pack_start(frame_fw, False, False, 0)
        row_fw = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=8)
        row_fw.set_border_width(6)
        frame_fw.add(row_fw)

        row_fw.pack_start(Gtk.Label(label="ELF:"), False, False, 0)
        self.elf_chooser = Gtk.FileChooserButton(
            title="Select ELF Firmware", action=Gtk.FileChooserAction.OPEN
        )
        flt = Gtk.FileFilter()
        flt.set_name("ELF files (*.elf)")
        flt.add_pattern("*.elf")
        self.elf_chooser.add_filter(flt)
        flt_all = Gtk.FileFilter()
        flt_all.set_name("All files")
        flt_all.add_pattern("*")
        self.elf_chooser.add_filter(flt_all)
        row_fw.pack_start(self.elf_chooser, True, True, 0)

        btn_info = Gtk.Button(label="ELF Info")
        btn_info.connect("clicked", self.on_elf_info)
        row_fw.pack_start(btn_info, False, False, 0)

        btn_hex = Gtk.Button(label="ELF → HEX")
        btn_hex.connect("clicked", lambda _b: self.on_objcopy("ihex", ".hex"))
        row_fw.pack_start(btn_hex, False, False, 0)

        btn_bin = Gtk.Button(label="ELF → BIN")
        btn_bin.connect("clicked", lambda _b: self.on_objcopy("binary", ".bin"))
        row_fw.pack_start(btn_bin, False, False, 0)

        btn_usb = Gtk.Button(label="Check Board USB")
        btn_usb.connect("clicked", self.on_check_usb)
        row_fw.pack_start(btn_usb, False, False, 0)

        btn_probe = Gtk.Button(label="Probe Board (DAS)")
        btn_probe.connect("clicked", self.on_probe_board)
        row_fw.pack_start(btn_probe, False, False, 0)

        btn_flash = Gtk.Button(label="Flash Board")
        btn_flash.connect("clicked", lambda _b: self.on_flash_board(dry_run=False))
        row_fw.pack_start(btn_flash, False, False, 0)

        # --- Row 3: Serial / ASC BSL ---
        frame_ser = Gtk.Frame(label=" Serial / UART (ASC BSL) ")
        vbox.pack_start(frame_ser, False, False, 0)
        row_ser = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=8)
        row_ser.set_border_width(6)
        frame_ser.add(row_ser)

        row_ser.pack_start(Gtk.Label(label="Port:"), False, False, 0)
        self.port_combo = Gtk.ComboBoxText()
        row_ser.pack_start(self.port_combo, False, False, 0)

        btn_refresh_ports = Gtk.Button(label="Refresh")
        btn_refresh_ports.connect("clicked", self.on_refresh_ports)
        row_ser.pack_start(btn_refresh_ports, False, False, 0)

        row_ser.pack_start(Gtk.Label(label="Baud:"), False, False, 0)
        self.baud_combo = Gtk.ComboBoxText()
        for b in BAUD_RATES:
            self.baud_combo.append_text(b)
        self.baud_combo.set_active(0)
        row_ser.pack_start(self.baud_combo, False, False, 0)

        btn_open_ser = Gtk.Button(label="Open Serial Console")
        btn_open_ser.connect("clicked", self.on_open_serial)
        row_ser.pack_start(btn_open_ser, False, False, 0)

        # --- Log view ---
        scroller = Gtk.ScrolledWindow()
        scroller.set_policy(Gtk.PolicyType.AUTOMATIC, Gtk.PolicyType.AUTOMATIC)
        scroller.set_shadow_type(Gtk.ShadowType.IN)
        vbox.pack_start(scroller, True, True, 0)

        self.log_view = Gtk.TextView()
        self.log_view.set_editable(False)
        self.log_view.set_cursor_visible(False)
        self.log_view.set_wrap_mode(Gtk.WrapMode.WORD_CHAR)
        self.log_view.modify_font(Pango.FontDescription("Monospace 10"))
        self.log_buffer = self.log_view.get_buffer()
        scroller.add(self.log_view)

        # --- Interactive command bar for client stdin ---
        cmd_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=6)
        vbox.pack_start(cmd_box, False, False, 0)

        cmd_box.pack_start(Gtk.Label(label="Client input:"), False, False, 0)
        self.entry_cmd = Gtk.Entry()
        self.entry_cmd.set_placeholder_text("Type a command to send to the connected client...")
        self.entry_cmd.connect("activate", self.on_send_cmd)
        cmd_box.pack_start(self.entry_cmd, True, True, 0)

        self.btn_send = Gtk.Button(label="Send")
        self.btn_send.connect("clicked", self.on_send_cmd)
        cmd_box.pack_start(self.btn_send, False, False, 0)

        self.connect("destroy", self.on_destroy)
        self.on_refresh_ports(None)
        self.append_log("INFO", f"TAS bin directory: {TAS_BIN_DIR}")
        self.append_log("INFO", f"TriCore GCC bin directory: {TRICORE_BIN_DIR}")

    def append_log(self, tag: str, message: str):
        def _insert():
            end_iter = self.log_buffer.get_end_iter()
            line = f"[{tag}] {message}"
            if not line.endswith("\n"):
                line += "\n"
            self.log_buffer.insert(end_iter, line)
            mark = self.log_buffer.create_mark(None, self.log_buffer.get_end_iter(), False)
            self.log_view.scroll_to_mark(mark, 0.0, True, 0.0, 1.0)
            return False

        GLib.idle_add(_insert)

    def _run_cmd_async(self, tag: str, cmd: list):
        def _worker():
            try:
                proc = subprocess.run(
                    cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True
                )
                for line in proc.stdout.splitlines():
                    self.append_log(tag, line)
                if proc.returncode != 0:
                    self.append_log(tag, f"Command exited with code {proc.returncode}")
            except Exception as exc:
                self.append_log("ERROR", f"Failed to run {cmd[0]}: {exc}")

        threading.Thread(target=_worker, daemon=True).start()

    def _stream_output(self, proc, tag, on_exit):
        try:
            for line in iter(proc.stdout.readline, ""):
                if not line:
                    break
                self.append_log(tag, line.rstrip("\n"))
        except Exception as exc:
            self.append_log(tag, f"Stream error: {exc}")
        finally:
            rc = proc.wait()
            GLib.idle_add(on_exit, rc)

    # --- TAS Server & Client handlers ---
    def on_start_server(self, _button):
        if self.server_proc and self.server_proc.poll() is None:
            return
        if not os.path.isfile(DEFAULT_SERVER):
            self.append_log("ERROR", f"Server binary not found: {DEFAULT_SERVER}")
            return
        try:
            self.server_proc = subprocess.Popen(
                [DEFAULT_SERVER],
                stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT,
                text=True,
                bufsize=1,
                preexec_fn=os.setsid,
            )
        except Exception as exc:
            self.append_log("ERROR", f"Failed to start server: {exc}")
            return

        self.lbl_server_status.set_text("Server: Running")
        self.btn_server_start.set_sensitive(False)
        self.btn_server_stop.set_sensitive(True)
        self.append_log("INFO", f"Started {DEFAULT_SERVER} (PID {self.server_proc.pid})")

        threading.Thread(
            target=self._stream_output,
            args=(self.server_proc, "SERVER", self._on_server_exit),
            daemon=True,
        ).start()

    def _on_server_exit(self, rc):
        self.server_proc = None
        self.lbl_server_status.set_text("Server: Stopped")
        self.btn_server_start.set_sensitive(True)
        self.btn_server_stop.set_sensitive(False)
        self.append_log("INFO", f"TAS server exited (code {rc})")
        return False

    def on_stop_server(self, _button):
        self._terminate_proc(self.server_proc, "SERVER")

    def on_connect_client(self, _button):
        if self.client_proc and self.client_proc.poll() is None:
            return
        idx = self.client_combo.get_active()
        name, path = CLIENTS[idx]
        if not os.path.isfile(path):
            self.append_log("ERROR", f"Client binary not found: {path}")
            return
        try:
            self.client_proc = subprocess.Popen(
                [path],
                stdin=subprocess.PIPE,
                stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT,
                text=True,
                bufsize=1,
                preexec_fn=os.setsid,
            )
        except Exception as exc:
            self.append_log("ERROR", f"Failed to start client: {exc}")
            return

        self.lbl_client_status.set_text(f"Client: {name}")
        self.btn_client_connect.set_sensitive(False)
        self.btn_client_disconnect.set_sensitive(True)
        self.append_log("INFO", f"Connected client {name} (PID {self.client_proc.pid})")

        threading.Thread(
            target=self._stream_output,
            args=(self.client_proc, "CLIENT", self._on_client_exit),
            daemon=True,
        ).start()

    def _on_client_exit(self, rc):
        self.client_proc = None
        self.lbl_client_status.set_text("Client: Disconnected")
        self.btn_client_connect.set_sensitive(True)
        self.btn_client_disconnect.set_sensitive(False)
        self.append_log("INFO", f"Client exited (code {rc})")
        return False

    def on_disconnect_client(self, _button):
        self._terminate_proc(self.client_proc, "CLIENT")

    def on_send_cmd(self, _widget):
        if not self.client_proc or self.client_proc.poll() is not None:
            self.append_log("WARN", "No client connected.")
            return
        text = self.entry_cmd.get_text()
        self.entry_cmd.set_text("")
        try:
            self.client_proc.stdin.write(text + "\n")
            self.client_proc.stdin.flush()
            self.append_log("INPUT", text)
        except Exception as exc:
            self.append_log("ERROR", f"Failed to send input: {exc}")

    # --- Project (Import / VS Code / Build) handlers ---
    def on_import_example(self, _button):
        dialog = Gtk.FileChooserDialog(
            title="Select Example Folder to Import",
            parent=self,
            action=Gtk.FileChooserAction.SELECT_FOLDER,
        )
        dialog.add_buttons(
            Gtk.STOCK_CANCEL, Gtk.ResponseType.CANCEL,
            "Import", Gtk.ResponseType.OK,
        )
        if os.path.isdir(EXAMPLES_DIR):
            dialog.set_current_folder(EXAMPLES_DIR)
        response = dialog.run()
        src = dialog.get_filename()
        dialog.destroy()

        if response != Gtk.ResponseType.OK or not src:
            return

        name = os.path.basename(src.rstrip(os.sep))
        os.makedirs(PROJECTS_DIR, exist_ok=True)
        dest = os.path.join(PROJECTS_DIR, name)
        if os.path.exists(dest):
            self.active_project = dest
            self.lbl_project.set_text(f"Project: {name}")
            self.append_log("INFO", f"Project already exists, selected: {dest}")
            return

        def _copy():
            try:
                shutil.copytree(src, dest)
                self.active_project = dest
                GLib.idle_add(self.lbl_project.set_text, f"Project: {name}")
                self.append_log("INFO", f"Imported example to {dest}")
            except Exception as exc:
                self.append_log("ERROR", f"Failed to import example: {exc}")

        threading.Thread(target=_copy, daemon=True).start()

    def on_open_vscode(self, _button):
        if not self.active_project or not os.path.isdir(self.active_project):
            self.append_log("WARN", "Import or select a project first.")
            return
        code = shutil.which("code")
        if not code:
            self.append_log("ERROR", "VS Code ('code') not found in PATH.")
            return
        try:
            subprocess.Popen([code, self.active_project])
            self.append_log("INFO", f"Opened in VS Code: {self.active_project}")
        except Exception as exc:
            self.append_log("ERROR", f"Failed to open VS Code: {exc}")

    def on_build_project(self, _button):
        if not self.active_project or not os.path.isdir(self.active_project):
            self.append_log("WARN", "Import or select a project first.")
            return
        env_prefix = f'export PATH="{TRICORE_BIN_DIR}:$PATH" && cd "{self.active_project}" && '
        if os.path.isfile(os.path.join(self.active_project, "Makefile")):
            self.append_log("INFO", f"Building with make in {self.active_project}...")
            self._run_cmd_async("BUILD", ["bash", "-c", env_prefix + "make -j$(nproc)"])
        elif os.path.isfile(os.path.join(self.active_project, "CMakeLists.txt")):
            self.append_log("INFO", f"Building with CMake in {self.active_project}...")
            self._run_cmd_async(
                "BUILD",
                ["bash", "-c", env_prefix + "cmake -B build && cmake --build build -j$(nproc)"],
            )
        else:
            self.append_log(
                "WARN",
                "No Makefile or CMakeLists.txt found in project. Add one to build with tricore-elf-gcc.",
            )

    # --- Firmware / ELF tool handlers ---
    def _get_selected_elf(self):
        path = self.elf_chooser.get_filename()
        if not path or not os.path.isfile(path):
            self.append_log("WARN", "Select a valid .elf file first.")
            return None
        return path

    def on_elf_info(self, _button):
        elf = self._get_selected_elf()
        if not elf:
            return
        size_tool = find_tool("tricore-elf-size")
        if not size_tool:
            self.append_log("ERROR", "tricore-elf-size not found.")
            return
        self.append_log("INFO", f"Inspecting {elf}")
        self._run_cmd_async("ELF", [size_tool, elf])

    def on_objcopy(self, fmt: str, ext: str):
        elf = self._get_selected_elf()
        if not elf:
            return
        objcopy = find_tool("tricore-elf-objcopy")
        if not objcopy:
            self.append_log("ERROR", "tricore-elf-objcopy not found.")
            return
        out_path = os.path.splitext(elf)[0] + ext
        self.append_log("INFO", f"Converting {elf} -> {out_path} ({fmt})")
        self._run_cmd_async("OBJCOPY", [objcopy, "-O", fmt, elf, out_path])

    def on_check_usb(self, _button):
        self.append_log("INFO", "Checking connected Infineon/FTDI USB devices...")
        self._run_cmd_async(
            "USB",
            ["bash", "-c", "lsusb | grep -iE 'infineon|058b|ftdi|0403' || echo 'No TriBoard/FTDI device found'"],
        )

    def on_probe_board(self, _button):
        probe = os.path.expanduser("~/aurix-ws/das_probe")
        if not os.path.isfile(probe):
            self.append_log("ERROR", f"das_probe not found: {probe}")
            return
        self.append_log("INFO", "Probing connected TriBoard via DAS/TAS API...")
        self._run_cmd_async("DAS", [probe])

    def on_flash_board(self, dry_run: bool = True):
        flasher = os.path.expanduser("~/aurix-ws/das_flash")
        if not os.path.isfile(flasher):
            self.append_log("ERROR", f"das_flash not found: {flasher}")
            return
        path = self._get_selected_elf()
        if not path:
            return
        # If user selected .elf, look for matching .hex (or generate it first)
        if path.lower().endswith(".hex"):
            hex_path = path
        else:
            hex_path = os.path.splitext(path)[0] + ".hex"
            if not os.path.isfile(hex_path):
                objcopy = find_tool("tricore-elf-objcopy")
                if not objcopy:
                    self.append_log("ERROR", "tricore-elf-objcopy not found to create .hex.")
                    return
                rc = subprocess.call([objcopy, "-O", "ihex", path, hex_path])
                if rc != 0:
                    self.append_log("ERROR", f"Failed to generate {hex_path}")
                    return

        if not dry_run:
            dlg = Gtk.MessageDialog(
                transient_for=self,
                flags=0,
                message_type=Gtk.MessageType.WARNING,
                buttons=Gtk.ButtonsType.YES_NO,
                text="Flash PFlash on connected TC397XE?",
            )
            dlg.format_secondary_text(
                f"This will erase & program PFlash sectors from:\n{hex_path}\n(UCB/BMHD ranges are skipped for safety.)"
            )
            resp = dlg.run()
            dlg.destroy()
            if resp != Gtk.ResponseType.YES:
                self.append_log("INFO", "Flash canceled by user.")
                return

        args = [flasher, "--dry-run" if dry_run else "--flash", hex_path]
        self.append_log("INFO", f"Running {' '.join(args)}")
        self._run_cmd_async("FLASH", args)

    # --- Serial handlers ---
    def on_refresh_ports(self, _button):
        self.port_combo.remove_all()
        ports = sorted(glob.glob("/dev/ttyUSB*") + glob.glob("/dev/ttyACM*"))
        for p in ports:
            self.port_combo.append_text(p)
        if ports:
            self.port_combo.set_active(0)
        else:
            self.port_combo.append_text("(none)")
            self.port_combo.set_active(0)

    def on_open_serial(self, _button):
        port = self.port_combo.get_active_text()
        baud = self.baud_combo.get_active_text()
        if not port or port == "(none)":
            self.append_log("WARN", "No serial port detected.")
            return
        picocom = shutil.which("picocom")
        term = shutil.which("x-terminal-emulator") or shutil.which("gnome-terminal")
        if not picocom:
            self.append_log("ERROR", "picocom is not installed (sudo apt install picocom).")
            return
        if not term:
            self.append_log("INFO", f"Run in terminal: picocom -b {baud} {port}")
            return
        try:
            subprocess.Popen([term, "-e", f"picocom -b {baud} {port}"])
            self.append_log("INFO", f"Opened serial console: {port} @ {baud}")
        except Exception as exc:
            self.append_log("ERROR", f"Failed to open serial terminal: {exc}")

    def on_clear_log(self, _button):
        self.log_buffer.set_text("")

    @staticmethod
    def _terminate_proc(proc, _tag):
        if proc and proc.poll() is None:
            try:
                os.killpg(os.getpgid(proc.pid), signal.SIGTERM)
            except ProcessLookupError:
                pass

    def on_destroy(self, _widget):
        self._terminate_proc(self.client_proc, "CLIENT")
        self._terminate_proc(self.server_proc, "SERVER")
        Gtk.main_quit()


if __name__ == "__main__":
    win = TasGuiWindow()
    win.show_all()
    Gtk.main()
