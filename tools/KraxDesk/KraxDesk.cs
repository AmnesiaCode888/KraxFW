using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Globalization;
using System.IO;
using System.Runtime.InteropServices;
using System.Windows.Forms;

[assembly: System.Reflection.AssemblyTitle("Krax Desk")]
[assembly: System.Reflection.AssemblyProduct("Krax Desk")]
[assembly: System.Reflection.AssemblyVersion("0.2.0.0")]
[assembly: System.Reflection.AssemblyFileVersion("0.2.0.0")]

namespace Krax {
    static class Windows {
        [DllImport("user32.dll")] internal static extern bool RegisterHotKey(IntPtr hwnd, int id, uint mods, uint key);
        [DllImport("user32.dll")] internal static extern bool UnregisterHotKey(IntPtr hwnd, int id);
        [DllImport("user32.dll")] static extern IntPtr GetForegroundWindow();
        [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr window, IntPtr unused);
        [DllImport("user32.dll")] static extern IntPtr GetKeyboardLayout(uint thread);
        [DllImport("kernel32.dll")] internal static extern bool GetSystemTimes(out long idle, out long kernel, out long user);

        [StructLayout(LayoutKind.Sequential)]
        internal struct Memory {
            public uint size, load;
            public ulong total, free, page, pageFree, address, addressFree, extended;
        }
        [DllImport("kernel32.dll")] internal static extern bool GlobalMemoryStatusEx(ref Memory info);

        internal static string LayoutLabel(IntPtr layout) {
            int id = (int)(layout.ToInt64() & 65535);
            if (id == 0) return "—";
            try { return CultureInfo.GetCultureInfo(id).Name.ToUpperInvariant(); }
            catch (CultureNotFoundException) { return id.ToString("X4"); }
        }
        internal static string ForegroundLayout() {
            var window = GetForegroundWindow();
            if (window == IntPtr.Zero) return "—";
            uint id = GetWindowThreadProcessId(window, IntPtr.Zero);
            return id == 0 ? "—" : LayoutLabel(GetKeyboardLayout(id));
        }
    }

    sealed class Meter {
        internal readonly int[] Cpu = new int[60], Ram = new int[60];
        long lastIdle, lastTotal;
        internal void Sample() {
            long idle, kernel, user;
            if (Windows.GetSystemTimes(out idle, out kernel, out user)) {
                long total = kernel + user;
                if (lastTotal != 0 && total > lastTotal)
                    Push(Cpu, (int)Math.Round(100.0 * (1 - (idle - lastIdle) / (double)(total - lastTotal))));
                lastTotal = total;
                lastIdle = idle;
            }
            var mem = new Windows.Memory { size = (uint)Marshal.SizeOf(typeof(Windows.Memory)) };
            if (Windows.GlobalMemoryStatusEx(ref mem)) Push(Ram, (int)mem.load);
        }
        static void Push(int[] values, int n) {
            Array.Copy(values, 1, values, 0, values.Length - 1);
            values[values.Length - 1] = Math.Max(0, Math.Min(100, n));
        }
    }

    sealed class Desk : Form {
        // Unified KraxFW Cobalt OLED palette (#05070A / #10141B / #304DFF / #60A5FA)
        static readonly Color Ink = Color.FromArgb(5, 7, 10),
            PanelColor = Color.FromArgb(16, 20, 27),
            SurfaceHi = Color.FromArgb(26, 34, 47),
            Cobalt = Color.FromArgb(48, 77, 255),
            AccentBright = Color.FromArgb(96, 165, 250),
            Mint = Color.FromArgb(34, 197, 94),
            TextInk = Color.FromArgb(244, 247, 251),
            Soft = Color.FromArgb(153, 167, 186);

        static readonly int[] RemoteKeys = {1, 2, 3, 4, 6, 7};
        static readonly string[] Labels = {"Live", "Rain", "100x", "Pad", "Tasks", "Meter", "BT"};
        readonly HashSet<int> registered = new HashSet<int>();
        readonly Meter meter = new Meter();
        readonly Stopwatch clock = Stopwatch.StartNew();
        readonly Timer timer = new Timer { Interval = 65 };
        readonly TextBox pad = new TextBox {
            Multiline = true, AcceptsReturn = true, AcceptsTab = true,
            BackColor = PanelColor, ForeColor = TextInk, BorderStyle = BorderStyle.None,
            ScrollBars = ScrollBars.Vertical, Font = new Font("Consolas", 14), Visible = false
        };
        readonly Button[] buttons = new Button[7];
        readonly Button copy = new Button { Text = "Копировать", Visible = false };
        readonly CheckBox english = new CheckBox { Text = "English US в Pad", Checked = true, Visible = false };
        readonly CheckBox top = new CheckBox { Text = "Поверх окон" };
        readonly Label layout = new Label { ForeColor = AccentBright, TextAlign = ContentAlignment.MiddleRight };
        readonly Font small = new Font("Consolas", 10),
            medium = new Font("Consolas", 14, FontStyle.Bold),
            big = new Font("Consolas", 34, FontStyle.Bold);
        InputLanguage before, us;
        int view = 1;
        long lastSample = -1000;
        string notice = "";
        readonly bool preview;

