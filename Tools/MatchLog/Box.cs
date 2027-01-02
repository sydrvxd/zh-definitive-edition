// Runs a program so that it can do no harm:
//   Box.exe allow <folder to read>...                                        once, lets the box read these folders
//   Box.exe <folder to write> <seconds> <megabytes> <program> [arguments]    several at the same time are possible
//
// For shared matches (shared.py). What somebody sent is checked before, this is for the case that it still finds a fault in the game. The program runs in an app container
// of Windows without any capability: no network, not even to this computer, and no files but the folders named here and the ones of Windows. It gets no environment of the
// user, cannot start another program, has no clipboard and no desktop of others, and it ends when the time or the memory is used up. This needs no administrator.
// What the program prints is in box.log in the folder to write. The exit code is that of the program, 124 for too long, 125 when it could not be started.
// The folders get a permission for this container, so they must be copies of their own: no hard links to something else, "prepare" in shared.py takes care of that.
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.IO;
using System.Runtime.InteropServices;
using System.Security.AccessControl;
using System.Security.Principal;
using System.Text;

static class Box
{
	const string Name = "ZHDefinitive.SharedMatches";

	[DllImport("userenv.dll", CharSet = CharSet.Unicode)] static extern int CreateAppContainerProfile(string name, string display, string description, IntPtr capabilities, int count, out IntPtr sid);
	[DllImport("userenv.dll", CharSet = CharSet.Unicode)] static extern int DeriveAppContainerSidFromAppContainerName(string name, out IntPtr sid);
	[DllImport("kernel32.dll", SetLastError = true)] static extern bool InitializeProcThreadAttributeList(IntPtr list, int count, int flags, ref IntPtr size);
	[DllImport("kernel32.dll", SetLastError = true)] static extern bool UpdateProcThreadAttribute(IntPtr list, int flags, IntPtr attribute, IntPtr value, IntPtr size, IntPtr previous, IntPtr returned);
	[DllImport("kernel32.dll", SetLastError = true, CharSet = CharSet.Unicode)] static extern bool CreateProcess(string program, StringBuilder line, IntPtr a, IntPtr b, bool inherit, uint flags, string environment, string folder, ref StartupEx startup, out Process process);
	[DllImport("kernel32.dll", SetLastError = true)] static extern IntPtr CreateJobObject(IntPtr security, IntPtr name);
	[DllImport("kernel32.dll", SetLastError = true)] static extern bool SetInformationJobObject(IntPtr job, int kind, IntPtr info, int size);
	[DllImport("kernel32.dll", SetLastError = true)] static extern bool AssignProcessToJobObject(IntPtr job, IntPtr process);
	[DllImport("kernel32.dll")] static extern bool TerminateJobObject(IntPtr job, int code);
	[DllImport("kernel32.dll")] static extern bool TerminateProcess(IntPtr process, int code);
	[DllImport("kernel32.dll")] static extern uint ResumeThread(IntPtr thread);
	[DllImport("kernel32.dll")] static extern uint WaitForSingleObject(IntPtr handle, uint milliseconds);
	[DllImport("kernel32.dll")] static extern bool GetExitCodeProcess(IntPtr process, out int code);

	[StructLayout(LayoutKind.Sequential)] struct StartupEx
	{
		public int Size; public IntPtr Reserved, Desktop, Title; public int X, Y, Width, Height, CharsX, CharsY, Fill, Flags; public short Show, Size2; public IntPtr Reserved2, Input, Output, Error, Attributes;
	}
	[StructLayout(LayoutKind.Sequential)] struct Process { public IntPtr Handle, Thread; public int Id, ThreadId; }
	[StructLayout(LayoutKind.Sequential)] struct Capabilities { public IntPtr Container, List; public int Count, Reserved; }
	[StructLayout(LayoutKind.Sequential)] struct Limits
	{
		public long ProcessTime, JobTime; public int Flags; public IntPtr SmallestSet, LargestSet; public int Processes; public IntPtr Affinity; public int Priority, Scheduling;
		public ulong R1, R2, R3, R4, R5, R6; public IntPtr ProcessMemory, JobMemory, PeakProcess, PeakJob;
	}

	static void Good(bool result) { if (!result) throw new Win32Exception(); }

	static IntPtr Pointer<T>(T value) { IntPtr p = Marshal.AllocHGlobal(Marshal.SizeOf(typeof(T))); Marshal.StructureToPtr(value, p, false); return p; }

	static void Allow(string folder, SecurityIdentifier sid, FileSystemRights rights)
	{
		DirectoryInfo info = new DirectoryInfo(folder);
		DirectorySecurity security = info.GetAccessControl(AccessControlSections.Access);
		foreach (FileSystemAccessRule rule in security.GetAccessRules(true, false, typeof(SecurityIdentifier)))
			if (rule.IdentityReference.Equals(sid) && (rule.FileSystemRights & rights) == rights) return;
		security.AddAccessRule(new FileSystemAccessRule(sid, rights, InheritanceFlags.ContainerInherit | InheritanceFlags.ObjectInherit, PropagationFlags.None, AccessControlType.Allow));
		info.SetAccessControl(security);
	}

	static string Quoted(string s) { return s.IndexOf(' ') < 0 && s != "" ? s : "\"" + s + "\""; }

