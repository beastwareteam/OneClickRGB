# Startet ein Programm mit abgesenktem Benutzerausweis: Administratoren nur noch
# zum Ablehnen, Vertrauensstufe wie angegeben.
Add-Type -TypeDefinition @'
using System; using System.ComponentModel; using System.Runtime.InteropServices; using System.Text;
public static class Abgesenkt {
    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)] struct SI { public int cb; public string a, desktop, c; public int x, y, w, h, cx, cy, f, flags; public short show, r; public IntPtr r2, i, o, e; }
    [StructLayout(LayoutKind.Sequential)] struct PI { public IntPtr p, t; public int pid, tid; }
    [StructLayout(LayoutKind.Sequential)] struct Label { public IntPtr sid; public int attr; }
    [DllImport("kernel32")] static extern IntPtr GetCurrentProcess();
    [DllImport("kernel32")] static extern bool CloseHandle(IntPtr h);
    [DllImport("advapi32", SetLastError = true)] static extern bool OpenProcessToken(IntPtr p, uint a, out IntPtr t);
    [DllImport("advapi32", SetLastError = true)] static extern bool CreateRestrictedToken(IntPtr t, uint f, int a, IntPtr b, int c, IntPtr d, int e, IntPtr g, out IntPtr n);
    [DllImport("advapi32", SetLastError = true, CharSet = CharSet.Unicode)] static extern bool ConvertStringSidToSidW(string s, out IntPtr sid);
    [DllImport("advapi32")] static extern int GetLengthSid(IntPtr s);
    [DllImport("advapi32", SetLastError = true)] static extern bool SetTokenInformation(IntPtr t, int k, ref Label l, int n);
    [DllImport("advapi32", SetLastError = true, CharSet = CharSet.Unicode)] static extern bool CreateProcessAsUserW(IntPtr t, string app, StringBuilder cmd, IntPtr a, IntPtr b, bool i, uint f, IntPtr env, string dir, ref SI si, out PI pi);
    [DllImport("advapi32", SetLastError = true, CharSet = CharSet.Unicode)] static extern bool ConvertStringSecurityDescriptorToSecurityDescriptorW(string s, int r, out IntPtr sd, IntPtr n);
    [DllImport("advapi32", SetLastError = true)] static extern bool GetSecurityDescriptorDacl(IntPtr sd, out bool da, out IntPtr dacl, out bool vorgabe);
    [DllImport("advapi32", SetLastError = true, EntryPoint = "SetTokenInformation")] static extern bool SetzeDacl(IntPtr t, int k, ref IntPtr dacl, int n);
    [DllImport("kernel32")] static extern uint WaitForSingleObject(IntPtr h, uint ms);
    [DllImport("kernel32")] static extern bool GetExitCodeProcess(IntPtr h, out int rc);
    static readonly System.Collections.Generic.Dictionary<int, IntPtr> griffe = new System.Collections.Generic.Dictionary<int, IntPtr>();
    // Rueckgabe eines hier gestarteten Programms, null solange es laeuft.
    public static int? Rueckgabe(int pid) { int rc; if (WaitForSingleObject(griffe[pid], 0) != 0 || !GetExitCodeProcess(griffe[pid], out rc)) return null; return rc; }
    static void Muss(bool ok) { if (!ok) throw new Win32Exception(); }
    public static int Starte(string cmd, int stufe, string dir) {
        IntPtr t, n, s; PI pi; SI si = new SI(); si.cb = Marshal.SizeOf(si);
        Muss(OpenProcessToken(GetCurrentProcess(), 0x2000000, out t));
        Muss(CreateRestrictedToken(t, 4, 0, IntPtr.Zero, 0, IntPtr.Zero, 0, IntPtr.Zero, out n));
        Muss(ConvertStringSidToSidW("S-1-16-" + stufe, out s));
        Label l = new Label(); l.sid = s; l.attr = 0x20;
        Muss(SetTokenInformation(n, 25, ref l, Marshal.SizeOf(l) + GetLengthSid(s)));
        // Was das Programm anlegt, muss ihm selbst gehoeren. Ohne Benutzerkontensteuerung
        // stehen in der Vorgabe nur die Administratoren, und die sind hier abgelegt.
        IntPtr sd, dacl; bool da, vorgabe;
        string ich = System.Security.Principal.WindowsIdentity.GetCurrent().User.Value;
        Muss(ConvertStringSecurityDescriptorToSecurityDescriptorW("D:(A;;GA;;;BA)(A;;GA;;;SY)(A;;GA;;;" + ich + ")", 1, out sd, IntPtr.Zero));
        Muss(GetSecurityDescriptorDacl(sd, out da, out dacl, out vorgabe));
        Muss(SetzeDacl(n, 6, ref dacl, IntPtr.Size));
        Muss(CreateProcessAsUserW(n, null, new StringBuilder(cmd), IntPtr.Zero, IntPtr.Zero, false, 0x08000000, IntPtr.Zero, dir, ref si, out pi));
        griffe[pi.pid] = pi.p; CloseHandle(pi.t); CloseHandle(n); CloseHandle(t);
        return pi.pid;
    }
}
'@
