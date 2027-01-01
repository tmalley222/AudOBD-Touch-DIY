// Per-user Windows client for the same checked source and USB workflow as the Mac app.
using System;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.IO.Compression;
using System.Reflection;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;
using System.Threading.Tasks;
using System.Web.Script.Serialization;
using System.Windows.Forms;

[assembly: AssemblyTitle("AudOBD Flasher")]
[assembly: AssemblyProduct("AudOBD Flasher")]
[assembly: AssemblyCompany("AudOBD")]
[assembly: AssemblyVersion("0.2.0.0")]

public sealed class Update {
    public string stage { get; set; }
    public string token { get; set; }
    public string label { get; set; }
    public string port { get; set; }
    public string version { get; set; }
    public int index { get; set; }
    public int count { get; set; }
}

public sealed class SetupWindow : Form {
    readonly Color ink = Color.FromArgb(0, 0, 0), muted = Color.FromArgb(189, 197, 210);
    readonly Color ice = Color.FromArgb(155, 213, 255);
    readonly Button action = new Button(), cancel = new Button();
    readonly CheckBox approved = new CheckBox();
    readonly Label title, body, fine, steps;
    readonly ProgressBar progress = new ProgressBar();
    readonly JavaScriptSerializer json = new JavaScriptSerializer();
    Process process;
    string stage = "welcome", ticket, problem;
    bool stopped, uploaded;
    bool Writing { get { return stage == "verifying" || stage == "upload"; } }

    [STAThread]
    public static void Main() {
        Application.EnableVisualStyles();
        Application.SetCompatibleTextRenderingDefault(false);
        using (var mutex = new Mutex(false, @"Local\AudOBDFlasherWindow")) {
            bool owner = false;
            try { owner = mutex.WaitOne(0); } catch (AbandonedMutexException) { owner = true; }
            if (!owner) { MessageBox.Show("Flasher is already open.", "AudOBD Flasher"); return; }
            try { Application.Run(new SetupWindow()); }
            finally { mutex.ReleaseMutex(); }
        }
    }

    Label AddLabel(string text, int x, int y, int w, int h, float size, bool strong, Color color) {
        var l = new Label { Text = text, ForeColor = color, UseMnemonic = false, AutoSize = false,
            Font = new Font("Segoe UI", size, strong ? FontStyle.Bold : FontStyle.Regular) };
        l.SetBounds(x, y, w, h);
        Controls.Add(l);
        return l;
    }
    void ButtonStyle(Button b, int x, int width, bool primary) {
        b.FlatStyle = FlatStyle.Flat;
        b.FlatAppearance.BorderSize = 0;
        b.BackColor = primary ? ice : Color.FromArgb(39, 44, 53);
        b.ForeColor = primary ? ink : Color.White;
        b.Font = new Font("Segoe UI", 10.5f, FontStyle.Bold);
        b.SetBounds(x, 366, width, 44);
        b.Cursor = Cursors.Hand;
        Controls.Add(b);
    }
    public SetupWindow() {
        Text = "AudOBD Flasher";
        Font = new Font("Segoe UI", 10);
        AutoScaleDimensions = new SizeF(96, 96);
        AutoScaleMode = AutoScaleMode.Dpi;
        FormBorderStyle = FormBorderStyle.FixedSingle;
        MaximizeBox = false;
        StartPosition = FormStartPosition.CenterScreen;
        ClientSize = new Size(768, 468);
        BackColor = ink;
        ForeColor = Color.White;
        Icon = Icon.ExtractAssociatedIcon(typeof(SetupWindow).Assembly.Location);
        var badge = new PictureBox { Image = Icon.ToBitmap(), SizeMode = PictureBoxSizeMode.Zoom };
        badge.SetBounds(25, 23, 32, 32); Controls.Add(badge);
        AddLabel("AudOBD Flasher", 66, 23, 230, 33, 15, true, Color.White);
        steps = AddLabel("", 322, 30, 425, 25, 10.5f, true, ice);
        steps.TextAlign = ContentAlignment.TopRight;
        var photo = new PictureBox { SizeMode = PictureBoxSizeMode.Zoom };
        using (var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream("Display.png"))
        using (var image = Image.FromStream(stream)) photo.Image = new Bitmap(image);
        photo.SetBounds(14, 91, 299, 307); Controls.Add(photo);
        title = AddLabel("", 338, 104, 413, 74, 20, true, Color.White);
        body = AddLabel("", 340, 182, 389, 101, 11.5f, false, muted);
        fine = AddLabel("", 340, 289, 395, 56, 10.5f, false, ice);
        approved.Text = "I checked my spare 4 MB ELEGOO E32R28T.";
        approved.SetBounds(341, 284, 405, 55);
        approved.CheckedChanged += delegate { if (stage == "review") action.Enabled = approved.Checked; };
        Controls.Add(approved);
        progress.Style = ProgressBarStyle.Marquee;
        progress.SetBounds(343, 347, 382, 6); Controls.Add(progress);
        ButtonStyle(action, 342, 190, true);
        ButtonStyle(cancel, 549, 120, false);
        cancel.Text = "Cancel";
        action.Click += delegate { Advance(); };
        cancel.Click += delegate { Stop(); };
        FormClosing += delegate(object sender, FormClosingEventArgs e) {
            if (process != null) { e.Cancel = true; if (!Writing) Stop(); }
        };
        AddLabel("ELEGOO E32R28T    /    4 MB", 25, 430, 310, 26, 9.5f, false, muted);
        var help = new LinkLabel { Text = "Setup help", LinkColor = ice, ActiveLinkColor = Color.White };
        help.SetBounds(643, 430, 107, 26);
        help.LinkClicked += delegate { Browse("https://audobd.pages.dev/setup#help"); };
        Controls.Add(help);
        Welcome();
    }
    void Browse(string address) {
        try { Process.Start(new ProcessStartInfo(address) { UseShellExecute = true }); }
        catch { MessageBox.Show(address, "Setup help"); }
    }
    void Welcome() {
        ScreenFor("welcome", "Set up your display", "Leave the display unplugged. Flasher downloads its tools and builds AudOBD Touch on this PC.",
                  "Allow about 600 MB on the first run.\nHave a USB-C data cable ready.", "Start setup");
    }
    void ScreenFor(string state, string heading, string description, string detail, string button) {
        stage = state;
        title.Text = heading; body.Text = description; fine.Text = detail;
        bool review = stage == "review";
        steps.Text = (review || Writing || uploaded || stage == "interrupted") ? "3 of 3    /    Install" :
                     (stage == "scan" || stage == "connect" || stage == "retry" || stage == "unplug" ||
                       stage == "searching") ? "2 of 3    /    Connect" : "1 of 3    /    Prepare";
        approved.Visible = review;
        approved.Checked = false;
        fine.Visible = !review;
        action.Visible = button != null; action.Text = button; action.Enabled = !review;
        progress.Visible = button == null;
        cancel.Visible = process != null && !Writing && !stopped;
        if (review) cancel.Focus();
    }

