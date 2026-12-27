//! Make-LittleBigPlanet-PS5: from a player's own disc and its 1.30 update to a finished app folder for their PS5. The
//! app that is downloaded with it holds nothing of the game; the game's code (lbp.ps5.prx) is made here, on the
//! player's computer, for that player's PS5 only, never to be shared.

mod prx;
mod zig;

use std::collections::VecDeque;
use std::io::{BufRead, Write};
use std::os::windows::process::CommandExt;
use std::path::{Path, PathBuf};
use std::process::Command;
use std::sync::atomic::{AtomicBool, AtomicUsize, Ordering};
use std::sync::Mutex;
use std::time::Instant;

type Res<T> = Result<T, String>;
const APP: &str = "PPSA93181";
const WORK: &str = "lbp-ps5-work";
const MARK: &str = "made by Make-LittleBigPlanet-PS5.txt";
const BELOW_NORMAL: u32 = 0x4000;

const COMMON: &[&str] = &[
    "-target", "x86_64-linux-musl", "-march=znver2", "-fPIC", "-fno-stack-protector", "-fno-plt", "-femulated-tls", "-fdenormal-fp-math=ieee",
    "-fno-sanitize=all", "-g0", "-DLBP_PS5=1", "-DLBP_V130=1", "-DPS3RECOMP_RSX_VULKAN", "-DSPU_X86_RZ=1", "-DNDEBUG", "-include", "ps5/ps5_compat.h",
    "-fno-strict-aliasing", "-fwrapv", "-ffp-contract=off", "-w", "-Wno-error=implicit-function-declaration",
    "-Isrc/recomp", "-Ips3recomp/include", "-Ips3recomp/runtime/ppu", "-Ips3recomp/runtime/spu", "-Ips3recomp/runtime/memory",
    "-Ips3recomp/runtime/syscalls", "-Ips3recomp/runtime/platform", "-Ips3recomp/libs/video",
];
const PPU: &[&str] = &["-DPPU_FAST_FP=1", "-DPPU_PLAY=1", "-O3", "-std=gnu++20", "-fstrict-aliasing"];
const SPU: &[&str] = &["-DSPU_LS_PROBES=0", "-DSPU_USE_DISPATCH_MT", "-O2", "-std=gnu17"];

fn say(text: &str) { println!("{text}"); let _ = std::io::stdout().flush(); }
fn io<T>(what: &str, path: &Path, result: std::io::Result<T>) -> Res<T> { result.map_err(|error| format!("{} can't be {what}: {error}", path.display())) }
fn yes(question: &str) -> bool {
    print!("{question} [y/n] ");
    let _ = std::io::stdout().flush();
    let mut line = String::new();
    std::io::stdin().lock().read_line(&mut line).is_ok() && line.trim().to_lowercase().starts_with('y')
}

fn run(command: &mut Command, what: &str) -> Res<()> {
    let output = command.output().map_err(|error| format!("{what} could not start: {error}"))?;
    if output.status.success() { return Ok(()); }
    let text = format!("{}{}", String::from_utf8_lossy(&output.stdout), String::from_utf8_lossy(&output.stderr));
    let lines: Vec<&str> = text.lines().collect();
    Err(format!("{what} failed:\n{}", lines[lines.len().saturating_sub(25)..].join("\n")))
}

/// a value of a PARAM.SFO
fn sfo(path: &Path, key: &str) -> Option<String> {
    let d = std::fs::read(path).ok()?;
    let u32_at = |at: usize| d.get(at..at + 4).map(|b| u32::from_le_bytes(b.try_into().unwrap()) as usize);
    if d.get(..4)? != b"\0PSF" { return None; }
    let (keys, values, count) = (u32_at(8)?, u32_at(12)?, u32_at(16)?);
    let text = |at: usize| d.get(at..).map(|d| String::from_utf8_lossy(&d[..d.iter().position(|b| *b == 0).unwrap_or(d.len())]).into_owned());
    (0..count).map(|i| 20 + i * 16).find_map(|at| {
        let name = u16::from_le_bytes(d.get(at..at + 2)?.try_into().ok()?) as usize;
        (text(keys + name)? == key).then(|| text(values + u32_at(at + 12)?))?
    })
}