        internal Desk(bool previewOnly = false) {
            preview = previewOnly;
            Text = "Krax Desk";
            BackColor = Ink;
            ForeColor = TextInk;
            Font = new Font("Segoe UI", 10);
            MinimumSize = new Size(800, 520);
            ClientSize = new Size(960, 580);
            StartPosition = FormStartPosition.CenterScreen;
            DoubleBuffered = true;
            KeyPreview = true;
            foreach (InputLanguage lang in InputLanguage.InstalledInputLanguages)
                if (lang.Handle.ToInt64() == 0x04090409) us = lang;

            for (int i = 0; i < buttons.Length; i++) {
                int n = i + 1;
                var b = new Button { Text = n + "  " + Labels[i] };
                Style(b);
                b.Click += (s, e) => SelectTool(n);
                buttons[i] = b;
                Controls.Add(b);
            }
            Style(copy);
            copy.Click += (s, e) => {
                if (pad.TextLength == 0) return;
                try { Clipboard.SetText(pad.Text); notice = "Текст скопирован"; }
                catch (ExternalException) { notice = "Буфер обмена занят"; }
                pad.Focus();
                Invalidate();
            };
            top.CheckedChanged += (s, e) => TopMost = top.Checked;
            english.CheckedChanged += (s, e) => {
                if (english.Checked) ChooseEnglish(); else RestoreLanguage();
                pad.Focus();
            };
            Controls.AddRange(new Control[] { layout, top, pad, copy, english });
            Resize += (s, e) => Arrange();
            Activated += (s, e) => { if (view == 4) { ChooseEnglish(); pad.Focus(); } };
            Deactivate += (s, e) => RestoreLanguage();
            InputLanguageChanged += (s, e) => Invalidate();
            KeyDown += (s, e) => {
                if (e.KeyCode == Keys.Escape && view != 1) {
                    e.SuppressKeyPress = true;
                    SelectTool(1);
                }
            };
            timer.Tick += (s, e) => RefreshStatus();
            Arrange();
            SelectTool(1);
            RefreshStatus();
        }

        static void Style(Button b) {
            b.FlatStyle = FlatStyle.Flat;
            b.FlatAppearance.BorderColor = SurfaceHi;
            b.FlatAppearance.MouseOverBackColor = SurfaceHi;
            b.BackColor = PanelColor;
            b.ForeColor = TextInk;
            b.Cursor = Cursors.Hand;
        }
        void Arrange() {
            int w = ClientSize.Width, h = ClientSize.Height;
            layout.SetBounds(w - 210, 15, 185, 31);
            top.SetBounds(w - 367, 15, 145, 31);
            for (int i = 0; i < 7; i++) {
                int step = (w - 44) / 7;
                buttons[i].SetBounds(24 + step * i, 61, step - 5, 43);
            }
            pad.SetBounds(38, 180, w - 76, h - 263);
            copy.SetBounds(w - 161, 122, 136, 35);
            english.SetBounds(w - 345, 122, 176, 35);
            Invalidate();
        }

        protected override bool ShowWithoutActivation { get { return preview; } }
        protected override void OnShown(EventArgs args) {
            base.OnShown(args);
            if (preview) return;
            foreach (int n in RemoteKeys) {
                const uint ctrlAltShiftNoRepeat = 0x4007;
                if (Windows.RegisterHotKey(Handle, n, ctrlAltShiftNoRepeat, (uint)(0x30 + n))) registered.Add(n);
            }
            timer.Start();
            Invalidate();
        }
        protected override void OnFormClosed(FormClosedEventArgs args) {
            timer.Stop();
            RestoreLanguage();
            foreach (int n in registered) Windows.UnregisterHotKey(Handle, n);
            base.OnFormClosed(args);
        }
        protected override void Dispose(bool disposing) {
            if (disposing) { timer.Dispose(); small.Dispose(); medium.Dispose(); big.Dispose(); }
            base.Dispose(disposing);
        }
        protected override void WndProc(ref Message msg) {
            if (msg.Msg == 0x0312 && registered.Contains(msg.WParam.ToInt32())) {
                SelectTool(msg.WParam.ToInt32());
                return;
            }
            base.WndProc(ref msg);
        }

