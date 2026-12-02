using System;
using System.IO;
using System.IO.Compression;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.PortableExecutable;
using System.Runtime.InteropServices;
using System.Runtime.InteropServices.JavaScript;
using System.Runtime.Loader;

public static partial class MonoGameWasmHost
{
    private static object? _game;
    private static MethodInfo? _runOneFrame;
    private static MethodInfo? _sdlRunLoop;
    private static object? _platform;
    private static object? _openAlManager;
    private static MethodInfo? _openAlUpdate;
    private static Assembly? _entryAsm;
    private static bool _initialized;

    [DllImport("libdl.so.2", EntryPoint = "dlopen")]
    private static extern IntPtr LibdlOpen(string filename, int flags);

    [DllImport("libdl.so.2", EntryPoint = "dlsym")]
    private static extern IntPtr LibdlSym(IntPtr handle, string symbol);

    [DllImport("libc", EntryPoint = "uname")]
    private static extern int LibcUname(IntPtr buf);

    [DllImport("liblwjgl_lz4", EntryPoint = "Java_org_lwjgl_util_lz4_LZ4_LZ4_1compressBound")]
    private static extern int Lz4CompressBound(IntPtr env, IntPtr clazz, int inputSize);

    [DllImport("liblwjgl_lz4", EntryPoint = "Java_org_lwjgl_util_lz4_LZ4_nLZ4_1compress_1default")]
    private static extern int Lz4CompressDefault(IntPtr env, IntPtr clazz, byte[] src, IntPtr dst, int srcSize, int dstCapacity);

    [DllImport("liblwjgl_lz4", EntryPoint = "Java_org_lwjgl_util_lz4_LZ4_nLZ4_1decompress_1safe")]
    private static extern int Lz4DecompressSafe(IntPtr env, IntPtr clazz, IntPtr src, byte[] dst, int compressedSize, int dstCapacity);

    [DllImport("SDL2.dll", EntryPoint = "SDL_GetClipboardText")]
    private static extern IntPtr SdlGetClipboardText();

    [DllImport("SDL2.dll", EntryPoint = "SDL_SetClipboardText")]
    private static extern int SdlSetClipboardText(IntPtr text);

