// Setup and uninstaller of ZH Definitive Edition. setup.ps1 compiles this file twice with the C# compiler that is part of Windows
// (C# 5): the setup carries the game files, Uninstall.exe (UNINSTALLER) lies in the installed folder, removes the game and checks it.
//
// Setup          /S                 without windows; never asks for administrator rights unless /FW is given
//                /D=folder          where to install, default: %LOCALAPPDATA%\Programs\ZH Definitive Edition or the present place
//                /GAME=folder       folder of the original game, default: searched
//                /DESKTOP           with /S: also a shortcut on the desktop
//                /NOLINK /NOREG     no shortcuts, no entry in "Apps"
//                /FW                with /S: also the firewall rule
//                /RUNTIME           puts the Visual C++ runtime next to the game even if Windows has it
// Uninstall.exe  /S                 without windows
//                /CHECK             only checks the files and shows the version number
//                /DELETEDATA        also moves saved games and settings to the recycle bin
//                /DATA=folder       other place of the saved games, for tests; must have the name of the game
// Both           /LOG=file  /LANG=de|en
// Exit codes: see Exit.
// The large packs lie in data files next to the setup (class Data). It only needs those with packs that are not installed yet.
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Globalization;
using System.IO;
using System.IO.Compression;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Security.Principal;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;
using System.Threading.Tasks;
using System.Windows.Forms;
using Microsoft.Win32;

static class Exit {
	public const int Ok = 0;
	public const int Failed = 1;          // unexpected error, see the log
	public const int Arguments = 2;
	public const int NoOriginal = 3;      // original game not found, incomplete or damaged; nothing was changed
	public const int OriginalDiffers = 4; // installed, but files of the original game are not the ones of the tested version
	public const int Running = 5;         // the game is running; nothing was changed
	public const int Folder = 6;          // the folder cannot be used; nothing was changed
	public const int Damaged = 7;         // a file of this setup or of the installed game is damaged
	public const int NotInstalled = 8;
	public const int Cancelled = 9;       // window closed without doing anything
	public const int Windows = 10;        // needs Windows 10 or later with 64 bit
	public const int DataMissing = 11;    // a data file is not next to the setup; nothing was changed
}

class SetupError : Exception {
	public readonly int Code;
	public SetupError(int code, string text) : base(text) { Code = code; }
}

class Options {
	public bool Silent, Check, Firewall, Runtime, DeleteData, Desktop, Links = true, Registry = true;
	public string Dir, Game, Data;
}

// Progress of a longer step: what is done and how far it is, 0 to 100.
delegate void Progress(string text, int percent);

static class Program {
	public const string Name = "ZH Definitive Edition", Exe = "ZHDefinitive.exe", Ini = "ZHDefinitive.ini";
	public static bool German = CultureInfo.CurrentUICulture.TwoLetterISOLanguageName == "de";
	public static string LogFile;
	static readonly object logLock = new object();

	public static string T(string german, string english) { return German ? german : english; }

	public static void Log(string text) {
		lock (logLock) try { File.AppendAllText(LogFile, DateTime.Now.ToString("yyyy-MM-dd HH:mm:ss ", CultureInfo.InvariantCulture) + text + "\r\n", Encoding.UTF8); } catch (Exception) { }
	}

	static Options Parse(string[] args) {
		var o = new Options(); string log = null;
		for (int i = 0; i < args.Length; i++) {
			string a = args[i], key = a, value = null; int eq = a.IndexOf('=');
			if (eq > 0) {
				key = a.Substring(0, eq); value = a.Substring(eq + 1);
				while (i + 1 < args.Length && !args[i + 1].StartsWith("/")) value += " " + args[++i]; // a folder with spaces, not in quotes
				value = value.Trim().Trim('"');
			}
			switch (key.ToUpperInvariant()) {
				case "/S": o.Silent = true; break;
				case "/D": o.Dir = value; break;
				case "/LOG": log = value; break;
				case "/LANG": German = value == "de"; break;
#if UNINSTALLER
				case "/CHECK": o.Check = true; break;
				case "/DELETEDATA": o.DeleteData = true; break;
				case "/DATA": o.Data = value; break;
#else
				case "/GAME": o.Game = value; break;
				case "/DESKTOP": o.Desktop = true; break;
				case "/NOLINK": o.Links = false; break;
				case "/NOREG": o.Registry = false; break;
				case "/FW": o.Firewall = true; break;
				case "/RUNTIME": o.Runtime = true; break;
#endif
				default: throw new SetupError(Exit.Arguments, T("Unbekannte Angabe: ", "Unknown option: ") + a);
			}
		}
		if (log != null) LogFile = Path.GetFullPath(log);
		return o;
	}

	[STAThread] static int Main(string[] args) {
		LogFile = Path.Combine(Path.GetTempPath(), "ZHDefinitive-Setup.log");
		bool silent = Array.Exists(args, delegate(string a) { return a.ToUpperInvariant() == "/S"; });
		try {
			Options o = Parse(args);
			Log("---- " + Path.GetFileName(Application.ExecutablePath) + " " + ((AssemblyInformationalVersionAttribute)Attribute.GetCustomAttribute(Assembly.GetExecutingAssembly(), typeof(AssemblyInformationalVersionAttribute))).InformationalVersion
				+ ", Windows " + Environment.OSVersion.Version + " " + string.Join(" ", args));
			int code = o.Silent ? RunSilent(o) : RunWindow(o);
			Log("exit code " + code);
			return code;
		} catch (Exception e) {
			var known = e as SetupError; int code = known != null ? known.Code : Exit.Failed;
			Log((known != null ? known.Message : e.ToString()) + "\r\nexit code " + code);
			if (!silent) MessageBox.Show(e.Message, Name, MessageBoxButtons.OK, MessageBoxIcon.Error);
			return code;
		}
	}

	public static string Megabytes(long size) { return size < 10L << 30 && size < 2000L << 20 ? (size >> 20) + " MB" : (size / 1e9).ToString("0.0", CultureInfo.GetCultureInfo(T("de", "en"))) + " GB"; }

	static int RunWindow(Options o) {
		Application.EnableVisualStyles();
		Application.SetCompatibleTextRenderingDefault(false);
		var window = new SetupWindow(o);
		Application.Run(window);
		return window.Code;
	}

	static int RunSilent(Options o) {
#if UNINSTALLER
		string dir = o.Dir != null ? Path.GetFullPath(o.Dir) : Game.OwnDir();
		if (!o.Check) { Game.Uninstall(dir, o.DeleteData ? o.Data ?? Game.DataDir() : null, false); Game.DeleteSelf(dir); return Exit.Ok; }
		CheckResult r = Game.Check(dir, null);
		return r.Own.Count > 0 ? Exit.Damaged : r.Original.Count > 0 ? Exit.OriginalDiffers : Exit.Ok;
#else
		Original original = o.Game != null ? Original.At(o.Game) : Original.Find();
		CheckResult r = Game.Install(o, original, Game.TargetDir(o.Dir), null);
		if (o.Firewall || Firewall.IsAdmin()) Firewall.Allow(Path.Combine(Game.TargetDir(o.Dir), Exe));
		return r.Original.Count > 0 ? Exit.OriginalDiffers : Exit.Ok;
#endif
	}
}

// ---------------------------------------------------------------------------------------------------------------- list of files

// One file of the installation. Kind: G belongs to the game and counts for the version number, P pack with models or pictures (in the data
// files next to the setup, only for the picture), R Visual C++ runtime by Microsoft, V text with the version number for the game, U uninstaller.
class Item {
	public char Kind;
	public long Size;
	public string Hash, Path;
}

// The files of a version. The setup carries this list, the installed game has it as Setup\Files.txt.
class FileList {
	public string Version = "", Number = "", Runtime = "0";
	public List<Item> Items = new List<Item>();

	public string Name { get { return Version + "-" + Number; } }

	public static FileList Read(Stream stream) {
		var list = new FileList();
		using (var reader = new StreamReader(stream, Encoding.UTF8))
			for (string line; (line = reader.ReadLine()) != null; ) {
				string[] p = line.Split(new[] { ' ' }, 4);
				if (p.Length == 2 && p[0] == "version") list.Version = p[1];
				else if (p.Length == 2 && p[0] == "number") list.Number = p[1];
				else if (p.Length == 2 && p[0] == "runtime") list.Runtime = p[1];
				else if (p.Length == 4 && p[0].Length == 1 && p[2].Length == 64) {
					// Files are written and deleted by this list, so it must not lead out of the folder of the game.
					if (p[3].Contains("..") || p[3].Contains(":") || p[3].StartsWith("\\") || p[3].StartsWith("/")) throw new InvalidDataException("Files.txt: " + line);
					list.Items.Add(new Item { Kind = p[0][0], Size = long.Parse(p[1], CultureInfo.InvariantCulture), Hash = p[2], Path = p[3] });
				}
			}
		return list;
	}

	public static FileList Installed(string dir) {
		string file = System.IO.Path.Combine(dir, Game.ListFile);
		if (!File.Exists(file)) return null;
		using (Stream s = File.OpenRead(file)) return Read(s);
	}

	public void Write(string file) {
		var t = new StringBuilder(Program.Name + "\r\nversion " + Version + "\r\nnumber " + Number + "\r\nruntime " + Runtime + "\r\n");
		foreach (Item i in Items) t.Append(i.Kind + " " + i.Size.ToString(CultureInfo.InvariantCulture) + " " + i.Hash + " " + i.Path + "\r\n");
		File.WriteAllText(file, t.ToString(), new UTF8Encoding(false));
	}