/// puts a folder's files in another: linked where the drive can (no space used twice), else copied
fn place(from: &Path, to: &Path) -> Res<u64> {
    io("made", to, std::fs::create_dir_all(to))?;
    let mut size = 0;
    for entry in io("read", from, std::fs::read_dir(from))? {
        let entry = io("read", from, entry)?;
        let (path, target) = (entry.path(), to.join(entry.file_name()));
        let about = io("read", &path, std::fs::metadata(&path))?;
        if about.is_dir() { size += place(&path, &target)?; continue; }
        size += about.len();
        if std::fs::metadata(&target).is_ok_and(|there| there.len() == about.len()) { continue; }
        let _ = std::fs::remove_file(&target);
        if std::fs::hard_link(&path, &target).is_err() { io("copied", &path, std::fs::copy(&path, &target))?; }
    }
    Ok(size)
}

/// a folder's files copied over whatever is there: the tool's own parts, whose sizes can stay the same in a new version
fn copy(from: &Path, to: &Path) -> Res<()> {
    io("made", to, std::fs::create_dir_all(to))?;
    for entry in io("read", from, std::fs::read_dir(from))? {
        let entry = io("read", from, entry)?;
        let (path, target) = (entry.path(), to.join(entry.file_name()));
        if path.is_dir() { copy(&path, &target)?; } else { let _ = std::fs::remove_file(&target); io("copied", &path, std::fs::copy(&path, &target))?; }
    }
    Ok(())
}

fn files_in(folder: &Path, ending: &str, found: &mut Vec<PathBuf>) -> Res<()> {
    for entry in io("read", folder, std::fs::read_dir(folder))? {
        let path = io("read", folder, entry)?.path();
        if path.is_dir() { files_in(&path, ending, found)?; } else if path.to_string_lossy().ends_with(ending) { found.push(path); }
    }
    Ok(())
}

/// free memory, in bytes, and free space on a folder's drive
fn free_memory() -> u64 {
    #[repr(C)]
    struct Status { length: u32, load: u32, total: u64, free: u64, rest: [u64; 5] }
    #[link(name = "kernel32")]
    extern "system" { fn GlobalMemoryStatusEx(status: *mut Status) -> i32; }
    let mut status = Status { length: 64, load: 0, total: 0, free: 0, rest: [0; 5] };
    if unsafe { GlobalMemoryStatusEx(&mut status) } != 0 { status.free } else { 4 << 30 }
}
fn free_space(folder: &Path) -> Option<u64> {
    use std::os::windows::ffi::OsStrExt;
    #[link(name = "kernel32")]
    extern "system" { fn GetDiskFreeSpaceExW(folder: *const u16, free: *mut u64, total: *mut u64, all: *mut u64) -> i32; }
    let name: Vec<u16> = folder.as_os_str().encode_wide().chain([0]).collect();
    let mut free = 0;
    (unsafe { GetDiskFreeSpaceExW(name.as_ptr(), &mut free, std::ptr::null_mut(), std::ptr::null_mut()) } != 0).then_some(free)
}

fn zig_program() -> Res<PathBuf> {
    let folder = zig::tools_dir(None).ok_or("Windows has no local app data folder")?;
    if let Some(zig) = zig::installed(&folder) { return Ok(zig); }
    say("  A C compiler is needed: downloading Zig from ziglang.org (about 100 MB, once)...");
    let last = std::cell::Cell::new(0);
    zig::download(&folder, &|done| {
        let tenth = (done * 10.0) as u32;
        if tenth > last.replace(tenth) { say(&format!("    {}%", tenth * 10)); }
    }, &AtomicBool::new(false))
}

struct Given { disc: PathBuf, rpcs3: PathBuf, eboot: Option<PathBuf>, out: PathBuf, levels: bool }

struct Kit { files: PathBuf }
impl Kit {
    fn python(&self, folder: &Path) -> Command {
        let home = self.files.join("python");
        let mut command = Command::new(home.join("python.exe"));
        command.current_dir(folder).env("PYTHONHOME", &home).env("PYTHONPATH", self.files.join("build").join("pylib"))
            .env("PYTHONNOUSERSITE", "1").env("PYTHONUTF8", "1").env("PYTHONDONTWRITEBYTECODE", "1").creation_flags(BELOW_NORMAL).arg("-s");
        command
    }
}