    // Register all MonoGame/SDL2/OpenGL/OpenAL call signatures so ManagedToNativeGenerator
    // emits interp-to-native trampolines for dynamically loaded game assemblies.
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)] private delegate int Sig_1();
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)] private delegate int Sig_2(int a0);
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)] private delegate int Sig_4(int a0, float a1, int a2);
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)] private delegate int Sig_5(int a0, int a1);
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)] private delegate int Sig_6(int a0, int a1, int a2);
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)] private delegate int Sig_7(int a0, int a1, int a2, int a3);
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)] private delegate int Sig_8(int a0, int a1, int a2, int a3, int a4);
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)] private delegate int Sig_9(int a0, int a1, int a2, int a3, int a4, int a5);
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)] private delegate int Sig_10(int a0, int a1, int a2, int a3, int a4, int a5, int a6, int a7, int a8);
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)] private delegate void Sig_11();
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)] private delegate void Sig_12(double a0, double a1);
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)] private delegate void Sig_13(float a0);
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)] private delegate void Sig_14(float a0, float a1);
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)] private delegate void Sig_15(float a0, float a1, float a2, float a3);
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)] private delegate void Sig_16(int a0);
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)] private delegate void Sig_17(int a0, int a1);
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)] private delegate void Sig_18(int a0, int a1, float a2);
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)] private delegate void Sig_19(int a0, int a1, float a2, float a3, float a4);
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)] private delegate void Sig_20(int a0, int a1, int a2);
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)] private delegate void Sig_21(int a0, int a1, int a2, int a3);
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)] private delegate void Sig_22(int a0, int a1, int a2, int a3, int a4);
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)] private delegate void Sig_23(int a0, int a1, int a2, int a3, int a4, int a5);
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)] private delegate void Sig_24(int a0, int a1, int a2, int a3, int a4, int a5, int a6);
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)] private delegate void Sig_25(int a0, int a1, int a2, int a3, int a4, int a5, int a6, int a7);
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)] private delegate void Sig_26(int a0, int a1, int a2, int a3, int a4, int a5, int a6, int a7, int a8);
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)] private delegate void Sig_27(int a0, int a1, int a2, int a3, int a4, int a5, int a6, int a7, int a8, int a9);
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)] private delegate void Sig_28(int a0, int a1, int a2, int a3, int a4, int a5, int a6, int a7, int a8, int a9, int a10);
    [StructLayout(LayoutKind.Sequential)]
    private struct SdlMode { public uint Format; public int Width, Height, RefreshRate; public IntPtr DriverData; }

    [UnmanagedFunctionPointer(CallingConvention.Cdecl)] private delegate void Sig_29(int a0, int a1, int a2, float a3);
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)] private delegate void Sig_30(int a0, float a1, float a2, float a3);
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)] private delegate int Sig_31(int a0, SdlMode a1, out SdlMode a2);
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)] private delegate Guid Sig_32(IntPtr a0);
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)] private delegate void Sig_33(int a0, int a1, IntPtr a2, System.Text.StringBuilder a3);
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)] private delegate void Sig_34(int a0, int a1, int a2, int a3, int a4, int a5, int a6, int a7, int a8, int a9, int a10, int a11);
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)] private delegate int Sig_35(int a0, int a1, int a2, int a3, int a4, int a5, int a6);
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)] private delegate int Sig_36(int a0, int a1, int a2, int a3, int a4, int a5, int a6, int a7);

    public static void Main()
    {
        // Keep P/Invoke registrations reachable so PInvokeTableGenerator emits them
        if (Environment.GetEnvironmentVariable("__NEVER__") != null)
        {
            LibdlOpen("", 0);
            LibdlSym(IntPtr.Zero, "");
            LibcUname(IntPtr.Zero);
            Lz4CompressBound(IntPtr.Zero, IntPtr.Zero, 0);
            Lz4CompressDefault(IntPtr.Zero, IntPtr.Zero, Array.Empty<byte>(), IntPtr.Zero, 0, 0);
            Lz4DecompressSafe(IntPtr.Zero, IntPtr.Zero, IntPtr.Zero, Array.Empty<byte>(), 0, 0);
            SdlGetClipboardText();
            SdlSetClipboardText(IntPtr.Zero);
        }
        Console.WriteLine("[MonoGameWasmHost] Booted .NET 8 WebAssembly runtime");
    }

    [JSExport]
    public static int ExtractZip(byte[] zipBytes, string destDir)
    {
        Directory.CreateDirectory(destDir);
        using var ms = new MemoryStream(zipBytes, writable: false);
        using var archive = new ZipArchive(ms, ZipArchiveMode.Read);
        int count = 0;
        foreach (var entry in archive.Entries)
        {
            if (string.IsNullOrEmpty(entry.Name)) continue;
            var fullPath = Path.Combine(destDir, entry.FullName);
            var dir = Path.GetDirectoryName(fullPath);
            if (!string.IsNullOrEmpty(dir)) Directory.CreateDirectory(dir);
            using var src = entry.Open();
            using var dst = File.Create(fullPath);
            src.CopyTo(dst);
            count++;
        }
        return count;
    }

    [JSExport]
    public static void WriteFile(string fullPath, byte[] data)
    {
        var dir = Path.GetDirectoryName(fullPath);
        if (!string.IsNullOrEmpty(dir)) Directory.CreateDirectory(dir);
        File.WriteAllBytes(fullPath, data);
    }

    [JSExport]
    public static string GetAppDataDir()
    {
        var dir = Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData);
        if (string.IsNullOrEmpty(dir)) dir = "/home/web_user/.config";
        Directory.CreateDirectory(dir);
        return dir;
    }

    [JSExport]
    public static string StartGame(string gameDir, string entryAssemblyName, string gameTypeName)
    {
        try
        {
            Directory.SetCurrentDirectory(gameDir);

            AssemblyLoadContext.Default.Resolving += (ctx, name) =>
            {
                var candidate = Path.Combine(gameDir, name.Name + ".dll");
                if (File.Exists(candidate))
                {
                    Console.WriteLine($"[Host] Loading assembly: {name.Name}.dll");
                    return ctx.LoadFromAssemblyPath(candidate);
                }
                return null;
            };

            var entryPath = Path.Combine(gameDir, entryAssemblyName);
            var entryBytes = File.ReadAllBytes(entryPath);
            PatchVoidMethodToRet(entryBytes, "KeyboardInput", "Initialize");
            var entryAsm = AssemblyLoadContext.Default.LoadFromStream(new MemoryStream(entryBytes, writable: false));
            _entryAsm = entryAsm;

            // Point MonoGame TitleContainer.Location at gameDir (AppContext.BaseDirectory is "/" on wasm)
            // and patch OpenALSoundEffectInstanceManager..ctor -> ret (spawns a background Thread unsupported on wasm)
            var mgPath = Path.Combine(gameDir, "MonoGame.Framework.dll");
            if (File.Exists(mgPath))
            {
                var mgBytes = File.ReadAllBytes(mgPath);
                PatchVoidMethodToRet(mgBytes, "OpenALSoundEffectInstanceManager", ".ctor");
                var mgAsm = AssemblyLoadContext.Default.LoadFromStream(new MemoryStream(mgBytes, writable: false));
                var tcType = mgAsm.GetType("Microsoft.Xna.Framework.TitleContainer");
                var locField = tcType?.GetField("<Location>k__BackingField", BindingFlags.NonPublic | BindingFlags.Static);
                if (locField != null)
                {
                    tcType?.GetProperty("Location", BindingFlags.NonPublic | BindingFlags.Public | BindingFlags.Static)?.GetValue(null);
                    locField.SetValue(null, gameDir);
                    Console.WriteLine($"[Host] Set TitleContainer.Location = {gameDir}");
                }

                var alMgrType = mgAsm.GetType("Microsoft.Xna.Framework.Audio.OpenALSoundEffectInstanceManager");
                if (alMgrType != null)
                {
                    var mgr = System.Runtime.CompilerServices.RuntimeHelpers.GetUninitializedObject(alMgrType);
                    var tlField = alMgrType.GetField("_threadLocalInstances", BindingFlags.NonPublic | BindingFlags.Instance);
                    if (tlField != null) tlField.SetValue(mgr, Activator.CreateInstance(tlField.FieldType));
                    var pmField = alMgrType.GetField("pauseMutex", BindingFlags.NonPublic | BindingFlags.Instance);
                    pmField?.SetValue(mgr, new object());
                    var instFieldAl = alMgrType.GetField("instance", BindingFlags.NonPublic | BindingFlags.Static);
                    instFieldAl?.SetValue(null, mgr);
                    _openAlManager = mgr;
                    _openAlUpdate = alMgrType.GetMethod("Update", BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Instance);
                    Console.WriteLine($"[Host] Configured single-threaded OpenALSoundEffectInstanceManager (update={_openAlUpdate != null})");
                }
            }

            // Set NullSDKHelper for Stardew Valley if present
            var progType = entryAsm.GetType("StardewValley.Program");
            if (progType != null)
            {
                var nullSdkType = entryAsm.GetType("StardewValley.SDKs.NullSDKHelper");
                var sdkField = progType.GetField("_sdk", BindingFlags.NonPublic | BindingFlags.Static);
                if (nullSdkType != null && sdkField != null)
                {
                    var nullSdk = Activator.CreateInstance(nullSdkType);
                    sdkField.SetValue(null, nullSdk);
                    nullSdkType.GetMethod("EarlyInitialize")?.Invoke(nullSdk, null);
                    nullSdkType.GetMethod("Initialize")?.Invoke(nullSdk, null);
                    Console.WriteLine("[Host] Configured NullSDKHelper");
                }
            }

            var gameType = entryAsm.GetType(gameTypeName)
                ?? throw new InvalidOperationException($"Game type not found: {gameTypeName}");

            _game = Activator.CreateInstance(gameType)
                ?? throw new InvalidOperationException($"Failed to construct {gameTypeName}");

            var instField = gameType.GetField("instance", BindingFlags.Static | BindingFlags.Public | BindingFlags.NonPublic);
            if (instField != null && instField.FieldType.IsInstanceOfType(_game))
            {
                instField.SetValue(null, _game);
                Console.WriteLine($"[Host] Set {gameType.Name}.instance");
            }

            var baseGameType = gameType;
            while (baseGameType != null && baseGameType.FullName != "Microsoft.Xna.Framework.Game")
                baseGameType = baseGameType.BaseType;
            if (baseGameType == null)
                throw new InvalidOperationException("Game does not inherit Microsoft.Xna.Framework.Game");

            _platform = baseGameType.GetField("Platform", BindingFlags.NonPublic | BindingFlags.Instance)?.GetValue(_game);
            _sdlRunLoop = _platform?.GetType().GetMethod("SdlRunLoop", BindingFlags.NonPublic | BindingFlags.Instance);
            _runOneFrame = baseGameType.GetMethod("RunOneFrame", BindingFlags.Public | BindingFlags.Instance);

            var doInit = baseGameType.GetMethod("DoInitialize", BindingFlags.NonPublic | BindingFlags.Instance);
            doInit?.Invoke(_game, null);

            // SdlGamePlatform.BeforeRun() + Platform.IsActive = true (otherwise MonoGame/Stardew ignores clicks/keys)
            _platform?.GetType().GetMethod("BeforeRun", BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Instance)?.Invoke(_platform, null);
            var platIsActive = _platform?.GetType().GetProperty("IsActive", BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Instance);
            if (platIsActive?.CanWrite == true) platIsActive.SetValue(_platform, true);
            var isActiveField = _platform?.GetType().BaseType?.GetField("_isActive", BindingFlags.NonPublic | BindingFlags.Instance);
            isActiveField?.SetValue(_platform, true);

            _initialized = true;
            var g1Type = entryAsm.GetType("StardewValley.Game1");
            var ae = g1Type?.GetField("audioEngine", BindingFlags.Public | BindingFlags.Static)?.GetValue(null);
            Console.WriteLine($"[Host] Game initialized successfully (audioEngine={ae?.GetType().FullName ?? "null"})");
            return "OK";
        }
        catch (Exception ex)
        {
            Console.Error.WriteLine("[Host] StartGame failed: " + ex);
            return "ERR: " + ex.ToString();
        }
    }

    private static void PatchVoidMethodToRet(byte[] peBytes, string typeName, string methodName)
    {
        using var pe = new PEReader(new MemoryStream(peBytes, writable: false));
        var mr = pe.GetMetadataReader();
        foreach (var th in mr.TypeDefinitions)
        {
            var td = mr.GetTypeDefinition(th);
            if (mr.GetString(td.Name) != typeName) continue;
            foreach (var mh in td.GetMethods())
            {
                var md = mr.GetMethodDefinition(mh);
                if (mr.GetString(md.Name) != methodName || md.RelativeVirtualAddress == 0) continue;
                foreach (var sec in pe.PEHeaders.SectionHeaders)
                {
                    if (md.RelativeVirtualAddress >= sec.VirtualAddress && md.RelativeVirtualAddress < sec.VirtualAddress + sec.VirtualSize)
                    {
                        int fileOff = sec.PointerToRawData + (md.RelativeVirtualAddress - sec.VirtualAddress);
                        int hdrSize = (peBytes[fileOff] & 3) == 2 ? 1 : ((peBytes[fileOff + 1] >> 4) * 4);
                        peBytes[fileOff + hdrSize] = 0x2A; // IL ret
                        Console.WriteLine($"[Host] Patched {typeName}.{methodName} -> ret");
                        return;
                    }
                }
            }
        }
    }

    [JSExport]
    public static void Resize(int width, int height)
    {
        if (!_initialized || _game == null || width < 320 || height < 240) return;
        try
        {
            var game1Type = _entryAsm?.GetType("StardewValley.Game1");
            var gdm = game1Type?.GetField("graphics", BindingFlags.Public | BindingFlags.Static)?.GetValue(null);
            if (gdm != null)
            {
                var gdmType = gdm.GetType();
                var gd = gdmType.GetProperty("GraphicsDevice")?.GetValue(gdm);
                var pp = gd?.GetType().GetProperty("PresentationParameters")?.GetValue(gd);
                var curW = pp?.GetType().GetProperty("BackBufferWidth")?.GetValue(pp);
                var curH = pp?.GetType().GetProperty("BackBufferHeight")?.GetValue(pp);
                if (curW is int cw && curH is int ch && cw == width && ch == height) return;
                gdmType.GetProperty("PreferredBackBufferWidth")?.SetValue(gdm, width);
                gdmType.GetProperty("PreferredBackBufferHeight")?.SetValue(gdm, height);
                gdmType.GetMethod("ApplyChanges")?.Invoke(gdm, null);
                var setWin = game1Type?.GetMethod("SetWindowSize", BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Static);
                if (setWin != null && setWin.GetParameters().Length == 2)
                    setWin.Invoke(null, new object[] { width, height });
                Console.WriteLine($"[Host] Resized to {width}x{height}");
            }
            // Also notify MonoGame GameWindow so Stardew recalculates TitleMenu/HUD layout
            var winProp = _game.GetType().GetProperty("Window", BindingFlags.Public | BindingFlags.Instance);
            var win = winProp?.GetValue(_game);
            win?.GetType().GetMethod("OnClientSizeChanged", BindingFlags.NonPublic | BindingFlags.Instance)?.Invoke(win, null);
        }
        catch (Exception ex)
        {
            Console.Error.WriteLine("[Host] Resize error: " + ex.Message);
        }
    }

    [JSExport]
    public static void SendTextChar(int codePoint)
    {
        if (!_initialized || _entryAsm == null || codePoint <= 0 || codePoint > 0xFFFF) return;
        try
        {
            var game1Type = _entryAsm.GetType("StardewValley.Game1");
            var kd = game1Type?.GetProperty("keyboardDispatcher", BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Static)?.GetValue(null)
                  ?? game1Type?.GetField("keyboardDispatcher", BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Static)?.GetValue(null);
            if (kd == null) return;
            var charArgsType = _entryAsm.GetType("StardewValley.CharacterEventArgs");
            if (charArgsType == null) return;
            var args = Activator.CreateInstance(charArgsType, new object[] { (char)codePoint, 0 });
            var method = kd.GetType().GetMethod("EventInput_CharEntered", BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Instance);
            method?.Invoke(kd, new object?[] { null, args });
        }
        catch (Exception ex)
        {
            Console.Error.WriteLine("[Host] SendTextChar error: " + ex.Message);
        }
    }

    [JSExport]
    public static void TickFrame()
    {
        if (!_initialized || _game == null) return;
        try
        {
            _sdlRunLoop?.Invoke(_platform, null);
            _runOneFrame?.Invoke(_game, null);
            // MonoGame normally pumps queued OpenAL buffers on a background
            // thread. WASM cannot spawn that thread, so the constructor is
            // patched out above and the same queue update is driven manually
            // once per game frame here.
            _openAlUpdate?.Invoke(_openAlManager, null);
        }
        catch (Exception ex)
        {
            _initialized = false;
            Console.Error.WriteLine("[Host] TickFrame error: " + ex);
        }
    }
}