	// The number that all players compare: six digits from the SHA-256 of all files that belong to the game. setup.ps1 has the same
	// rule. Packs with models and pictures do not count, they change nothing in a match.
	public static string NumberOf(List<Item> items) {
		var lines = new List<string>();
		foreach (Item i in items) if (i.Kind == 'G') lines.Add(i.Path + " " + i.Hash + "\n");
		lines.Sort(StringComparer.Ordinal);
		using (var sha = new SHA256Cng()) {
			byte[] h = sha.ComputeHash(Encoding.UTF8.GetBytes(string.Concat(lines)));
			return ((((uint)h[0] << 24) | ((uint)h[1] << 16) | ((uint)h[2] << 8) | h[3]) % 1000000).ToString("000000", CultureInfo.InvariantCulture);
		}
	}
}

class CheckResult {
	public string Name = "";                             // version and number of the installed files
	public int Count;                                    // checked files
	public List<string> Own = new List<string>();        // problems with the files of this game
	public List<string> Original = new List<string>();   // differences in the original game
	public string Edition = "";
}

// ---------------------------------------------------------------------------------------------------------------- original game

// An installed copy of the original game. It is only read.
class Original {
	public string Dir, Base; // Zero Hour, and the base game, which lies in ZH_Generals or in a folder of its own

	// Without one of these the game cannot run. The names are the same in all languages.
	static readonly string[] NeededZH = { "INIZH.big", "PatchZH.big", "W3DZH.big", "MapsZH.big", "TerrainZH.big", "TexturesZH.big", "WindowZH.big", "AudioZH.big", "MusicZH.big", "SpeechZH.big", @"Data\Scripts\MultiplayerScripts.scb", @"Data\Scripts\Scripts.ini" };
	static readonly string[] NeededBase = { "INI.big", "Patch.big", "W3D.big", "maps.big", "Terrain.big", "Textures.big", "Window.big", "Audio.big", "Music.big", "Speech.big" };

	// Files that decide what the game calculates, with the SHA-256 of the tested version 1.04 (German edition | English edition). They
	// have to be the same for all players. Both editions play together. "B:" = in the folder of the base game.
	static readonly string[,] Known = {
		{ "INIZH.big", "1a6d41a7a2cb31e67ad2f868aca9264ad069c275e0074f8a0d970a336071e9a0" },
		{ "PatchINI.big", "16028d315c8c4d279beed15f1836a8998ff5c9a4d0d621d4a3d37213a0d9fe62" },
		{ "PatchZH.big", "450276fbabd19f79dc0143f70fe755e44a99b22c552bc00c5854fc810e615722" },
		{ "PatchData.big", "90952433efe55a774ed3f8375b7700b0a16c8206a760b5cdb3d8707a0e66fc0b" },
		{ "MapsZH.big", "35cc8947f34f363d69f5045b9ac65f6ee164b8d5a382a1f7af213dbc2a744b96" },
		{ "W3DZH.big", "e308c3aeb49d023ffd98b50400f24643a782a68ac4d2e53171c17fc45d73fdc6" },
		{ "TerrainZH.big", "501ef71d12e7a1398800231f2526d47e8e583607f843a2ebcb0c622e26fc73b3" },
		{ "B:INI.big", "d6982e82916c7f5b5e1ef147f96538d958de6ddd274ab509e122b11c4dad7e49|bff8d621088b25fd8b041c8acca020a020fabc66f972ab2bd131fc67d905a72c" },
		{ "B:Patch.big", "1c1d3aa35022149b6e6fd600e671ad315e52d77f7abfd38853ab23d5749adcba|28dc194412f96dc1f66412430cf74f2d89ad0cdabf70d2c8d1179d8e51743494" },
		{ "B:W3D.big", "6aa9b65bd8639e907cdb904397981a687fca7f38c6e3775e8418fab08e9108fe|87727b698089cdc32bc378b1746bf315c2a920d5df33cace0d7085e027b67d36" },
		{ "B:maps.big", "8a241df0c87ea47f6ad992984ea73dabf4f2ac5f96f8924f30bb0bf5fc4ac4d1" },
		{ "B:Terrain.big", "4c203b31ccbf7f4a41ca0288d3e782a356a0f75f3315c05a83d7364e19f86f71" },
		{ @"Data\Scripts\MultiplayerScripts.scb", "86d6bd295dd56dc17c6c1289f9a530506c755b0dbc3e868448d93dd468738ab6" },
		{ @"Data\Scripts\Scripts.ini", "2c72d91a77929fd5f2b6f590b4af5ef1c099379bf9c6e39b0f249022a54b7554" } };

	// Every other *.big in these folders is loaded by the game as well and comes from a mod.
	const string KnownBigs = " audio audiozh gensec genseczh ini inizh maps mapszh music musiczh patch patchdata patchini patchwindow patchzh shaders shaderszh speech speechzh terrain terrainzh textures textureszh w3d w3dzh window windowzh ";
	static readonly string[] Languages = { "english", "german", "german2", "french", "spanish", "italian", "korean", "chinese", "polish", "brazilian" };

	static bool Has(string dir, string file) { return File.Exists(Path.Combine(dir, file)); }
	static bool LooksLikeZeroHour(string d) { return Has(d, "INIZH.big") || Has(d, "W3DZH.big") || Has(d, "MapsZH.big"); }

	// The game in this folder or in a folder directly below, null if there is none.
	public static Original At(string dir) {
		try {
			if (string.IsNullOrEmpty(dir) || dir.Trim() == "") return null;
			dir = Path.GetFullPath(dir.Trim().Trim('"')); if (dir.Length > 3) dir = dir.TrimEnd('\\');
			if (!Directory.Exists(dir)) return null;
			string found = LooksLikeZeroHour(dir) ? dir : Array.Find(Directory.GetDirectories(dir), LooksLikeZeroHour);
			return found == null ? null : new Original { Dir = found, Base = FindBase(found) };
		} catch (Exception e) { Program.Log("cannot read " + dir + ": " + e.Message); return null; }
	}

	static string FindBase(string zh) {
		Predicate<string> isBase = delegate(string d) { return Has(d, "INI.big") && Has(d, "W3D.big"); };
		string own = Path.Combine(zh, "ZH_Generals"); // EA App and Steam
		if (Directory.Exists(own)) return own;
		var candidates = new List<string>();
		foreach (string d in Registered(@"SOFTWARE\Electronic Arts\EA Games\Generals|InstallPath")) { candidates.Add(d); try { candidates.AddRange(Directory.GetDirectories(d)); } catch (Exception) { } }
		try { candidates.AddRange(Directory.GetDirectories(Path.GetDirectoryName(zh))); } catch (Exception) { }
		return candidates.Find(isBase) ?? own;
	}

	static List<string> Registered(params string[] keys) {
		var found = new List<string>();
		foreach (RegistryHive hive in new[] { RegistryHive.CurrentUser, RegistryHive.LocalMachine })
			foreach (RegistryView view in new[] { RegistryView.Registry32, RegistryView.Registry64 })
				try {
					using (RegistryKey root = RegistryKey.OpenBaseKey(hive, view))
						foreach (string k in keys) {
							string[] p = k.Split('|');
							using (RegistryKey key = root.OpenSubKey(p[0])) {
								string value = key == null ? null : key.GetValue(p[1]) as string;
								if (!string.IsNullOrEmpty(value) && !found.Contains(value)) found.Add(value);
							}
						}
				} catch (Exception e) { Program.Log("registry: " + e.Message); }
		return found;
	}