    void Advance() {
        if (stage == "welcome" || stage == "failed") { if (process == null) StartSetup(); return; }
        if (stage == "interrupted") { Browse("https://github.com/tmalley222/AudOBD-Touch-DIY/blob/main/docs/recovery.md"); return; }
        if (stage == "done") { Close(); return; }
        if (process == null || ticket == null || stopped || (stage == "review" && !approved.Checked)) return;
        string reply = stage + " " + ticket;
        ticket = null;
        if (stage == "review")
            ScreenFor("verifying", "Checking the USB port", "Keep your display connected and this computer awake.", "", null);
        else ScreenFor(stage == "unplug" ? "scan" : "searching", "Checking USB", "Looking for your display.", "", null);
        try { process.StandardInput.WriteLine(reply); }
        catch (IOException) { process.StandardInput.Close(); }
    }

    void Stop() {
        if (Writing || process == null || stopped) return;
        stopped = true;
        bool waiting = ticket != null;
        ticket = null;
        ScreenFor("stopping", "Stopping setup", "Waiting for the tools to close.", "", null);
        try {
            process.StandardInput.Close();
            if (!waiting && !process.HasExited) {
                // Limit cancellation to the child process tree we started before any USB write.
                using (var stop = Process.Start(new ProcessStartInfo(
                    Path.Combine(Environment.SystemDirectory, "taskkill.exe"), "/PID " + process.Id + " /T /F") {
                    UseShellExecute = false, CreateNoWindow = true })) stop.WaitForExit(3000);
            }
        } catch (Exception) { /* A closed input pipe prevents any further confirmation. */ }
    }

