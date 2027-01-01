// Offscreen checks of the installed Windows client. No child process or USB is started.
using System;
using System.Diagnostics;
using System.Reflection;
using System.Windows.Forms;

static class WindowTests {
    const BindingFlags Fields = BindingFlags.Instance | BindingFlags.NonPublic;
    static SetupWindow window;
    static T Read<T>(string name) { return (T)typeof(SetupWindow).GetField(name, Fields).GetValue(window); }
    static void Expect(string state) {
        if (Read<string>("stage") != state) throw new Exception("Expected " + state);
    }
    static void Send(string state, string extra = "") {
        string data = "{\"stage\":\"" + state + "\"" + extra + "}";
        typeof(SetupWindow).GetMethod("Receive", Fields).Invoke(window, new object[] {data});
    }
    [STAThread] public static void Main() {
        Application.EnableVisualStyles();
        const string key = ",\"token\":\"11111111111111111111111111111111\"";
        using (window = new SetupWindow())
        using (var dummy = new Process()) {
            Expect("welcome");
            typeof(SetupWindow).GetField("process",Fields).SetValue(window,dummy);
            typeof(SetupWindow).GetField("stage",Fields).SetValue(window,"prepare");
            Send("done"); Expect("prepare");
            Send("check"); Send("build"); Send("scan"); Expect("scan");
            Send("connect"); Expect("scan");
            Send("connect",key); Expect("connect");
            Send("upload"); Expect("connect");
            typeof(SetupWindow).GetField("stage",Fields).SetValue(window,"searching");
            Send("review",key+",\"version\":\"1\",\"port\":\"invalid\""); Expect("searching");
            Send("review",key+",\"version\":\"1\",\"port\":\"COM27\""); Expect("review");
            if (Read<Button>("action").Enabled) throw new Exception("Install enabled before confirmation");
            Read<CheckBox>("approved").Checked = true;
            if (!Read<Button>("action").Enabled) throw new Exception("Install stayed disabled");
            Send("done"); Expect("review");
            typeof(SetupWindow).GetField("process",Fields).SetValue(window,null);
            Console.WriteLine("Windows app checks passed. No display connected.");
        }
    }
}