	// Looks in the registry (EA App, Steam, old retail version) and in the usual folders. A complete copy comes before an incomplete one.
	public static Original Find() {
		var c = Registered(@"SOFTWARE\Electronic Arts\EA Games\Command and Conquer Generals Zero Hour|InstallPath", @"SOFTWARE\EA Games\Command and Conquer Generals Zero Hour|Install Dir",
			@"SOFTWARE\Electronic Arts\EA Games\ZeroHour|InstallPath", @"SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\Steam App 2732960|InstallLocation");
		foreach (string steam in Registered(@"SOFTWARE\Valve\Steam|SteamPath", @"SOFTWARE\Valve\Steam|InstallPath"))
			try {
				var libraries = new List<string> { steam }; string vdf = Path.Combine(steam, @"steamapps\libraryfolders.vdf");
				if (File.Exists(vdf)) foreach (Match m in Regex.Matches(File.ReadAllText(vdf), "\"path\"\\s+\"([^\"]+)\"")) libraries.Add(m.Groups[1].Value.Replace(@"\\", @"\"));
				foreach (string l in libraries) c.Add(Path.Combine(l, @"steamapps\common\Command & Conquer Generals - Zero Hour"));
			} catch (Exception e) { Program.Log("Steam: " + e.Message); }
		foreach (DriveInfo drive in DriveInfo.GetDrives()) {
			if (drive.DriveType != DriveType.Fixed) continue;
			foreach (string top in new[] { @"Program Files (x86)\EA Games", @"Program Files\EA Games", @"Program Files (x86)\Origin Games", @"Program Files\Origin Games", "EA Games", "Origin Games", "Games", "Spiele" })
				foreach (string name in new[] { "Command and Conquer Generals Zero Hour", "Command & Conquer Generals Zero Hour", "Command & Conquer Generals - Zero Hour" }) c.Add(drive.Name + top + "\\" + name);
			c.Add(drive.Name + @"SteamLibrary\steamapps\common\Command & Conquer Generals - Zero Hour");
		}
		Original incomplete = null;
		foreach (string d in c) {
			Original o = At(d); if (o == null) continue;
			if (o.Missing().Count == 0) { Program.Log("original game found: " + o.Dir); return o; }
			if (incomplete == null) incomplete = o;
		}
		return incomplete;
	}

	string PathOf(string name) { return name.StartsWith("B:") ? Path.Combine(Base, name.Substring(2)) : Path.Combine(Dir, name); }
	string Shown(string file) { return file.StartsWith(Dir + "\\", StringComparison.OrdinalIgnoreCase) ? file.Substring(Dir.Length + 1) : file; }

	// Quick check: which needed files are missing or cut off. An empty list means the game can be used.
	public List<string> Missing() {
		var bad = new List<string>(); var names = new List<string>(NeededZH);
		foreach (string b in NeededBase) names.Add("B:" + b);
		foreach (string n in names) {
			string f = PathOf(n);
			if (!File.Exists(f)) { bad.Add(Program.T("fehlt: ", "missing: ") + Shown(f)); continue; }
			if (!n.EndsWith(".big")) continue;
			try { // the head of an archive contains its size
				using (Stream s = Open(f)) {
					var head = new byte[8];
					if (s.Read(head, 0, 8) != 8 || Encoding.ASCII.GetString(head, 0, 3) != "BIG" || BitConverter.ToUInt32(head, 4) != s.Length) bad.Add(Program.T("beschädigt: ", "damaged: ") + Shown(f));
				}
			} catch (Exception e) { bad.Add(Program.T("nicht lesbar: ", "not readable: ") + Shown(f) + " (" + e.Message + ")"); }
		}
		if (!Array.Exists(Languages, delegate(string l) { return Has(Dir, l + "ZH.big"); })) bad.Add(Program.T("fehlt: Sprachdatei, zum Beispiel GermanZH.big", "missing: language file, for example EnglishZH.big"));
		return bad;
	}

	static Stream Open(string f) { return new FileStream(f, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete); }

	public long CheckSize() {
		long size = 0;
		for (int i = 0; i < Known.GetLength(0); i++) try { size += new FileInfo(PathOf(Known[i, 0])).Length; } catch (Exception) { }
		return size;
	}

	// Compares everything that decides what the game calculates with the tested version.
	public void Check(CheckResult result, Action<long> read) {
		for (int i = 0; i < Known.GetLength(0); i++) {
			string f = PathOf(Known[i, 0]);
			if (!File.Exists(f)) { result.Original.Add(Program.T("fehlt: ", "missing: ") + Shown(f)); continue; }
			try {
				string hash; using (Stream s = Open(f)) hash = Game.Hash(s, read);
				int at = Known[i, 1].IndexOf(hash, StringComparison.Ordinal);
				if (at < 0) result.Original.Add(Program.T("andere Fassung: ", "different version: ") + Shown(f));
				if (Known[i, 0] == "B:INI.big") result.Edition = at == 0 ? Program.T("deutsche Fassung", "German edition") : at > 0 ? Program.T("englische Fassung", "English edition") : "";
			} catch (Exception e) { result.Original.Add(Program.T("nicht lesbar: ", "not readable: ") + Shown(f) + " (" + e.Message + ")"); }
		}
		foreach (string d in new[] { Dir, Base }) {
			if (!Directory.Exists(d)) continue;
			foreach (string f in Directory.GetFiles(d, "*.big")) {
				string n = Path.GetFileNameWithoutExtension(f).ToLowerInvariant();
				if (KnownBigs.Contains(" " + n + " ")) continue;
				bool language = Array.Exists(Languages, delegate(string l) {
					return Array.Exists(new[] { "", "audio", "speech", "w3d", "textures", "window", "maps" }, delegate(string pre) { return n == pre + l || n == pre + l + "zh"; }); });
				if (!language) result.Original.Add(Program.T("gehört nicht zum Spiel (Mod?): ", "not part of the game (mod?): ") + Shown(f));
			}
		}
		// Loose files come before the archives. Data\INI and SkirmishScripts.scb are never read loose by this game, they do no harm.
		foreach (string sub in new[] { @"Data\Scripts", @"Art\W3D", "Maps" }) {
			string d = Path.Combine(Dir, sub), first = null; int count = 0;
			if (!Directory.Exists(d)) continue;
			string[] loose;
			try { loose = Directory.GetFiles(d, "*", SearchOption.AllDirectories); }
			catch (Exception e) { result.Original.Add(Program.T("nicht lesbar: ", "not readable: ") + Shown(d) + " (" + e.Message + ")"); continue; }
			foreach (string f in loose) {
				string x = Path.GetExtension(f).ToLowerInvariant(), n = Path.GetFileName(f).ToLowerInvariant();
				if (x != ".ini" && x != ".scb" && x != ".w3d" && x != ".map" || n == "skirmishscripts.scb" || sub == @"Data\Scripts" && (n == "multiplayerscripts.scb" || n == "scripts.ini")) continue;
				count++; if (first == null) first = Shown(f);
			}
			if (count > 0) result.Original.Add(Program.T("zusätzliche Dateien (Mod?): ", "additional files (mod?): ") + first + (count > 1 ? Program.T(" und " + (count - 1) + " weitere", " and " + (count - 1) + " more") : ""));
		}
	}
}

// ---------------------------------------------------------------------------------------------------------------- the installed game

static class Game {
	public const string ListFile = @"Setup\Files.txt", UninstallFile = @"Setup\Uninstall.exe", AppsKey = @"SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\ZHDefinitive";
#if UTF8GAME
	static readonly Encoding GameEncoding = new UTF8Encoding(false); // the program declares UTF-8 in its manifest
#else
	static readonly Encoding GameEncoding = Encoding.GetEncoding(0); // the program opens its files with the ANSI functions of Windows
#endif

	public static string DataDir() { return Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.MyDocuments), Program.Name); }
	public static string OwnDir() { return Path.GetDirectoryName(Path.GetDirectoryName(Assembly.GetExecutingAssembly().Location)); }
	static string LinkFile(bool desktop) { return Path.Combine(Environment.GetFolderPath(desktop ? Environment.SpecialFolder.DesktopDirectory : Environment.SpecialFolder.Programs), Program.Name + ".lnk"); }
	static string RegisteredDir() { using (RegistryKey key = Registry.CurrentUser.OpenSubKey(AppsKey)) return key == null ? null : key.GetValue("InstallLocation") as string; }
	static bool Same(string a, string b) { return a != null && b != null && string.Equals(a.TrimEnd('\\'), b.TrimEnd('\\'), StringComparison.OrdinalIgnoreCase); }

	public static string Hash(Stream s, Action<long> read) {
		using (var sha = new SHA256Cng()) {
			var buffer = new byte[1 << 20];
			for (int n; (n = s.Read(buffer, 0, buffer.Length)) > 0; ) { sha.TransformBlock(buffer, 0, n, null, 0); if (read != null) read(n); }
			sha.TransformFinalBlock(buffer, 0, 0);
			return Hex(sha.Hash);
		}
	}
	static string Hex(byte[] b) { return BitConverter.ToString(b).Replace("-", "").ToLowerInvariant(); }

	// The program can only use names that its character set has. Returns null for other ones.
	static string ForGame(string path) {
		if (GameEncoding.GetString(GameEncoding.GetBytes(path)) == path) return path;
		var s = new StringBuilder(1024);
		string shortPath = GetShortPathName(path, s, s.Capacity) > 0 ? s.ToString() : path;
		return GameEncoding.GetString(GameEncoding.GetBytes(shortPath)) == shortPath ? shortPath : null;
	}
	[DllImport("kernel32.dll", CharSet = CharSet.Unicode)] static extern uint GetShortPathName(string path, StringBuilder shortPath, int size);

	// A running program cannot be opened for writing.
	static bool InUse(string file) {
		for (int i = 0; i < 4; i++) {
			if (!File.Exists(file)) return false;
			try { using (new FileStream(file, FileMode.Open, FileAccess.ReadWrite, FileShare.None)) return false; }
			catch (UnauthorizedAccessException) { return false; } // write protected
			catch (IOException) { Thread.Sleep(150); }
		}
		return true;
	}

	static void CheckNotRunning(string dir) {
		if (InUse(Path.Combine(dir, Program.Exe))) throw new SetupError(Exit.Running, Program.T("ZH Definitive Edition läuft gerade. Bitte das Spiel beenden und es noch einmal versuchen.", "ZH Definitive Edition is running. Please close the game and try again."));
	}

	static void Delete(string file) {
		if (!File.Exists(file)) return;
		if ((File.GetAttributes(file) & FileAttributes.ReadOnly) != 0) File.SetAttributes(file, FileAttributes.Normal);
		File.Delete(file);
	}

	// Removes the folders of these files and the folder of the game itself, but only if they are empty.
	static void DeleteEmptyFolders(string dir, IEnumerable<string> files) {
		var folders = new List<string>();
		foreach (string f in files) for (string d = Path.GetDirectoryName(f); !string.IsNullOrEmpty(d); d = Path.GetDirectoryName(d)) if (!folders.Contains(d)) folders.Add(d);
		folders.Sort(delegate(string a, string b) { return b.Length - a.Length; });
		folders.Add("");
		foreach (string f in folders) { string d = Path.Combine(dir, f); if (Directory.Exists(d) && Directory.GetFileSystemEntries(d).Length == 0) try { Directory.Delete(d); } catch (IOException) { } }
	}