fn compile(zig: &Path, work: &Path) -> Res<Vec<String>> {
    let mut sources = Vec::new();
    files_in(&work.join("src/recomp"), ".cpp", &mut sources)?;
    files_in(&work.join("src/spu_gen"), ".c", &mut sources)?;
    // the big ones first: a big one left for last would keep a single core busy at the end
    sources.sort_by_key(|path| std::cmp::Reverse(std::fs::metadata(path).map_or(0, |about| about.len())));
    let mut jobs: Vec<(String, String, &[&str], u64)> = vec![("ps5/split_module.c".into(), "obj/split_module.o".into(), &["-std=gnu11", "-O2"], 1), ("ps5/slots.S".into(), "obj/slots.o".into(), &[], 1)];
    for path in &sources {
        let name = path.strip_prefix(work).unwrap().to_string_lossy().replace('\\', "/");
        let object = format!("obj/{}.o", name.trim_start_matches("src/").replace('/', "_"));
        jobs.push((name.clone(), object, if name.ends_with(".cpp") { PPU } else { SPU }, std::fs::metadata(path).map_or(1, |about| about.len())));
    }
    io("made", &work.join("obj"), std::fs::create_dir_all(work.join("obj")))?;
    // linked by name, as the port's own build does
    let mut objects: Vec<String> = jobs.iter().map(|job| job.1.clone()).collect();
    objects[2..].sort();
    let all = jobs.len();
    jobs.retain(|job| !work.join(&job.1).is_file());
    if jobs.len() < all { say(&format!("  {} of {all} were done before, going on from there", all - jobs.len())); }
    let total: u64 = jobs.iter().map(|job| job.3).sum();
    // a big part takes up to 2.5 GB while it's compiled
    let threads = std::thread::available_parallelism().map_or(4, |n| n.get()).min((free_memory() / (5 << 29)) as usize).max(1);
    let (queue, failed, done, last, start) = (Mutex::new(VecDeque::from(jobs)), Mutex::new(None::<String>), Mutex::new(0u64), AtomicUsize::new(0), Instant::now());
    std::thread::scope(|scope| for _ in 0..threads {
        scope.spawn(|| loop {
            if failed.lock().unwrap().is_some() { return; }
            let Some((source, object, flags, size)) = queue.lock().unwrap().pop_front() else { return };
            let part = format!("{object}.part");
            let mut command = Command::new(zig);
            command.current_dir(work).creation_flags(BELOW_NORMAL).arg(if source.ends_with(".cpp") { "c++" } else { "cc" });
            if source.ends_with(".S") { command.args(["-target", "x86_64-linux-musl"]); } else { command.args(COMMON).args(flags); }
            command.args(["-c", &source, "-o", &part]);
            let result = run(&mut command, &format!("compiling {source}"))
                .and_then(|()| io("written", Path::new(&object), std::fs::rename(work.join(&part), work.join(&object))));
            if let Err(error) = result { failed.lock().unwrap().get_or_insert(error); return; }
            let mut done = done.lock().unwrap();
            *done += size;
            let percent = (*done * 100 / total.max(1)) as usize;
            if percent / 5 > last.load(Ordering::Relaxed) / 5 {
                last.store(percent, Ordering::Relaxed);
                let left = start.elapsed().as_secs_f64() * (total - *done) as f64 / *done as f64 / 60.0;
                say(&format!("  {percent}%{}", if percent < 100 { format!(", about {} minutes left", left.ceil()) } else { String::new() }));
            }
        });
    });
    match failed.into_inner().unwrap() { Some(error) => Err(error), None => Ok(objects) }
}