        void ChooseEnglish() {
            if (preview || !english.Checked || view != 4 || Form.ActiveForm != this || us == null) return;
            if (InputLanguage.CurrentInputLanguage.Handle == us.Handle) return;
            if (before == null) before = InputLanguage.CurrentInputLanguage;
            try { InputLanguage.CurrentInputLanguage = us; }
            catch (ArgumentException) { notice = "Проверьте раскладку Windows"; }
        }
        void RestoreLanguage() {
            if (before == null) return;
            try {
                if (InputLanguage.CurrentInputLanguage.Handle == us.Handle)
                    InputLanguage.CurrentInputLanguage = before;
            } catch (ArgumentException) { notice = "Предыдущая раскладка недоступна"; }
            before = null;
        }
        void RefreshStatus() {
            string label = "Ввод   " + Windows.ForegroundLayout();
            if (layout.Text != label) layout.Text = label;
            long now = Environment.TickCount & 0x7fffffff;
            if (now < lastSample || now - lastSample >= 1000) {
                lastSample = now;
                meter.Sample();
                Invalidate();
            } else if (view == 2 || (view == 3 && clock.ElapsedMilliseconds < 8500)) {
                Invalidate(new Rectangle(24, 118, ClientSize.Width - 48, ClientSize.Height - 178));
            }
        }
        internal void SelectTool(int n) {
            if (n < 1 || n > 7) return;
            notice = "";
            if (n >= 5) {
                if (preview) return;
                try {
                    if (n == 7) Process.Start(new ProcessStartInfo("ms-settings:bluetooth") { UseShellExecute = true });
                    else {
                        string file = n == 5 ? "Taskmgr.exe" : "resmon.exe";
                        Process.Start(new ProcessStartInfo(Path.Combine(Environment.SystemDirectory, file)) {
                            UseShellExecute = false
                        });
                    }
                } catch (System.ComponentModel.Win32Exception) { notice = "Инструмент недоступен"; }
                Invalidate();
                return;
            }
            if (n != 4) RestoreLanguage();
            view = n;
            clock.Restart();
            pad.Visible = copy.Visible = english.Visible = n == 4;
            for (int i = 0; i < 7; i++) {
                buttons[i].BackColor = n == i + 1 ? Cobalt : PanelColor;
                buttons[i].ForeColor = TextInk;
                buttons[i].FlatAppearance.BorderColor = n == i + 1 ? AccentBright : SurfaceHi;
            }
            if (Visible && !preview) {
                if (WindowState == FormWindowState.Minimized) WindowState = FormWindowState.Normal;
                Activate();
                if (n == 4) { ChooseEnglish(); pad.Focus(); }
            }
            Invalidate();
        }

        static void DrawKraxMark(Graphics g, int cx, int cy, int s, Color color) {
            using (var brush = new SolidBrush(color)) {
                g.FillRectangle(brush, cx - 6 * s, cy - 2 * s, 12 * s, 4 * s);
                int[] sides = { -1, 1 };
                foreach (int side in sides) {
                    Action<int, int, int, int> block = (dx, dy, w, h) => {
                        int x = cx + (side < 0 ? -dx - w : dx) * s;
                        g.FillRectangle(brush, x, cy + dy * s, w * s, h * s);
                    };
                    block(6, -6, 2, 3);
                    block(6,  3, 2, 3);
                    block(5, -5, 1, 10);
                    block(4, -4, 1, 8);
                    block(6, -3, 1, 2);
                    block(6,  1, 1, 2);
                }
            }
        }
        void Print(Graphics g, string value, Font font, Color color, int x, int y) {
            using (var brush = new SolidBrush(color)) g.DrawString(value, font, brush, x, y);
        }
        void Graph(Graphics g, Rectangle bounds, string label, int[] data, Color color) {
            using (var brush = new SolidBrush(PanelColor)) g.FillRectangle(brush, bounds);
            Print(g, label, medium, Soft, bounds.X + 16, bounds.Y + 15);
            Print(g, data[59] + "%", big, color, bounds.X + 14, bounds.Y + 45);
            var points = new PointF[60];
            for (int i = 0; i < 60; i++)
                points[i] = new PointF(bounds.X + 18 + i * (bounds.Width - 36) / 59f,
                    bounds.Bottom - 24 - data[i] * (bounds.Height - 150) / 100f);
            using (var pen = new Pen(SurfaceHi)) {
                for (int i = 0; i < 5; i++) {
                    int y = bounds.Bottom - 24 - i * (bounds.Height - 150) / 4;
                    g.DrawLine(pen, bounds.X + 18, y, bounds.Right - 18, y);
                }
            }
            g.SmoothingMode = SmoothingMode.AntiAlias;
            var poly = new PointF[62];
            Array.Copy(points, poly, 60);
            poly[60] = new PointF(points[59].X, bounds.Bottom - 24);
            poly[61] = new PointF(points[0].X, bounds.Bottom - 24);
            using (var fill = new SolidBrush(Color.FromArgb(34, color))) g.FillPolygon(fill, poly);
            using (var pen = new Pen(color, 2.2f)) g.DrawLines(pen, points);
        }