	// Checks the files of the installed game by SHA-256 and the original game against the tested version.
	public static CheckResult Check(string dir, Progress progress) {
		FileList list = FileList.Installed(dir);
		if (list == null) throw new SetupError(Exit.NotInstalled, Program.T("In diesem Ordner ist ZH Definitive Edition nicht installiert: ", "ZH Definitive Edition is not installed in this folder: ") + dir);
		var result = new CheckResult(); long total = 0, done = 0; Original original = null;
		foreach (string line in File.Exists(Path.Combine(dir, Program.Ini)) ? File.ReadAllLines(Path.Combine(dir, Program.Ini), GameEncoding) : new string[0])
			if (line.StartsWith("AssetPath=")) original = Original.At(line.Substring(10));
		foreach (Item i in list.Items) total += i.Size;
		if (original != null) total += original.CheckSize();
		Action<long> read = delegate(long n) { done += n; if (progress != null) progress(Program.T("Dateien werden geprüft …", "Checking files …"), (int)Math.Min(100, done * 100 / Math.Max(1, total))); };
		var actual = new List<Item>();
		foreach (Item i in list.Items) {
			string f = Path.Combine(dir, i.Path), hash = "";
			if (!File.Exists(f)) result.Own.Add(Program.T("fehlt: ", "missing: ") + i.Path);
			else try {
				using (Stream s = new FileStream(f, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete)) hash = Hash(s, read);
				if (hash != i.Hash) result.Own.Add(Program.T("verändert: ", "changed: ") + i.Path);
			} catch (IOException e) { result.Own.Add(Program.T("nicht lesbar: ", "not readable: ") + i.Path + " (" + e.Message + ")"); }
			actual.Add(new Item { Kind = i.Kind, Hash = hash, Path = i.Path });
		}
		result.Count = list.Items.Count;
		result.Name = list.Version + "-" + FileList.NumberOf(actual);
		if (original == null) result.Original.Add(Program.T("Das Originalspiel wurde nicht gefunden. Bitte das Setup noch einmal ausführen.", "The original game was not found. Please run the setup again."));
		else original.Check(result, read);
		Program.Log("checked " + result.Count + " files in " + dir + ": " + result.Name + (result.Own.Count == 0 ? ", all correct" : "\r\n  " + string.Join("\r\n  ", result.Own)));
		Program.Log("original game " + (original == null ? "" : original.Dir) + " " + result.Edition + (result.Original.Count == 0 ? ": as tested" : "\r\n  " + string.Join("\r\n  ", result.Original)));
		return result;
	}

#if UNINSTALLER
	// Removes the files of the list and nothing else. data = folder of the saved games if these are to be deleted as well.
	// Returns what stays in the folder because it does not belong to the installation. DeleteSelf has to follow.
	public static List<string> Uninstall(string dir, string data, bool firewall) {
		FileList list = FileList.Installed(dir);
		if (list == null) throw new SetupError(Exit.NotInstalled, Program.T("In diesem Ordner ist ZH Definitive Edition nicht installiert: ", "ZH Definitive Edition is not installed in this folder: ") + dir);
		if (data != null && Path.GetFileName(data.TrimEnd('\\')) != Program.Name) throw new SetupError(Exit.Arguments, "/DATA: " + data);
		CheckNotRunning(dir);
		string exe = Path.Combine(dir, Program.Exe);
		if (firewall || Firewall.IsAdmin()) Firewall.Remove(exe);
		var files = new List<string> { Program.Ini };
		foreach (Item i in list.Items) if (i.Kind != 'U') files.Add(i.Path);
		foreach (string f in files) Delete(Path.Combine(dir, f));
		foreach (bool desktop in new[] { true, false }) if (File.Exists(LinkFile(desktop)) && Same(LinkTarget(LinkFile(desktop)), exe)) File.Delete(LinkFile(desktop));
		if (Same(RegisteredDir(), dir)) Registry.CurrentUser.DeleteSubKey(AppsKey, false);
		Delete(Path.Combine(dir, ListFile));
		DeleteEmptyFolders(dir, files);
		Program.Log("removed from " + dir);
		if (data != null && Directory.Exists(data)) {
			Microsoft.VisualBasic.FileIO.FileSystem.DeleteDirectory(data, Microsoft.VisualBasic.FileIO.UIOption.OnlyErrorDialogs, Microsoft.VisualBasic.FileIO.RecycleOption.SendToRecycleBin);
			Program.Log("moved to the recycle bin: " + data);
		}
		var kept = new List<string>();
		foreach (string f in Directory.GetFiles(dir, "*", SearchOption.AllDirectories)) if (!Same(f, Path.Combine(dir, UninstallFile))) kept.Add(f.Substring(dir.Length + 1));
		if (kept.Count > 0) Program.Log("not part of the installation, stays: " + string.Join(", ", kept));
		return kept;
	}

	// A program cannot delete itself while it runs. The command line of Windows does it as soon as this program has ended.
	public static void DeleteSelf(string dir) {
		var p = new ProcessStartInfo(Path.Combine(Environment.SystemDirectory, "cmd.exe"),
			"/d /s /c \"(for /l %i in (1,1,60) do @if exist \"%ZHDEFINITIVE_DIR%\\Setup\\Uninstall.exe\" (del /f /q \"%ZHDEFINITIVE_DIR%\\Setup\\Uninstall.exe\" 2>nul & ping -n 2 127.0.0.1 >nul)) & rmdir \"%ZHDEFINITIVE_DIR%\\Setup\" & rmdir \"%ZHDEFINITIVE_DIR%\"\"")
			{ UseShellExecute = false, CreateNoWindow = true, WorkingDirectory = Path.GetTempPath() };
		p.EnvironmentVariables["ZHDEFINITIVE_DIR"] = dir;
		Process.Start(p);
	}

	static string LinkTarget(string file) {
		dynamic shell = Activator.CreateInstance(Type.GetTypeFromProgID("WScript.Shell"));
		return shell.CreateShortcut(file).TargetPath;
	}
#else
	static FileList payload;
	public static FileList Payload {
		get {
			if (payload == null) using (Stream s = Assembly.GetExecutingAssembly().GetManifestResourceStream("Files.txt")) payload = FileList.Read(s);
			return payload;
		}
	}