fn link(zig: &Path, work: &Path, objects: &[String], to: &Path) -> Res<()> {
    let zig = |args: &[&str], what: &str| run(Command::new(zig).current_dir(work).args(args), what);
    // stands in for the PS5's own libkernel, which the file asks for one harmless function
    io("written", work, std::fs::write(work.join("stub.c"), "int getpid(void) { return 1; }\n"))?;
    io("made", work, std::fs::create_dir_all(work.join("stubs")))?;
    zig(&["cc", "-target", "x86_64-linux-musl", "-g0", "-fPIC", "-O2", "-fno-sanitize=all", "-c", "stub.c", "-o", "stub.o"], "the compiler")?;
    zig(&["ld.lld", "--shared", "-soname", "libkernel.sprx", "-o", "stubs/libkernel.so", "stub.o"], "the linker")?;
    let names = io("read", work, std::fs::read_to_string(work.join("ps5/port-names.txt")))?;
    let mut list: Vec<String> = names.split_whitespace().map(|name| format!("--defsym={name}=0")).collect();
    list.extend(objects.iter().cloned());
    io("written", work, std::fs::write(work.join("link.txt"), list.join("\n")))?;
    zig(&["ld.lld", "-T", "ps5/library.ld", "-pie", "--eh-frame-hdr", "--strip-debug", "-z", "max-page-size=0x4000", "-init=_init", "-fini=_fini", "-e", "_init", "-o", "pie.elf",
        "@link.txt", "--as-needed", "stubs/libkernel.so"], "the linker")?;
    let tool = work.join("ps5").join("ps5-native-tool.exe");
    run(Command::new(&tool).current_dir(work).args(["link", "--in", "pie.elf", "--out", "game.elf", "--stub", "stubs/libkernel.so", "--module-sdk", "0x02000009",
        "--companion-sdk", "0x08050001", "--file-name", "lbp.ps5.prx", "--component", "split_module.o"]), "the PS5 linker")?;
    let elf = work.join("game.elf");
    let mut library = io("read", &elf, std::fs::read(&elf))?;
    prx::make_library(&mut library)?;
    let count = prx::check(&library).map_err(|error| format!("the file came out wrong ({error}), so it wasn't kept: a bad one could crash the PS5"))?;
    io("written", &elf, std::fs::write(&elf, &library))?;
    run(Command::new(&tool).current_dir(work).args(["self", "--sign", "--in", "game.elf", "--out", "signed.prx"]), "the PS5 packer")?;
    let signed = work.join("signed.prx");
    io("written", to, std::fs::write(to, prx::with_end(io("read", &signed, std::fs::read(&signed))?)))?;
    say(&format!("  checked: well formed, {count} places"));
    Ok(())
}

