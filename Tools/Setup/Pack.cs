// Packs the large packs of a version into the data files that lie next to the setup, used by setup.ps1. Setup.cs reads them (class Data).
// Blocks of 64 MB, each one packed with LZMS, which is part of Windows since version 8. Packed blocks are kept in the folder cache, so only
// what has changed since the last time takes long. Blocks that no setup has used for 30 days are deleted.
using System;
using System.Collections.Generic;
using System.IO;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Threading.Tasks;

public static class Packer {
	const int Block = 64 << 20; // the largest that LZMS knows
	const uint Lzms = 5;

	[DllImport("cabinet.dll", SetLastError = true)] static extern bool CreateCompressor(uint algorithm, IntPtr allocation, out IntPtr handle);
	[DllImport("cabinet.dll", SetLastError = true)] static extern bool SetCompressorInformation(IntPtr handle, int kind, ref uint value, IntPtr size);
	[DllImport("cabinet.dll", SetLastError = true)] static extern bool Compress(IntPtr handle, byte[] raw, IntPtr rawSize, byte[] packed, IntPtr packedSize, out IntPtr size);
	[DllImport("cabinet.dll")] static extern bool CloseCompressor(IntPtr handle);

	static byte[] PackBlock(byte[] raw) {
		if (!CreateCompressor(Lzms, IntPtr.Zero, out IntPtr handle)) throw new IOException("CreateCompressor: " + Marshal.GetLastWin32Error());
		try {
			uint size = Block;
			if (!SetCompressorInformation(handle, 1, ref size, (IntPtr)4)) throw new IOException("SetCompressorInformation: " + Marshal.GetLastWin32Error());
			var packed = new byte[raw.Length + (1 << 20)];
			if (!Compress(handle, raw, (IntPtr)raw.Length, packed, (IntPtr)packed.Length, out IntPtr length)) throw new IOException("Compress: " + Marshal.GetLastWin32Error());
			Array.Resize(ref packed, (int)length);
			return packed;
		} finally { CloseCompressor(handle); }
	}

	static (byte[], string) FromCache(byte[] raw, string cache, HashSet<string> used) {
		string hash = Convert.ToHexString(SHA256.HashData(raw)), file = Path.Combine(cache, hash + ".lzms");
		lock (used) used.Add(file);
		if (File.Exists(file)) { File.SetLastWriteTimeUtc(file, DateTime.UtcNow); return (File.ReadAllBytes(file), hash.ToLowerInvariant()); }
		byte[] packed = PackBlock(raw);
		string temporary = file + "." + Guid.NewGuid().ToString("N"); // never half a file under the right name
		File.WriteAllBytes(temporary, packed);
		File.Move(temporary, file, true);
		return (packed, hash.ToLowerInvariant());
	}

	// Returns the list for the setup: "part <size> <name>", "file <path>" and below it its
	// "block <part> <offset> <packed size> <size> <SHA-256 packed> <SHA-256>".
	public static string[] Pack(string[] files, string[] paths, string folder, string name, string cache, long partSize, int threads) {
		var parts = new List<string>(); var index = new List<string>(); var used = new HashSet<string>();
		var waiting = new Queue<(string Path, int Raw, Task<(byte[], string)> Packed)>();
		FileStream part = null; string last = null;
		void ClosePart() { if (part == null) return; parts.Add("part " + part.Length + " " + Path.GetFileName(part.Name)); part.Dispose(); part = null; }
		void Write() {
			var (path, raw, task) = waiting.Dequeue(); var (packed, hash) = task.GetAwaiter().GetResult();
			if (part != null && part.Length + packed.Length > partSize) ClosePart();
			part ??= File.Create(Path.Combine(folder, name + "-Data-" + (parts.Count + 1) + ".bin"));
			if (path != last) index.Add("file " + path);
			last = path;
			index.Add("block " + parts.Count + " " + part.Length + " " + packed.Length + " " + raw + " " + Convert.ToHexString(SHA256.HashData(packed)).ToLowerInvariant() + " " + hash);
			part.Write(packed, 0, packed.Length);
		}
		Directory.CreateDirectory(cache);
		for (int i = 0; files != null && i < files.Length; i++) using (FileStream f = File.OpenRead(files[i])) {
			while (f.Position < f.Length) {
				var raw = new byte[(int)Math.Min(Block, f.Length - f.Position)]; f.ReadExactly(raw, 0, raw.Length);
				if (waiting.Count >= threads) Write();
				waiting.Enqueue((paths[i], raw.Length, Task.Run(() => FromCache(raw, cache, used))));
			}
		}
		while (waiting.Count > 0) Write();
		ClosePart();
		foreach (string f in Directory.GetFiles(cache)) if (!used.Contains(f) && File.GetLastWriteTimeUtc(f) < DateTime.UtcNow.AddDays(-30)) File.Delete(f);
		parts.AddRange(index);
		return parts.ToArray();
	}
}