	// Where the game is installed for this user, null if it is not.
	public static string InstalledDir() {
		string dir = RegisteredDir();
		return dir != null && File.Exists(Path.Combine(dir, ListFile)) ? dir : null;
	}
	public static string TargetDir(string wanted) {
		if (string.IsNullOrEmpty(wanted)) wanted = InstalledDir() ?? Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "Programs", Program.Name);
		try { wanted = Path.GetFullPath(wanted.Trim()); return wanted.Length > 3 ? wanted.TrimEnd('\\') : wanted; }
		catch (Exception) { throw new SetupError(Exit.Folder, Program.T("Kein gültiger Ordner: ", "Not a valid folder: ") + wanted); }
	}

	// Why this folder cannot be used, null if it can. Looks only, changes nothing.
	public static string FolderProblem(string dir, Original original) {
		if (dir.Length <= 3 || dir.Length > 180) return Program.T("Bitte einen eigenen Ordner für das Spiel wählen.", "Please choose a folder of its own for the game.");
		if (ForGame(dir) != dir) return Program.T("Der Name des Ordners enthält Zeichen, mit denen das Spiel nicht umgehen kann. Bitte einen anderen Ordner wählen.", "The name of the folder contains characters that the game cannot handle. Please choose another folder.");
		if (original != null) foreach (string o in new[] { original.Dir, original.Base })
			if ((dir + "\\").StartsWith(o + "\\", StringComparison.OrdinalIgnoreCase)) return Program.T("Das ist der Ordner des Originalspiels. Es soll unverändert bleiben, bitte einen anderen Ordner wählen.", "This is the folder of the original game. It has to stay unchanged, please choose another folder.");
		if (File.Exists(dir)) return Program.T("Das ist eine Datei, kein Ordner.", "This is a file, not a folder.");
		if (Directory.Exists(dir) && Directory.GetFileSystemEntries(dir).Length > 0 && !File.Exists(Path.Combine(dir, Program.Exe)) && !File.Exists(Path.Combine(dir, ListFile)))
			return Program.T("Dieser Ordner enthält schon andere Dateien. Bitte einen leeren oder neuen Ordner wählen.", "This folder already contains other files. Please choose an empty or new folder.");
		return null;
	}

	static bool WindowsHasRuntime() {
		Version needed = new Version(Payload.Runtime + ".0");
		foreach (Item i in Payload.Items) if (i.Kind == 'R') {
			string f = Path.Combine(Environment.SystemDirectory, i.Path); if (!File.Exists(f)) return false;
			FileVersionInfo v = FileVersionInfo.GetVersionInfo(f);
			if (new Version(v.FileMajorPart, v.FileMinorPart, v.FileBuildPart, 0) < needed) return false;
		}
		return true;
	}

	static bool IsInstalled(Item item, string file, Action<long> read) {
		if (!File.Exists(file) || new FileInfo(file).Length != item.Size) return false;
		try { using (Stream s = File.OpenRead(file)) return Hash(s, read) == item.Hash; } catch (IOException) { return false; }
	}

	static void Extract(Item item, string target, Action<long> read) {
		string hash = "";
		Directory.CreateDirectory(Path.GetDirectoryName(target));
		using (FileStream f = File.Create(target)) using (var sha = new SHA256Cng()) {
			Action<byte[], int> write = delegate(byte[] data, int n) { f.Write(data, 0, n); sha.TransformBlock(data, 0, n, null, 0); read(n); };
			try {
				if (Data.Has(item.Path)) Data.Extract(item.Path, write);
				else using (Stream packed = Assembly.GetExecutingAssembly().GetManifestResourceStream(item.Path)) using (var zip = new GZipStream(packed, CompressionMode.Decompress)) {
					var buffer = new byte[1 << 20];
					for (int n; (n = zip.Read(buffer, 0, buffer.Length)) > 0; ) write(buffer, n);
				}
			} catch (InvalidDataException) { } // the hash is wrong then
			sha.TransformFinalBlock(new byte[0], 0, 0); hash = Hex(sha.Hash);
		}
		if (hash != item.Hash) throw new SetupError(Exit.Damaged, Program.T("Das Setup ist beschädigt. Bitte neu kopieren oder herunterladen: ", "The setup is damaged. Please copy or download it again: ") + (Data.Has(item.Path) ? string.Join(", ", Data.FilesOf(new[] { item })) : Path.GetFileName(Application.ExecutablePath)));
	}

	public static CheckResult Install(Options o, Original original, string dir, Progress progress) {
		if (!Environment.Is64BitOperatingSystem || Environment.OSVersion.Version.Major < 10) throw new SetupError(Exit.Windows, Program.T("Das Spiel braucht Windows 10 oder neuer mit 64 Bit.", "The game needs Windows 10 or later with 64 bit."));
		if (original == null) throw new SetupError(Exit.NoOriginal, Program.T("Zero Hour wurde nicht gefunden. Das Originalspiel muss auf diesem Computer installiert sein.", "Zero Hour was not found. The original game has to be installed on this computer."));
		List<string> missing = original.Missing();
		if (missing.Count > 0) throw new SetupError(Exit.NoOriginal, Program.T("Das Originalspiel ist nicht vollständig:\r\n", "The original game is not complete:\r\n") + original.Dir + "\r\n\r\n" + string.Join("\r\n", missing) + "\r\n\r\n" + Program.T("In der EA App oder in Steam das Spiel reparieren lassen, dann das Setup noch einmal starten.", "Let the EA App or Steam repair the game, then start the setup again."));
		string problem = FolderProblem(dir, original); if (problem != null) throw new SetupError(Exit.Folder, problem + "\r\n" + dir);
		string gamePath = ForGame(original.Dir), basePath = ForGame(original.Base);
		if (gamePath == null || basePath == null) throw new SetupError(Exit.NoOriginal, Program.T("Der Ordner des Originalspiels enthält Zeichen, mit denen das Spiel nicht umgehen kann:\r\n", "The folder of the original game contains characters that the game cannot handle:\r\n") + original.Dir);
		CheckNotRunning(dir);

		FileList before = FileList.Installed(dir); bool runtime = o.Runtime || !WindowsHasRuntime();
		var list = new FileList { Version = Payload.Version, Number = Payload.Number, Runtime = Payload.Runtime }; long size = 0, total = 0, done = 0, packs = 0;
		foreach (Item i in Payload.Items) if (i.Kind != 'R' || runtime) { list.Items.Add(i); size += i.Size; if (i.Kind == 'P') packs += i.Size; }
		Program.Log("installing " + list.Name + " to " + dir + (before != null ? ", replaces " + before.Name : "") + ", original game " + original.Dir + " and " + original.Base + (runtime ? ", with" : ", without") + " Visual C++ runtime");
		// Packs that are already there and correct stay as they are. An update takes only the time and the data files of what has changed.
		var wanted = new List<Item>();
		Action<long> compared = delegate(long n) { done += n; if (progress != null) progress(Program.T("Vorhandene Dateien werden verglichen …", "Comparing the present files …"), (int)Math.Min(100, done * 100 / packs)); };
		foreach (Item i in list.Items) if (i.Kind != 'P' || !IsInstalled(i, Path.Combine(dir, i.Path), compared)) { wanted.Add(i); total += i.Size; }
		done = 0;
		Program.Log("installing " + wanted.Count + " of " + list.Items.Count + " files, " + (total >> 20) + " MB");
		List<string> gone = Data.Missing(wanted);
		if (gone.Count > 0) throw new SetupError(Exit.DataMissing, Data.Explain(gone));
		try { if (new DriveInfo(Path.GetPathRoot(dir)).AvailableFreeSpace < total + (50 << 20)) throw new SetupError(Exit.Folder, Program.T("Auf dem Laufwerk ist nicht genug Platz. Nötig: ", "Not enough space on the drive. Needed: ") + Program.Megabytes(total + (50 << 20))); } catch (ArgumentException) { } // network folder

		// First everything is unpacked next to the present files. Only when all is there and correct, the files are exchanged. If that
		// fails, the old ones are put back. So there is never a mixture of two versions.
		var names = new List<string>(); foreach (Item i in wanted) names.Add(i.Path);
		var exchanged = new List<string>();
		try {
			Action<long> read = delegate(long n) { done += n; if (progress != null) progress(Program.T("Dateien werden kopiert …", "Copying files …"), (int)Math.Min(100, done * 100 / total)); };
			foreach (Item i in wanted) Extract(i, Path.Combine(dir, i.Path) + ".new", read);
			foreach (string n in names) if (InUse(Path.Combine(dir, n))) throw new SetupError(Exit.Running, Program.T("Diese Datei wird gerade benutzt: ", "This file is in use: ") + n);
			foreach (string n in names) {
				string f = Path.Combine(dir, n);
				Delete(f + ".old"); exchanged.Add(f);
				if (File.Exists(f)) File.Move(f, f + ".old");
				File.Move(f + ".new", f);
			}
		} catch (Exception e) {
			Program.Log("undoing: " + e.Message);
			foreach (string f in exchanged) try { if (!File.Exists(f + ".new")) Delete(f); if (File.Exists(f + ".old")) File.Move(f + ".old", f); } catch (Exception x) { Program.Log(f + ": " + x.Message); }
			foreach (string n in names) try { Delete(Path.Combine(dir, n) + ".new"); } catch (Exception) { }
			if (Directory.Exists(dir)) DeleteEmptyFolders(dir, names);
			if (e is UnauthorizedAccessException) throw new SetupError(Exit.Folder, Program.T("In diesen Ordner darf nicht geschrieben werden. Bitte einen anderen Ordner wählen.\r\n", "Writing to this folder is not allowed. Please choose another folder.\r\n") + dir);
			throw;
		}
		foreach (string f in exchanged) Delete(f + ".old");
		if (before != null) foreach (Item i in before.Items) {
			if (list.Items.Exists(delegate(Item x) { return string.Equals(x.Path, i.Path, StringComparison.OrdinalIgnoreCase); }) || !File.Exists(Path.Combine(dir, i.Path))) continue;
			if (i.Kind == 'P' && packs == 0) list.Items.Add(i); // they stay when a setup with the program only follows
			else { Program.Log("no longer needed: " + i.Path); Delete(Path.Combine(dir, i.Path)); }
		}
		File.WriteAllBytes(Path.Combine(dir, Program.Ini), GameEncoding.GetBytes("[Paths]\r\nAssetPath=" + gamePath + "\r\nGeneralsAssetPath=" + basePath + "\r\n"));
		list.Write(Path.Combine(dir, ListFile));

		string exe = Path.Combine(dir, Program.Exe);
		if (o.Links) foreach (bool desktop in new[] { false, true }) if (!desktop || o.Desktop) try { MakeLink(LinkFile(desktop), exe); } catch (Exception e) { Program.Log("shortcut: " + e.Message); }
		if (o.Registry) using (RegistryKey key = Registry.CurrentUser.CreateSubKey(AppsKey)) {
			string un = "\"" + Path.Combine(dir, UninstallFile) + "\"";
			key.SetValue("DisplayName", Program.Name); key.SetValue("DisplayVersion", list.Name); key.SetValue("DisplayIcon", exe);
			key.SetValue("Publisher", Program.T("Inoffiziell, nicht von EA", "Unofficial, not made by EA"));
			key.SetValue("InstallLocation", dir); key.SetValue("InstallDate", DateTime.Now.ToString("yyyyMMdd", CultureInfo.InvariantCulture));
			key.SetValue("EstimatedSize", (int)(size >> 10)); key.SetValue("NoRepair", 1);
			key.SetValue("UninstallString", un); key.SetValue("QuietUninstallString", un + " /S"); key.SetValue("ModifyPath", un + " /CHECK");
		}
		CheckResult result = Check(dir, progress);
		if (result.Own.Count > 0 || result.Name != list.Name) throw new SetupError(Exit.Damaged, Program.T("Nach dem Kopieren stimmen Dateien nicht:\r\n", "Files are wrong after copying:\r\n") + string.Join("\r\n", result.Own));
		return result;
	}

	static void MakeLink(string file, string target) {
		dynamic shell = Activator.CreateInstance(Type.GetTypeFromProgID("WScript.Shell"));
		dynamic link = shell.CreateShortcut(file);
		link.TargetPath = target; link.WorkingDirectory = Path.GetDirectoryName(target); link.Description = Program.Name;
		link.Save();
	}
#endif
}

#if !UNINSTALLER
// ---------------------------------------------------------------------------------------------------------------- data files

// Windows does not start programs of more than 4 GB, so the large packs lie in files next to the setup. setup.ps1 makes them with Pack.cs:
// blocks of 64 MB, packed with LZMS, which is part of Windows. The list of the blocks is in the setup, so old and new files cannot be mixed.
static class Data {
	class Block { public int Part, Packed, Raw; public long Offset; }

	static readonly List<KeyValuePair<string, long>> parts = new List<KeyValuePair<string, long>>();
	static readonly Dictionary<string, List<Block>> files = new Dictionary<string, List<Block>>();

	static Data() {
		using (Stream s = Assembly.GetExecutingAssembly().GetManifestResourceStream("Data.txt")) using (var reader = new StreamReader(s, Encoding.UTF8)) {
			List<Block> blocks = null;
			for (string line; (line = reader.ReadLine()) != null; ) {
				string[] p = line.Split(new[] { ' ' }, line.StartsWith("part ") ? 3 : line.StartsWith("file ") ? 2 : 5);
				if (p[0] == "part") parts.Add(new KeyValuePair<string, long>(p[2], long.Parse(p[1], CultureInfo.InvariantCulture)));
				else if (p[0] == "file") files.Add(p[1], blocks = new List<Block>());
				else if (p[0] == "block") blocks.Add(new Block { Part = int.Parse(p[1], CultureInfo.InvariantCulture), Offset = long.Parse(p[2], CultureInfo.InvariantCulture), Packed = int.Parse(p[3], CultureInfo.InvariantCulture), Raw = int.Parse(p[4], CultureInfo.InvariantCulture) });
			}
		}
	}