    void Receive(string line) {
        if (stopped || process == null || line.Length > 2048 || !line.StartsWith("{")) return;
        Update u;
        try { u = json.Deserialize<Update>(line); } catch (Exception) { return; }
        if (u == null) return;
        if (u.stage == "error") { problem = u.label; return; }
        if (u.stage == "busy") { problem = "Another copy of Flasher is open. Close it and try again."; return; }
        if (u.stage == "check" && stage == "prepare")
            ScreenFor("check", "Checking files", "Leave the display unplugged while we check the project.", "", null);
        else if (u.stage == "package" && (stage == "package" || stage == "check"))
            ScreenFor("package", "Getting the tools", "Downloading and checking each package. Completed downloads are saved for next time.",
                      "Package " + u.index + " of " + u.count, null);
        else if (u.stage == "build" && (stage == "package" || stage == "check"))
            ScreenFor("build", "Building AudOBD Touch", "The first build can take several minutes. Leave the display unplugged.",
                      "Your display is unchanged.", null);
        else if (u.stage == "scan" && stage == "build")
            ScreenFor("scan", "Checking USB", "Leave the display unplugged for a moment.", "Build complete", null);
        else if (u.stage == "upload" && stage == "verifying")
            ScreenFor("upload", "Installing AudOBD Touch", "Keep the USB cable connected and your computer awake.", "", null);
        else if (u.stage == "done" && stage == "upload") uploaded = true;
        else if (Regex.IsMatch(u.token ?? "", "^[a-f0-9]{32}$")) {
            if (stage == "scan" && u.stage == "unplug")
                ScreenFor("unplug", "Unplug the display", "Disconnect any CH340 serial adapters so Flasher can identify the new connection.", "", "Scan again");
            else if (stage == "scan" && u.stage == "connect")
                ScreenFor("connect", "Connect your display", "Check the E32R28T marking. Plug your spare display directly into this PC using a USB-C data cable.",
                          "Build complete. You can still cancel.", "Find display");
            else if (stage == "searching" && u.stage == "retry")
                ScreenFor("retry", "No display found", "Try another data cable or USB port. Connect just one display.", "See Setup help for driver checks.", "Try again");
            else if (stage == "searching" && u.stage == "review" && Regex.IsMatch(u.port ?? "", "^COM[1-9][0-9]{0,3}$") &&
                     Regex.IsMatch(u.version ?? "", "^[A-Za-z0-9.-]{1,36}$"))
                ScreenFor("review", "Ready to install?", "AudOBD Touch " + u.version + " on " + u.port +
                    "\nThis replaces the display software without a backup. Recovery is experimental.", "", "Install");
            else return;
            ticket = u.token;
        }
    }

    async void StartSetup() {
        stopped = uploaded = false;
        ticket = problem = null;
        var root = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),
                                 "AudOBD", "s-" + Guid.NewGuid().ToString("N").Substring(0, 12));
        var child = new Process();
        process = child;
        ScreenFor("prepare", "Preparing your PC", "Setting up the tools for your account. Leave the display unplugged.", "", null);
        int exit = -1;
        bool created = false;
        try {
            if (Directory.Exists(root)) throw new IOException();
            Directory.CreateDirectory(root);
            created = true;
            using (var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream("Touch.zip"))
            using (var zip = new ZipArchive(stream, ZipArchiveMode.Read)) zip.ExtractToDirectory(root);
            child.StartInfo = new ProcessStartInfo(Path.Combine(Environment.SystemDirectory, "cmd.exe"),
                @"/d /c tools\flash_windows.cmd --windows-app") {
                WorkingDirectory = Path.Combine(root, "AudOBD-Touch"), UseShellExecute = false,
                CreateNoWindow = true, RedirectStandardError = true, RedirectStandardInput = true,
                RedirectStandardOutput = true, StandardOutputEncoding = Encoding.UTF8
            };
            child.Start();
            var errors = child.StandardError.BaseStream.CopyToAsync(Stream.Null);
            string line;
            while ((line = await child.StandardOutput.ReadLineAsync()) != null) Receive(line);
            await errors;
            await Task.Run(() => child.WaitForExit());
            exit = child.ExitCode;
        } catch (Exception) {
            problem = "Could not start the build. Check available disk space and reopen Flasher.";
        } finally {
            child.Dispose(); process = null; ticket = null;
            if (created) try { Directory.Delete(root, true); } catch (Exception) { /* Files may still be closing. */ }
        }
        if (stopped) Welcome();
        else if (uploaded && exit == 0)
            ScreenFor("done", "Upload complete", "Wait for restart. Test touch and Simulation on the bench before connecting to the car.", "", "Done");
        else if (stage == "upload")
            ScreenFor("interrupted", "Install interrupted", "Keep the display on the bench. Read the recovery steps before trying again.", "", "Recovery guide");
        else ScreenFor("failed", "Setup paused", problem ?? (stage == "build" || stage == "prepare" ?
            "Check your connection and free space, then try again. Completed downloads will be reused." :
            "Check the cable, disconnect other USB serial devices and try again. See Setup help for details."), "", "Try again");
    }
}