fn make(kit: &Kit, given: &Given) -> Res<PathBuf> {
    let (app, work) = (given.out.join(APP), given.out.join(WORK));
    // ---- everything the player gave, looked at before any long work
    let update = ["dev_hdd0/game/BCES00141", "game/BCES00141", "BCES00141", ""].iter().map(|at| given.rpcs3.join(at)).find(|at| at.join("USRDIR").is_dir() && at.join("PARAM.SFO").is_file())
        .ok_or("the game's 1.30 update isn't in that RPCS3 folder (dev_hdd0/game/BCES00141). Install the update in RPCS3 first (File > Install Packages), or pick the folder that has dev_hdd0 in it.")?;
    let version = sfo(&update.join("PARAM.SFO"), "APP_VER").unwrap_or_default();
    if version != "01.30" { return Err(format!("the update in {} is version {}, and the PS5 version needs 1.30, the last one.", update.display(), if version.is_empty() { "unknown" } else { &version })); }
    let flash = [given.rpcs3.join("dev_flash"), given.rpcs3.clone()].into_iter().find(|at| at.join("sys/external").is_dir())
        .ok_or("the PS3 system files (dev_flash) aren't in that RPCS3 folder. In RPCS3: File > Install Firmware, once.")?;
    let eboot = match &given.eboot {
        Some(path) => path.clone(),
        None => ["EBOOT.elf", "EBOOT.ELF"].iter().map(|name| update.join("USRDIR").join(name)).find(|path| path.is_file())
            .ok_or(format!("the update's EBOOT.elf is missing. In RPCS3: Utilities > Decrypt PS3 Binaries, pick\n  {}\nand run this again: RPCS3 puts EBOOT.elf next to it.", update.join("USRDIR").join("EBOOT.BIN").display()))?,
    };
    let is_iso = given.disc.is_file();
    let disc = [given.disc.join("PS3_GAME"), given.disc.clone()].into_iter().find(|at| at.join("USRDIR").is_dir());
    if !is_iso && disc.is_none() { return Err(format!("{} has no PS3_GAME folder in it.", given.disc.display())); }
    let right_disc = |game: &Path| match sfo(&game.join("PARAM.SFO"), "TITLE_ID") {
        Some(id) if id == "BCES00141" => Ok(()),
        Some(id) => Err(format!("this disc is {id}. Only the European disc (BCES00141) works for now: the game's code is different on other discs.")),
        None => Err(format!("{} has no readable PARAM.SFO: is this LittleBigPlanet's disc?", game.display())),
    };
    if let Some(disc) = &disc { right_disc(disc)?; }
    io("made", &given.out, std::fs::create_dir_all(&given.out))?;
    if free_space(&given.out).is_some_and(|free| free < 14 << 30) && !app.exists() { return Err(format!("{} is on a drive with less than 14 GB free, and this needs that much.", given.out.display())); }

    say("\n1 of 5: putting your game in the app's folder...");
    let mark = work.join(MARK);
    if work.exists() && !mark.exists() { return Err(format!("{} is there already and isn't this tool's: move it away first.", work.display())); }
    io("made", &work, std::fs::create_dir_all(work.join("game")))?;
    io("written", &mark, std::fs::write(&mark, "Everything in here can be deleted.\r\n"))?;
    // another version of this tool, or another EBOOT: nothing made before can be used again
    let stamp = io("read", &kit.files, std::fs::read_to_string(kit.files.join("build").join("version.txt")))?;
    let code = io("read", &eboot, std::fs::read(&eboot))?;
    if std::fs::read_to_string(work.join("version.txt")).ok().as_ref() != Some(&stamp) || std::fs::read(work.join("game/EBOOT.elf")).ok().as_ref() != Some(&code) {
        for old in ["src", "obj", "analysis", "ps5", "ps3recomp", "tools"] { let _ = std::fs::remove_dir_all(work.join(old)); }
        let _ = std::fs::remove_file(work.join("lifted"));
    }
    copy(&kit.files.join("build"), &work)?;
    io("written", &work, std::fs::write(work.join("game/EBOOT.elf"), &code))?;
    let checked = kit.python(&work).args(["tools/relift.py", "check"]).output().map_err(|error| format!("Python could not start: {error}"))?;
    if !checked.status.success() { return Err(format!("{}: {}{}", eboot.display(), String::from_utf8_lossy(&checked.stdout).trim(), String::from_utf8_lossy(&checked.stderr).trim())); }
    let own = app.join("hdd/PS3_GAME");
    match &disc {
        Some(disc) => { place(disc, &own)?; }
        None => {
            say("  unpacking the .iso (a few minutes)...");
            run(kit.python(&work).arg("tools/extract_iso.py").arg(&given.disc).arg(app.join("hdd")), "unpacking the .iso")?;
            right_disc(&own)?;
        }
    }
    // the SPU job programs: the disc's, and as many again that came with the update
    let there = work.join("disc/PS3_GAME/USRDIR");
    io("made", &there, std::fs::create_dir_all(&there))?;
    for (from, name) in [(own.join("USRDIR"), "data.sdat"), (update.join("USRDIR"), "patch.sdat")] {
        io("copied", &from.join(name), std::fs::copy(from.join(name), there.join(name)))?;
    }
    place(&update, &app.join("hdd/game/BCES00141"))?;
    place(&flash, &app.join("dev_flash"))?;
    io("made", &app, std::fs::create_dir_all(app.join("game")))?;
    io("written", &app, std::fs::write(app.join("game/EBOOT.elf"), &code))?;
    copy(&kit.files.join("app"), &app)?;

    say("2 of 5: getting the compiler...");
    let zig = zig_program()?;

    if work.join("lifted").is_file() { say("3 of 5: the game's code was turned into C before."); } else {
        say("3 of 5: turning the game's code into C (5 to 15 minutes)...");
        for step in [&["tools/relift.py", "game"][..], &["tools/spu_locals.py", "src/spu_gen"], &["ps3recomp/tools/vmx_simd_pass.py", "src/recomp"], &["ps5/gen_slots.py", "ps5/port-names.txt", "module", "ps5/slots.S"]] {
            run(kit.python(&work).args(step), "turning the game's code into C")?;
        }
        io("written", &work, std::fs::write(work.join("lifted"), ""))?;
    }

    say("4 of 5: compiling it (the long part: half an hour on a fast computer, a few hours on a slow one).\n  You can use the computer meanwhile. If you close this, the next run goes on from here.");
    let objects = compile(&zig, &work)?;
    say("  making the PS5 file...");
    link(&zig, &work, &objects, &app.join("lbp.ps5.prx"))?;

    // up to v0.1.0-alpha the list had 334,000 levels (49 MB); now it has all 1.4 million (about 180 MB)
    let whole = std::fs::metadata(app.join("levels/list130.tsv")).is_ok_and(|list| list.len() > 100_000_000);
    if given.levels && !whole {
        say("5 of 5: getting the list of community levels from archive.org (15 to 30 minutes)...");
        io("made", &app, std::fs::create_dir_all(app.join("levels")))?;
        let list = work.join("list130.tsv");
        let got = run(kit.python(&work).args(["tools/levels_fetch.py", "levels.db"]), "reading archive.org").and_then(|()| run(kit.python(&work).args(["tools/levels_list130.py", "levels.db", "list130.tsv"]), "writing the list"))
            .and_then(|()| io("copied", &list, std::fs::copy(&list, app.join("levels/list130.tsv"))));
        if let Err(error) = got { say(&format!("  That didn't work, so the Levels page stays empty for now (run this again later for it):\n  {error}")); return Ok(app); }
    } else { say("5 of 5: community levels: nothing to do."); }
    // the game's code as C: none of it stays
    if std::env::var_os("LBP_KEEP_WORK").is_none() { let _ = std::fs::remove_dir_all(&work); }
    Ok(app)
}