	public static bool Has(string path) { return files.ContainsKey(path); }

	static string PathOf(int part) { return Path.Combine(Path.GetDirectoryName(Application.ExecutablePath), parts[part].Key); }

	// The data files with these files of the game
	public static List<string> FilesOf(IEnumerable<Item> items) {
		var names = new List<string>();
		foreach (Item i in items) if (Has(i.Path)) foreach (Block b in files[i.Path]) if (!names.Contains(parts[b.Part].Key)) names.Add(parts[b.Part].Key);
		return names;
	}

	// Those of them that are not next to the setup or not complete
	public static List<string> Missing(IEnumerable<Item> items) {
		return FilesOf(items).FindAll(delegate(string name) {
			int part = parts.FindIndex(delegate(KeyValuePair<string, long> p) { return p.Key == name; }); var file = new FileInfo(PathOf(part));
			return !file.Exists || file.Length != parts[part].Value;
		});
	}

	public static string ShortNames(List<string> names) { return Program.T("Teil\u00A0", "part\u00A0") + string.Join(", ", names.ConvertAll(delegate(string n) { return n.Substring(n.LastIndexOf('-') + 1).Replace(".bin", ""); })); }

	public static string Explain(List<string> missing) {
		return Program.T("Diese Dateien gehören in denselben Ordner wie das Setup. Sie fehlen oder sind nicht vollständig heruntergeladen:\r\n", "These files belong into the same folder as the setup. They are missing or not completely downloaded:\r\n") + string.Join("\r\n", missing);
	}

	[DllImport("cabinet.dll", SetLastError = true)] static extern bool CreateDecompressor(uint algorithm, IntPtr allocation, out IntPtr handle);
	[DllImport("cabinet.dll", SetLastError = true)] static extern bool Decompress(IntPtr handle, byte[] packed, IntPtr packedSize, byte[] raw, IntPtr rawSize, out IntPtr size);
	[DllImport("cabinet.dll")] static extern bool CloseDecompressor(IntPtr handle);

	static byte[] Unpack(Block b) {
		var packed = new byte[b.Packed]; var raw = new byte[b.Raw];
		using (var f = new FileStream(PathOf(b.Part), FileMode.Open, FileAccess.Read, FileShare.Read)) {
			f.Position = b.Offset;
			for (int at = 0, n; at < packed.Length; at += n) if ((n = f.Read(packed, at, packed.Length - at)) == 0) throw new InvalidDataException();
		}
		IntPtr handle, size;
		if (!CreateDecompressor(5, IntPtr.Zero, out handle)) throw new Win32Exception();
		try { if (!Decompress(handle, packed, (IntPtr)packed.Length, raw, (IntPtr)raw.Length, out size) || (long)size != raw.Length) throw new InvalidDataException(); }
		finally { CloseDecompressor(handle); }
		return raw;
	}

	// Several blocks are unpacked at the same time and written in their order
	public static void Extract(string path, Action<byte[], int> write) {
		var waiting = new Queue<Task<byte[]>>(); int threads = Math.Max(1, Math.Min(4, Environment.ProcessorCount - 1));
		try {
			foreach (Block b in files[path]) {
				Block block = b;
				if (waiting.Count == threads) { byte[] raw = waiting.Dequeue().GetAwaiter().GetResult(); write(raw, raw.Length); }
				waiting.Enqueue(Task.Run(delegate { return Unpack(block); }));
			}
			while (waiting.Count > 0) { byte[] raw = waiting.Dequeue().GetAwaiter().GetResult(); write(raw, raw.Length); }
		} finally {
			foreach (Task<byte[]> t in waiting) try { t.Wait(); } catch (AggregateException) { } // after an error none of them may still read
		}
	}
}
#endif

// ---------------------------------------------------------------------------------------------------------------- firewall

// The rule that lets the other players in the network reach the game. This is the only step that needs administrator rights. It is
// done by netsh, a program of Windows, so that Windows asks for a program that everybody can check and nothing else runs as administrator.
static class Firewall {
	public static bool IsAdmin() { using (WindowsIdentity id = WindowsIdentity.GetCurrent()) return new WindowsPrincipal(id).IsInRole(WindowsBuiltInRole.Administrator); }

	// Reads the present rules, which needs no special rights.
	public static void State(string exe, out bool allowed, out bool blocked, out bool any) {
		allowed = blocked = any = false;
		try {
			dynamic policy = Activator.CreateInstance(Type.GetTypeFromProgID("HNetCfg.FwPolicy2"));
			foreach (dynamic rule in policy.Rules) {
				string app = rule.ApplicationName;
				if (string.IsNullOrEmpty(app) || !string.Equals(Environment.ExpandEnvironmentVariables(app), exe, StringComparison.OrdinalIgnoreCase)) continue;
				any = true;
				if (!(bool)rule.Enabled || (int)rule.Direction != 1 || (int)rule.Protocol != 17 && (int)rule.Protocol != 256) continue;
				if ((int)rule.Action == 0) blocked = true;
				else if (((int)rule.Profiles & 6) == 6 && (rule.LocalPorts == null || rule.LocalPorts == "*")) allowed = true; // private and public networks
			}
		} catch (Exception e) { Program.Log("firewall rules cannot be read: " + e.Message); }
	}

	public static bool Allow(string exe) {
		bool allowed, blocked, any; State(exe, out allowed, out blocked, out any);
		if (allowed && !blocked) { Program.Log("firewall: already allowed"); return true; }
		// Refusing the question of Windows in an earlier game leaves rules that forbid. They would win.
		if (blocked && !Netsh("delete rule name=all dir=in program=\"" + exe + "\"")) return false;
		return Netsh("add rule name=\"" + Program.Name + "\" dir=in action=allow protocol=UDP program=\"" + exe + "\" profile=any");
	}

	public static bool Remove(string exe) {
		bool allowed, blocked, any; State(exe, out allowed, out blocked, out any);
		return !any || Netsh("delete rule name=all program=\"" + exe + "\"");
	}

	static bool Netsh(string rule) {
		try {
			var start = new ProcessStartInfo(Path.Combine(Environment.SystemDirectory, "netsh.exe"), "advfirewall firewall " + rule) { UseShellExecute = true, WindowStyle = ProcessWindowStyle.Hidden };
			if (!IsAdmin()) start.Verb = "runas";
			using (Process p = Process.Start(start)) {
				bool ok = p.WaitForExit(30000) && p.ExitCode == 0;
				Program.Log("firewall: " + (ok ? "done: " : "failed: ") + rule);
				return ok;
			}
		} catch (Win32Exception e) { Program.Log("firewall: not allowed by the user (" + e.Message + ")"); return false; }
	}
}

// ---------------------------------------------------------------------------------------------------------------- window

class SetupWindow : Form {
	public int Code = Exit.Cancelled;
	const int W = 720, H = 560, Banner = 180, Left0 = 32, Wide = W - 2 * Left0;
	static readonly Color Ink = Color.FromArgb(28, 36, 52), Quiet = Color.FromArgb(92, 102, 120), Accent = Color.FromArgb(32, 72, 140), Pale = Color.FromArgb(238, 243, 250), Warn = Color.FromArgb(160, 72, 0);
	readonly Options options;
	readonly Panel page = new Panel(), bar = new Panel();
	readonly Button main = new Button(), side = new Button();
	readonly Label note = new Label();
	readonly ToolTip tip = new ToolTip();
	Action onMain, onSide;
	Image banner;
	bool busy;

	static string T(string german, string english) { return Program.T(german, english); }

	public SetupWindow(Options o) {
		options = o;
		SuspendLayout();
		AutoScaleDimensions = new SizeF(96, 96); AutoScaleMode = AutoScaleMode.Dpi;
		Font = new Font("Segoe UI", 9.5f); BackColor = Color.White; ForeColor = Ink;
		ClientSize = new Size(W, H); FormBorderStyle = FormBorderStyle.FixedSingle; MaximizeBox = false; StartPosition = FormStartPosition.CenterScreen;
		Text = Program.Name;
		try { Icon = Icon.ExtractAssociatedIcon(Assembly.GetExecutingAssembly().Location); } catch (Exception) { }
		page.SetBounds(0, Banner, W, H - Banner - 56);
		bar.SetBounds(0, H - 56, W, 56); bar.BackColor = Pale;
		note.SetBounds(Left0, 19, 300, 20); note.ForeColor = Quiet;
		foreach (Button b in new[] { main, side }) { b.FlatStyle = FlatStyle.System; b.Size = new Size(150, 32); bar.Controls.Add(b); }
		main.Location = new Point(W - Left0 - 150, 12); side.Location = new Point(W - Left0 - 310, 12);
		main.Click += delegate { onMain(); }; side.Click += delegate { onSide(); };
		bar.Controls.Add(note); Controls.Add(page); Controls.Add(bar);
		LoadBanner();
		ResumeLayout(false); PerformLayout();
		Load += delegate { FirstPage(); };
	}

	// The start picture of the game. The setup carries it, the uninstaller takes it from the installed folder.
	void LoadBanner() {
		try {
			var memory = new MemoryStream();
#if UNINSTALLER
			byte[] file = File.ReadAllBytes(Path.Combine(options.Dir ?? Game.OwnDir(), "Splash.bmp")); memory.Write(file, 0, file.Length);
#else
			using (Stream packed = Assembly.GetExecutingAssembly().GetManifestResourceStream("Splash.bmp")) using (var zip = new GZipStream(packed, CompressionMode.Decompress)) zip.CopyTo(memory);
#endif
			memory.Position = 0; banner = Image.FromStream(memory);
		} catch (Exception e) { Program.Log("no picture: " + e.Message); }
	}