        protected override void OnPaint(PaintEventArgs e) {
            base.OnPaint(e);
            var g = e.Graphics;
            int w = ClientSize.Width, h = ClientSize.Height;
            DrawKraxMark(g, 38, 29, 2, AccentBright);
            Print(g, "KRAX   /   DESK", medium, TextInk, 62, 18);
            var box = new Rectangle(24, 122, w - 48, h - 183);
            int frame = (int)(clock.ElapsedMilliseconds / 65);
            if (view == 1) {
                Graph(g, new Rectangle(24, 122, w / 2 - 31, box.Height), "CPU    /    60 s", meter.Cpu, Cobalt);
                Graph(g, new Rectangle(w / 2 + 7, 122, w / 2 - 31, box.Height), "RAM    /    60 s", meter.Ram, AccentBright);
            } else if (view == 2) {
                g.SetClip(box);
                for (int x = 0; x < box.Width / 16; x++) {
                    int head = (frame * (1 + x % 3) + x * 37) % (box.Height / 21 + 20);
                    for (int i = 0; i < 16; i++) {
                        int y = head - i;
                        if (y < 0 || y * 21 >= box.Height) continue;
                        var c = "0123456789ABCDEF"[(x * 73 + y * 31 + frame / 4) & 15];
                        Print(g, c.ToString(), medium, i == 0 ? Color.White : Color.FromArgb(255 - 15 * i, Mint), 27 + x * 16, 122 + y * 21);
                    }
                }
                g.ResetClip();
            } else if (view == 3) {
                int n = Math.Min(100, 1 + (int)(clock.ElapsedMilliseconds / 80));
                for (int i = n, y = box.Bottom - 34; i > 0 && y >= box.Top; --i, y -= 26)
                    Print(g, String.Format("> HACKED  [{0:000}/100]     NODE {1:X2}    OK", i, (i * 37) % 256),
                        medium, i == n ? Color.White : Mint, box.Left + 8, y);
            } else {
                var current = InputLanguage.CurrentInputLanguage;
                string state = !english.Checked ? "Ввод Windows" : us == null ? "Добавьте English (US) в Windows" :
                    current.Handle == us.Handle ? "US  /  Текст" : "Выберите US через Win + Space";
                Print(g, state, small, AccentBright, 25, 132);
                using (var brush = new SolidBrush(PanelColor)) g.FillRectangle(brush, 24, 165, w - 48, h - 230);
            }
            var blocked = new List<int>();
            foreach (int n in RemoteKeys) if (!registered.Contains(n)) blocked.Add(n);
            string footer = !preview && blocked.Count > 0 ? "Сочетания недоступны: " + String.Join(", ", blocked) :
                "REMOTE   /   H → D     •     Ctrl + Alt + Shift + 1–4, 6, 7     •     Esc → Live";
            Print(g, notice.Length > 0 ? notice : footer, small, Soft, 24, h - 39);
        }

        [STAThread]
        static void Main(string[] args) {
            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            if (args.Length == 1 && args[0] == "--preview") {
                if (Windows.LayoutLabel(new IntPtr(0x04090409)) != "EN-US" ||
                    Windows.LayoutLabel(new IntPtr(0x04190419)) != "RU-RU") throw new Exception("Layout labels");
                using (var window = new Desk(true)) {
                    window.ShowInTaskbar = false;
                    window.Opacity = 0;
                    window.Show();
                    window.RefreshStatus();
                    for (int i = 1; i <= 4; i++) {
                        window.SelectTool(i);
                        using (var image = new Bitmap(window.Width, window.Height)) {
                            window.DrawToBitmap(image, new Rectangle(Point.Empty, window.Size));
                            image.Save("desk-" + i + ".png");
                        }
                    }
                }
                return;
            }
            Application.Run(new Desk());
        }
    }
}