fn ask(args: &mut Vec<String>, name: &str) -> Option<String> {
    let at = args.iter().position(|arg| arg == name)?;
    args.remove(at);
    (at < args.len()).then(|| args.remove(at))
}

fn main() {
    say("LittleBigPlanet for the PS5: makes the app's folder from your own game.\n\nYou need: your European disc of LittleBigPlanet (BCES00141) as a folder or decrypted .iso, and RPCS3 with\nthe PS3 firmware and the game's free 1.30 update installed. Never share what this makes: it's the game itself.\n");
    let mut args: Vec<String> = std::env::args().skip(1).collect();
    let quiet = !args.is_empty();
    let here = std::env::current_exe().ok().and_then(|exe| exe.parent().map(Path::to_owned)).unwrap_or_default();
    let kit = Kit { files: ask(&mut args, "--files").map_or(here.join("files"), PathBuf::from) };
    let result = (|| {
        if !kit.files.join("build/version.txt").is_file() || !kit.files.join("app/eboot.bin").is_file() || !kit.files.join("python/python.exe").is_file() {
            return Err("the \"files\" folder isn't next to this program. Unpack the whole .zip first (right-click > Extract All), then start it from there.".to_owned());
        }
        let given = if quiet {
            let mut need = |name: &str| ask(&mut args, name);
            Given { disc: need("--disc").ok_or("--disc is missing")?.into(), rpcs3: need("--rpcs3").ok_or("--rpcs3 is missing")?.into(), eboot: need("--eboot").map(Into::into),
                out: need("--out").map_or(here.clone(), Into::into), levels: need("--levels").is_some_and(|answer| answer == "yes") }
        } else {
            let stopped = || "nothing was picked, so nothing was made.".to_owned();
            let disc = if yes("Is your disc one .iso file? (n: it's a folder with PS3_GAME in it)") {
                rfd::FileDialog::new().set_title("Pick your LittleBigPlanet .iso").add_filter("PS3 disc", &["iso"]).pick_file()
            } else { rfd::FileDialog::new().set_title("Pick your LittleBigPlanet disc's folder (the one with PS3_GAME in it)").pick_folder() }.ok_or_else(stopped)?;
            say(&format!("  {}", disc.display()));
            say("Now pick your RPCS3 folder (the one with dev_hdd0 and dev_flash in it)...");
            let rpcs3 = rfd::FileDialog::new().set_title("Pick your RPCS3 folder (with dev_hdd0 and dev_flash)").pick_folder().ok_or_else(stopped)?;
            say(&format!("  {}", rpcs3.display()));
            let levels = yes("Do you want the list of community levels too? It takes 15 to 30 minutes more and reads 2.65 GB over the net.");
            Given { disc, rpcs3, eboot: None, out: here.clone(), levels }
        };
        make(&kit, &given)
    })();
    match &result {
        Ok(app) => say(&format!("\nDONE: {}\nCopy that whole folder to /data/homebrew on your PS5. How to start it is in the README.", app.display())),
        Err(error) => say(&format!("\nIT DIDN'T WORK: {error}")),
    }
    if !quiet {
        say("\nPress Enter to close.");
        let _ = std::io::stdin().read_line(&mut String::new());
    }
    std::process::exit(result.is_err() as i32);
}