	protected override void OnPaintBackground(PaintEventArgs e) {
		base.OnPaintBackground(e);
		var place = new Rectangle(0, 0, ClientSize.Width, page.Top);
		using (var back = new SolidBrush(Color.FromArgb(8, 20, 38))) e.Graphics.FillRectangle(back, place);
		if (banner == null) return;
		e.Graphics.InterpolationMode = InterpolationMode.HighQualityBicubic; e.Graphics.PixelOffsetMode = PixelOffsetMode.HighQuality;
		float high = (float)banner.Width * place.Height / place.Width; // the middle of the picture with the name of the game
		e.Graphics.DrawImage(banner, place, new RectangleF(0, (banner.Height - high) / 2 - 8, banner.Width, high), GraphicsUnit.Pixel);
	}

	protected override void OnFormClosing(FormClosingEventArgs e) {
		if (busy && e.CloseReason == CloseReason.UserClosing) e.Cancel = true;
		base.OnFormClosing(e);
	}

	// ---- parts of a page. All positions are for 96 dpi, Windows scales the first page, later ones are scaled here.
	void NewPage(string mainText, Action mainAction, string sideText, Action sideAction) {
		foreach (Control c in new List<Control>(Cast(page.Controls))) c.Dispose();
		page.Controls.Clear();
		main.Text = mainText ?? ""; main.Visible = mainText != null; main.Enabled = true; onMain = mainAction;
		side.Text = sideText ?? ""; side.Visible = sideText != null; onSide = sideAction;
		AcceptButton = mainText == null ? null : main;
		ActiveControl = mainText == null ? null : main;
	}
	static IEnumerable<Control> Cast(Control.ControlCollection list) { foreach (Control c in list) yield return c; }

	int Px(int v) { return (int)Math.Round(v * CurrentAutoScaleDimensions.Width / 96f); }
	C Put<C>(C c, int x, int y, int w, int h) where C : Control { c.SetBounds(Px(x), Px(y), Px(w), Px(h)); page.Controls.Add(c); return c; }
	Label Write(string text, int y, int h) { return Put(new Label { Text = text, UseMnemonic = false }, Left0, y, Wide, h); }
	Label Title(string text) { Label l = Write(text, 16, 30); l.Font = new Font("Segoe UI Semibold", 14f); l.ForeColor = Accent; return l; }
	TextBox List(IEnumerable<string> lines, int y, int h) {
		var t = new TextBox { Multiline = true, ReadOnly = true, ScrollBars = ScrollBars.Vertical, BackColor = Color.White, ForeColor = Ink, Text = string.Join("\r\n", lines), WordWrap = true };
		return Put(t, Left0, y, Wide, h);
	}

	// Runs a longer step beside the window and shows how far it is.
	void Work(string title, Func<Progress, object> step, Action<object> then) {
		NewPage(null, null, null, null); Title(title);
		Label what = Write(T("Einen Moment …", "One moment …"), 66, 22); what.ForeColor = Quiet;
		var gauge = Put(new ProgressBar { Maximum = 100 }, Left0, 94, Wide, 14);
		busy = true; int last = -1; string lastText = null;
		var thread = new Thread(delegate() {
			object result = null; Exception error = null;
			try {
				result = step(delegate(string text, int percent) {
					if (percent == last && text == lastText) return;
					last = percent; lastText = text;
					BeginInvoke((Action)delegate { if (what.IsDisposed) return; what.Text = text; gauge.Value = percent; });
				});
			} catch (Exception e) { error = e; }
			BeginInvoke((Action)delegate { busy = false; if (error != null) Failed(error); else then(result); });
		}) { IsBackground = true };
		thread.SetApartmentState(ApartmentState.STA); // for the shortcuts
		thread.Start();
	}

	void Failed(Exception e) {
		var known = e as SetupError; Code = known != null ? known.Code : Exit.Failed;
		Program.Log(known != null ? known.Message : e.ToString());
		NewPage(T("Schließen", "Close"), Close, T("Zurück", "Back"), FirstPage);
		Title(T("Das hat nicht geklappt", "That did not work"));
		List(new[] { e.Message.Replace("\r\n", "\n").Replace("\n", "\r\n") }, 60, 190);
		Write(T("Protokoll: ", "Log: ") + Program.LogFile, 262, 36).ForeColor = Quiet;
	}

	// Large and calm: the number that everybody compares.
	void ShowNumber(string name, int y) {
		var box = Put(new Panel { BackColor = Pale }, Left0, y, Wide, 62);
		box.Controls.Add(new Label { Text = T("Versionsnummer", "Version number"), ForeColor = Quiet, Bounds = new Rectangle(Px(14), Px(6), Px(210), Px(20)) });
		box.Controls.Add(new Label { Text = name, ForeColor = Accent, Font = new Font("Segoe UI Semibold", 16f), Bounds = new Rectangle(Px(11), Px(24), Px(215), Px(34)) });
		box.Controls.Add(new Label { Text = T("Bei allen Mitspielern muss dieselbe Nummer stehen. Man findet sie auch im Spiel unter „Optionen“ und in Windows unter „Apps“.", "All players need the same number. It is also shown in the game under “Options” and in Windows under “Apps”."), Bounds = new Rectangle(Px(232), Px(12), Px(412), Px(42)) });
	}

	// Result of the check: one calm line if all is well, otherwise a list.
	void ShowCheck(CheckResult r, int y) {
		Write(r.Own.Count == 0 ? T("✓  Alle " + r.Count + " Dateien des Spiels geprüft (SHA-256), alles in Ordnung.", "✓  All " + r.Count + " files of the game checked (SHA-256), everything is fine.") : T("Dateien des Spiels stimmen nicht. Bitte das Setup noch einmal ausführen.", "Files of the game are wrong. Please run the setup again."), y, 20).ForeColor = r.Own.Count == 0 ? Ink : Warn;
		if (r.Original.Count == 0) Write(T("✓  Originalspiel geprüft (", "✓  Original game checked (") + r.Edition + T("), alles in Ordnung.", "), everything is fine."), y + 22, 20);
		else Write(T("Das Originalspiel ist anders als bei der getesteten Fassung. Partien im LAN können dadurch auseinanderlaufen. Andere Mods entfernen und das Spiel in der EA App oder in Steam reparieren lassen.", "The original game differs from the tested version. Games in the network may run out of sync. Remove other mods and let the EA App or Steam repair the game."), y + 22, 38).ForeColor = Warn;
		if (r.Own.Count + r.Original.Count > 0) { var all = new List<string>(r.Own); all.AddRange(r.Original); List(all, y + 62, 58); }
	}

	static string Unofficial { get { return T("Veränderte Fassung des Spiels, nicht von EA hergestellt und nicht von EA unterstützt.", "Modified version of the game, not made by EA and not supported by EA."); } }
	static string NeedsOriginal { get { return T(" Das Originalspiel ist nötig.", " The original game is needed."); } }

#if UNINSTALLER
	string Dir { get { return options.Dir != null ? Path.GetFullPath(options.Dir) : Game.OwnDir(); } }

	void FirstPage() {
		note.Text = "";
		if (options.Check) { StartCheck(); return; }
		string exe = Path.Combine(Dir, Program.Exe), data = Game.DataDir(); bool allowed, blocked, any;
		NewPage(T("Entfernen", "Remove"), null, T("Abbrechen", "Cancel"), Close);
		Title(T("ZH Definitive Edition entfernen", "Remove ZH Definitive Edition"));
		Write(T("Entfernt werden nur die Dateien, die das Setup angelegt hat. Das Originalspiel bleibt, wie es ist.", "Only the files made by the setup are removed. The original game stays as it is."), 56, 22);
		Write(Dir, 80, 22).ForeColor = Quiet;
		var saves = Put(new CheckBox { Text = T("Auch Spielstände, Aufzeichnungen und Einstellungen löschen (kommen in den Papierkorb)", "Also delete saved games, replays and settings (they go to the recycle bin)"), Enabled = Directory.Exists(data) }, Left0, 118, Wide, 24);
		Label where = Write(data, 142, 22); where.ForeColor = Quiet; where.Left += Px(18);
		Firewall.State(exe, out allowed, out blocked, out any);
		var rule = Put(new CheckBox { Text = T("Auch die Freigabe in der Firewall entfernen (Windows fragt dafür nach Administratorrechten)", "Also remove the firewall rule (Windows asks for administrator rights)"), Checked = any, Visible = any }, Left0, 176, Wide, 24);
		onMain = delegate {
			bool withSaves = saves.Checked, withRule = any && rule.Checked;
			Work(T("Wird entfernt", "Removing"), delegate(Progress p) { return Game.Uninstall(Dir, withSaves ? data : null, withRule); }, delegate(object kept) { Removed((List<string>)kept); });
		};
	}

	void Removed(List<string> kept) {
		Code = Exit.Ok;
		FormClosed += delegate { Game.DeleteSelf(Dir); };
		NewPage(T("Schließen", "Close"), Close, null, null);
		Title(T("ZH Definitive Edition ist entfernt", "ZH Definitive Edition has been removed"));
		bool allowed, blocked, any; Firewall.State(Path.Combine(Dir, Program.Exe), out allowed, out blocked, out any); string data = Game.DataDir();
		if (Directory.Exists(data)) Write(T("Spielstände und Einstellungen sind noch da: ", "Saved games and settings are still there: ") + data, 252, 22).ForeColor = Quiet;
		if (any) Write(T("Die Freigabe in der Firewall ist noch eingetragen. Sie gilt nur für das entfernte Programm.", "The firewall rule is still there. It is only for the removed program."), 276, 22).ForeColor = Quiet;
		if (kept.Count == 0) Write(T("Alle Dateien des Spiels sind entfernt.", "All files of the game are removed."), 56, 22);
		else { Write(T("Diese Dateien gehören nicht zur Installation und bleiben im Ordner:", "These files are not part of the installation and stay in the folder:"), 56, 22); List(kept, 84, 160); }
	}