	static int Main(string[] args)
	{
		try
		{
			if (args.Length > 1 && args[0] == "allow") return Prepare(args);
			if (args.Length > 3) return Run(args);
			Console.Error.WriteLine("Box.exe allow <folder to read>...\nBox.exe <folder to write> <seconds> <megabytes> <program> [arguments]");
			return 125;
		}
		catch (Exception e) { Console.Error.WriteLine("Box: " + e.Message); return 125; }
	}

	static IntPtr GetContainer()
	{
		IntPtr sid;
		if (DeriveAppContainerSidFromAppContainerName(Name, out sid) != 0) throw new Exception("no app container");
		return sid;
	}

	static int Prepare(string[] args)
	{
		IntPtr sid;
		CreateAppContainerProfile(Name, Name, "Calculates shared matches again", IntPtr.Zero, 0, out sid); // there may be one already
		for (int i = 1; i < args.Length; i++) Allow(Path.GetFullPath(args[i]), new SecurityIdentifier(GetContainer()), FileSystemRights.ReadAndExecute);
		return 0;
	}

	static int Run(string[] args)
	{
		string write = Path.GetFullPath(args[0]);
		IntPtr sid = GetContainer();
		Allow(write, new SecurityIdentifier(sid), FileSystemRights.Modify);

		IntPtr job = CreateJobObject(IntPtr.Zero, IntPtr.Zero); Good(job != IntPtr.Zero);
		Limits limits = new Limits { Flags = 0x8 | 0x200 | 0x400 | 0x2000 | 0x20, Processes = 1, Priority = 0x4000 /* below normal */, JobMemory = (IntPtr)(long.Parse(args[2]) << 20) }; // one process, memory, no dialogs after a crash, ends with us
		Good(SetInformationJobObject(job, 9, Pointer(limits), Marshal.SizeOf(typeof(Limits))));
		Good(SetInformationJobObject(job, 4, Pointer(0xff), 4)); // windows, clipboard, desktops, and settings of others

		IntPtr size = IntPtr.Zero;
		InitializeProcThreadAttributeList(IntPtr.Zero, 3, 0, ref size);
		IntPtr list = Marshal.AllocHGlobal(size);
		Good(InitializeProcThreadAttributeList(list, 3, 0, ref size));
		Good(UpdateProcThreadAttribute(list, 0, (IntPtr)0x20009, Pointer(new Capabilities { Container = sid }), (IntPtr)Marshal.SizeOf(typeof(Capabilities)), IntPtr.Zero, IntPtr.Zero));
		Good(UpdateProcThreadAttribute(list, 0, (IntPtr)0x2000E, Pointer(1), (IntPtr)4, IntPtr.Zero, IntPtr.Zero)); // no other programs

		using (FileStream log = new FileStream(Path.Combine(write, "box.log"), FileMode.Create, FileAccess.Write, FileShare.ReadWrite | FileShare.Inheritable))
		{
			IntPtr handle = log.SafeFileHandle.DangerousGetHandle();
			Good(UpdateProcThreadAttribute(list, 0, (IntPtr)0x20002, Pointer(handle), (IntPtr)IntPtr.Size, IntPtr.Zero, IntPtr.Zero)); // only this handle
			StartupEx startup = new StartupEx { Size = Marshal.SizeOf(typeof(StartupEx)), Flags = 0x100, Output = handle, Error = handle, Attributes = list };

			string windows = Environment.GetFolderPath(Environment.SpecialFolder.Windows);
			SortedDictionary<string, string> environment = new SortedDictionary<string, string>(StringComparer.OrdinalIgnoreCase) {
				{ "SystemRoot", windows }, { "windir", windows }, { "SystemDrive", windows.Substring(0, 2) }, { "PATH", windows + "\\System32" }, { "TEMP", write }, { "TMP", write }, { "LOCALAPPDATA", write }, { "APPDATA", write }, { "USERPROFILE", write } };
			foreach (System.Collections.DictionaryEntry e in Environment.GetEnvironmentVariables())
				if (((string)e.Key).StartsWith("DEFINITIVE_")) environment[(string)e.Key] = (string)e.Value;
			StringBuilder block = new StringBuilder(), line = new StringBuilder();
			foreach (KeyValuePair<string, string> e in environment) block.Append(e.Key + "=" + e.Value + "\0");
			for (int i = 3; i < args.Length; i++) line.Append((i > 3 ? " " : "") + Quoted(args[i]));

			Process process;
			Good(CreateProcess(args[3], line, IntPtr.Zero, IntPtr.Zero, true, 0x80000 | 0x400 | 0x4 | 0x8000000, block + "\0", Path.GetDirectoryName(Path.GetFullPath(args[3])), ref startup, out process)); // stopped, without a window
			if (!AssignProcessToJobObject(job, process.Handle)) { TerminateProcess(process.Handle, 125); throw new Win32Exception(); }
			ResumeThread(process.Thread);
			if (WaitForSingleObject(process.Handle, uint.Parse(args[1]) * 1000) != 0) { TerminateJobObject(job, 124); WaitForSingleObject(process.Handle, 5000); return 124; }
			int code;
			GetExitCodeProcess(process.Handle, out code);
			return code;
		}
	}
}