	void StartCheck() {
		Work(T("Dateien prüfen", "Checking files"), delegate(Progress p) { return Game.Check(Dir, p); }, delegate(object o) {
			var r = (CheckResult)o; Code = r.Own.Count > 0 ? Exit.Damaged : r.Original.Count > 0 ? Exit.OriginalDiffers : Exit.Ok;
			NewPage(T("Schließen", "Close"), Close, T("Entfernen …", "Remove …"), delegate { options.Check = false; FirstPage(); });
			Title(T("Version und Dateien", "Version and files"));
			ShowNumber(r.Name, 58); ShowCheck(r, 136);
			Write(Unofficial, 290, 22).ForeColor = Quiet;
		});
	}
#else
	Original original;
	string dir;
	bool desktop = true;

	void FirstPage() {
		if (original == null) original = options.Game != null ? Original.At(options.Game) : Original.Find();
		if (dir == null) dir = Game.TargetDir(options.Dir);
		note.Text = "Version " + Game.Payload.Name;
		List<string> missing = original == null ? null : original.Missing(); string problem = Game.FolderProblem(dir, original);
		if (problem == null && FileList.Installed(dir) == null && Data.Missing(Game.Payload.Items).Count > 0) problem = T("Im Ordner des Setups fehlen Dateien oder sie sind nicht vollständig heruntergeladen: ", "Files are missing in the folder of the setup or not completely downloaded: ") + Data.ShortNames(Data.Missing(Game.Payload.Items));
		NewPage(T("Installieren", "Install"), Install, T("Abbrechen", "Cancel"), Close);
		main.Enabled = missing != null && missing.Count == 0 && problem == null;
		Title(T("ZH Definitive Edition installieren", "Install ZH Definitive Edition"));
		Write(T("Zero Hour mit neuen Modellen, 64 Bit und stabilen Partien im LAN. Alle Mitspieler installieren dieselbe Version.", "Zero Hour with new models, 64 bit and stable games in the local network. All players install the same version."), 52, 22);

		Heading(T("Originalspiel", "Original game"), 88);
		string found = original != null ? original.Dir : T("nicht gefunden", "not found");
		Choice(found, 110, delegate {
			string chosen = Choose(T("Ordner von Zero Hour auswählen (darin liegt INIZH.big)", "Choose the folder of Zero Hour (it contains INIZH.big)"), original == null ? "" : original.Dir); if (chosen == null) return;
			Original o = Original.At(chosen);
			if (o == null) MessageBox.Show(this, T("In diesem Ordner liegt kein Zero Hour:\r\n", "There is no Zero Hour in this folder:\r\n") + chosen, Program.Name, MessageBoxButtons.OK, MessageBoxIcon.Information); else original = o;
			FirstPage();
		});
		if (missing == null) Status(T("Zero Hour muss auf diesem Computer installiert sein. Bitte den Ordner auswählen.", "Zero Hour has to be installed on this computer. Please choose its folder."), 134, true);
		else if (missing.Count > 0) {
			string first = string.Join(", ", missing.GetRange(0, Math.Min(3, missing.Count))) + (missing.Count > 3 ? T(" und " + (missing.Count - 3) + " weitere", " and " + (missing.Count - 3) + " more") : "");
			Label l = Status(T("Bitte in der EA App oder in Steam reparieren lassen. Nicht in Ordnung – ", "Please let the EA App or Steam repair it. Not correct – ") + first, 134, true);
			tip.SetToolTip(l, string.Join("\r\n", missing));
		} else Status(T("✓  Gefunden und vollständig. Es wird nur gelesen und nicht verändert.", "✓  Found and complete. It is only read and never changed."), 134, false);

		Heading(T("Installieren nach", "Install to"), 173);
		Choice(dir, 195, delegate {
			string chosen = Choose(T("Ordner für ZH Definitive Edition auswählen", "Choose the folder for ZH Definitive Edition"), Directory.Exists(dir) ? dir : ""); if (chosen == null) return;
			bool ours = File.Exists(Path.Combine(chosen, Program.Exe)) || File.Exists(Path.Combine(chosen, Game.ListFile));
			dir = Game.TargetDir(ours || Directory.GetFileSystemEntries(chosen).Length == 0 && chosen.Length > 3 ? chosen : Path.Combine(chosen, Program.Name));
			FirstPage();
		});
		FileList before = problem != null ? null : FileList.Installed(dir); long size = 0; foreach (Item i in Game.Payload.Items) size += i.Size;
		if (problem != null) Status(problem, 219, true);
		else if (before != null) Status(T("Ersetzt die Version ", "Replaces version ") + before.Name + T(". Spielstände bleiben erhalten.", ". Saved games are kept."), 219, false);
		else Status(Program.Megabytes(size) + T(", ohne Administratorrechte.", ", no administrator rights needed."), 219, false);

		var link = Put(new CheckBox { Text = T("Verknüpfung auf dem Desktop", "Shortcut on the desktop"), Checked = desktop }, Left0, 260, Wide, 24); link.CheckedChanged += delegate { desktop = link.Checked; };
		Write(Unofficial + NeedsOriginal, 293, 22).ForeColor = Quiet;
	}

	void Heading(string text, int y) { Label l = Write(text, y, 20); l.Font = new Font("Segoe UI Semibold", 9.5f); l.Width = Px(Wide - 118); }
	Label Status(string text, int y, bool warn) { Label l = Write(text, y, 34); l.Width = Px(Wide - 118); l.ForeColor = warn ? Warn : Quiet; return l; }
	void Choice(string path, int y, Action change) {
		var l = Put(new Label { Text = path, UseMnemonic = false, AutoEllipsis = true }, Left0, y, Wide - 118, 22); tip.SetToolTip(l, path);
		var b = Put(new Button { Text = T("Ändern …", "Change …"), FlatStyle = FlatStyle.System }, W - Left0 - 104, y - 6, 104, 28); b.Click += delegate { change(); };
	}
	string Choose(string text, string start) {
		using (var d = new FolderBrowserDialog { Description = text, SelectedPath = start }) return d.ShowDialog(this) == DialogResult.OK ? d.SelectedPath : null;
	}

	void Install() {
		options.Desktop = desktop; string exe = Path.Combine(dir, Program.Exe); bool allowed = false, blocked = false, any;
		Work(T("Wird installiert", "Installing"), delegate(Progress p) {
			CheckResult r = Game.Install(options, original, dir, p); Firewall.State(exe, out allowed, out blocked, out any); return r;
		}, delegate(object r) { Done((CheckResult)r, allowed && !blocked); });
	}

	void Done(CheckResult r, bool allowed) {
		string exe = Path.Combine(dir, Program.Exe);
		Code = r.Original.Count > 0 ? Exit.OriginalDiffers : Exit.Ok;
		NewPage(T("Spiel starten", "Start the game"), delegate { Process.Start(new ProcessStartInfo(exe) { WorkingDirectory = dir }); Close(); }, T("Schließen", "Close"), Close);
		Title(T("ZH Definitive Edition ist installiert", "ZH Definitive Edition is installed"));
		ShowNumber(r.Name, 56); ShowCheck(r, 128);
		int y = r.Original.Count > 0 ? 254 : 186;
		if (allowed) { Write(T("✓  Die Windows-Firewall lässt das Spiel schon durch.", "✓  The Windows firewall already lets the game through."), y - (r.Original.Count > 0 ? 0 : 14), 20); return; }
		if (r.Original.Count == 0) Heading(T("Noch ein Schritt für das LAN", "One more step for the network"), y);
		Label why = Put(new Label { Text = r.Original.Count > 0 ? T("Für das LAN muss die Windows-Firewall das Spiel durchlassen. Nur dafür sind Administratorrechte nötig. Sonst fragt Windows beim ersten Spiel im Netz.", "For the network the Windows firewall has to let the game through. Only this needs administrator rights. Otherwise Windows asks at the first network game.")
			: T("Damit Mitspieler dieses Spiel erreichen, muss die Windows-Firewall es durchlassen. Nur für diese eine Regel fragt Windows nach Administratorrechten (Programm „netsh“ von Windows). Die Installation ist auch ohne sie fertig: Dann fragt Windows beim ersten Spiel im Netz selbst.", "The Windows firewall has to let the game through so that other players can reach it. Only for this one rule Windows asks for administrator rights (program “netsh” of Windows). The installation is complete without it: Windows then asks at the first network game.") },
			Left0, r.Original.Count > 0 ? y : y + 24, Wide - 190, 78);
		var allow = Put(new Button { Text = T("Firewall freigeben", "Allow in firewall"), FlatStyle = FlatStyle.System }, W - Left0 - 170, y + (r.Original.Count > 0 ? 4 : 28), 170, 32);
		SendMessage(allow.Handle, 0x160C, IntPtr.Zero, new IntPtr(1)); // the shield of Windows
		allow.Click += delegate {
			allow.Enabled = false; bool ok = Firewall.Allow(exe); allow.Visible = !ok; allow.Enabled = true; why.Width = ok ? Px(Wide) : why.Width;
			why.Text = ok ? T("✓  Die Windows-Firewall lässt das Spiel jetzt durch.", "✓  The Windows firewall now lets the game through.") : T("Die Regel wurde nicht angelegt. Das ist nicht schlimm: Windows fragt beim ersten Spiel im Netz, dort bitte „Zulassen“ wählen.", "The rule was not made. That is no problem: Windows asks at the first network game, please choose “Allow” there.");
		};
	}
	[DllImport("user32.dll")] static extern IntPtr SendMessage(IntPtr h, int message, IntPtr w, IntPtr l);
#endif
}
