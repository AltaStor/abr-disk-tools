# abr-vmdk-tool

`abr-vmdk-tool` backs up and restores plain files and VMware virtual disks --
a local VMDK, or a VM's disk on an ESXi host or a vCenter -- into the `.abr`
backup format, through the VMware VDDK or, with `--api soap`, the vSphere SOAP
API and plain HTTPS. It is the data mover the backup server
invokes once per disk, with the same commands, the same options apart from the
hypervisor-specific ones, and the same `--json` results as the other tools
built from this repository; they read and write the same repositories.

It runs on Linux and on Windows 10 / Windows Server 2016 and later. The build
is described in the [top-level README](../README.md). On Linux the result is a
binary and the launcher that points it at a VDDK installation,
`abr-vmdk-tool.sh`; on Windows it is `abr-vmdk-tool.exe` alone, which finds
`vixDiskLib.dll` itself (see [Running It on Windows](#running-it-on-windows)).

The command reference is [doc/abr-vmdk-tool.md](../doc/abr-vmdk-tool.md).

## Running It

On Linux, run the launcher, not the binary — the binary on its own has no way to find the VDDK:

```bash
abr-vmdk-tool.sh <command> [options]
```

This works the same from an installed prefix or straight out of the build
tree (`build-linux/bin/abr-vmdk-tool.sh`), since the build copies the launcher
beside the binary too.

It finds the bundle at `../vddk` relative to itself — `<prefix>/vddk` in an
installed tree — or at `../../vddk`, which is `vddk/` at the repository root
for a build directory inside a checkout, and exports
an `LD_LIBRARY_PATH` that leads with its `lib64`. There is no option for this:
the search path has to be set before the process starts, so the binary has no
say in it. Four variables override the search, and each is authoritative: if
one is set but does not resolve, the launcher reports it and exits rather than
quietly running something else.

| Variable | Overrides |
| --- | --- |
| `ABR_VMDK_TOOL_BIN` | path to the binary |
| `ABR_VMDK_TOOL_VDDK_DIR` | path to the VDDK root |
| `ABR_VMDK_TOOL_VDDK_LIB` | path to the VDDK library file itself, under whatever name it has, in place of a VDDK root |
| `ABR_VMDK_TOOL_TMPDIR` | scratch directory for the VDDK transport plugins |

`ABR_VMDK_TOOL_VDDK_LIB` loads exactly the file it names, for example a bundle's
`lib64/libvixDiskLib.so.9.1.0.0` when the bare `libvixDiskLib.so` link points
elsewhere or is missing. Its directory takes the place of the bundle's `lib64`
on the search path, so a VMware bundle's file should stay in its `lib64`, where
the transport plugins are. It cannot be set together with
`ABR_VMDK_TOOL_VDDK_DIR`.

[LibreVDDK](https://github.com/AltaStor/librevddk), a free and open-source drop-in replacement for VMware's library,
runs the same way, with `ABR_VMDK_TOOL_VDDK_LIB` naming the `lib/libvixDiskLib.so.8.0.3` of its kit.
It reaches the disks of an ESXi host or a vCenter over HotAdd, NBDSSL and NBD, and opens no local VMDK files.
Its writes, which `restore` needs, are limited to the current disk of a powered-off VM and are off by default.
Without `--vddk-config` the tool switches them on over NBD and HotAdd in the configuration it hands the library.

`ABR_VMDK_TOOL_VDDK_TMPDIR` is read by the binary rather than the launcher. It
names the directory the VDDK keeps its logs and temporary files in when no
`--vddk-config` is given, by default `/var/log/altastor-backup/vddk`, which the
server package creates. The binary never creates it: when it is missing, as in
a run from a build tree, the VDDK keeps its own temporary directory, and a
directory the variable names but that does not exist gets a warning.

## Running It on Windows

There is no launcher on Windows: run `abr-vmdk-tool.exe` itself.

```bat
abr-vmdk-tool.exe <command> [options]
```

It loads `vixDiskLib.dll` the way Windows looks for a DLL by name: beside the
`.exe` first, then on `PATH`. Two variables name the library instead, and each
is authoritative as on Linux: one that is set but does not resolve is reported,
and the tool exits rather than run with another copy.

| Variable | Names |
| --- | --- |
| `ABR_VMDK_TOOL_VDDK_DIR` | the VDDK root, whose `bin\vixDiskLib.dll` is loaded |
| `ABR_VMDK_TOOL_VDDK_LIB` | the library file itself, under whatever name it has, in place of a VDDK root |

They cannot be set together. The directory of a library named either way is
put on the process's DLL search path before it is loaded, as the launcher puts
a bundle's `lib64` on `LD_LIBRARY_PATH` on Linux: VMware's library goes on to
load its transport plugins and its vSphere access library by name, and those
import further DLLs of its `bin`.

VMware's VDDK for Windows, tested with 8.0.3 and 9.1, runs from its `bin`,
named with `ABR_VMDK_TOOL_VDDK_DIR` or put on `PATH` as VMware's guide has it.
Its DLLs need the Visual C++ 2015-2022 runtime on the host; NBDSSL and NBD need
nothing else installed, not its `vstor2` driver either. Without a
`tmpDirectory` it keeps its logs in its own folder under the account's
temporary directory, and writes none to stdout.

The Windows build of [LibreVDDK](https://github.com/AltaStor/librevddk) is the
`bin\vixDiskLib.dll` of its Windows runtime kit and is loaded the same way. It
imports nothing but Windows' own DLLs, so it can also be copied beside the
`.exe`. It reaches the disks of an ESXi host or a vCenter over NBDSSL and NBD:
it has no HotAdd on Windows, and a `--transport` list that names HotAdd goes on
to the transports after it. Its writes work as on Linux, and the configuration
the tool hands it switches them on over NBD.

Without `--vddk-config` that configuration is a file in the account's
temporary directory, created for the run and removed at its end.
`ABR_VMDK_TOOL_VDDK_TMPDIR` works as on Linux, and its default is
`%ProgramData%\AltaStor\vddk`.

## Commands

```
backup     Create a backup of a disk/volume/VMDK
restore    Restore a disk/volume/VMDK from a backup
copy       Merge a chain of backups into a new backup
empty      Write an incremental backup that changes nothing
list       List available backups
info       Show information about a backup
verify     Check the integrity of a backup
remove     Delete a backup
retention  Change the immutability a stored backup is held under
meta_save  Store a metadata blob alongside a backup
meta_load  Read back the metadata blob of a backup
```

Options are per-command; `abr-vmdk-tool.sh <command> --help` is authoritative.
Storage is selected with `--mode file|s3` plus `--folder`, and `--path` for a
subfolder within it. Only `backup`, `restore` and the VMDK-facing paths touch
the VDDK; `copy`, `empty`, `list`, `info`, `verify`, `remove` and the `meta_*` commands
work without a bundle present, and so does everything with `--api soap`, which
needs no VMware library at all. What SOAP can and cannot do, such as backing
up running VMs through a snapshot export and restoring whole disks only, is in
the manual, under "Over the SOAP API".

`copy` reads a full backup and the incrementals taken on top of it and writes
what they add up to as one new full backup, in the same repository or in
another one — which is also how a backup is recompressed, re-keyed, or moved
between a folder and a bucket. A chain may also start with an incremental, or
be a single backup of either kind, and the copy is then of the same kind as its
first backup: that is how another repository is kept up to date one new backup
at a time. The storage it reads from is described by `--source-<...>` options
that each fall back to the destination's.

See [doc/abr-vmdk-tool.md](../doc/abr-vmdk-tool.md) for the full manual: every
command's options, sample invocations, immutability/retention handling, the
`remove` confirmation prompt, and the `--json` result shape for each command.

One thing surprises callers who script this tool: `remove` asks for a `[y/N]`
confirmation on stdin unless `--force` is given. A subprocess with no stdin
reads an empty answer and aborts.

## JSON Output

Every command takes `--json`, which replaces the report it ends with by a single
JSON object. It covers the result only. A long `backup`, `restore` or `verify`
still reports progress first, and those percentages stay plain text — the same
`NN%` the interactive form shows, but one per line and flushed as it happens,
rather than rewritten in place with a carriage return:

```console
$ abr-vmdk-tool.sh backup --json --folder /srv/backups --name web01-sda --source /dev/sda
Data to read: 21474836480 bytes in 1 range(s)
2%
4%
...
100%
{
  "command": "backup",
  "status": "ok",
  ...
}
```

So a caller reads stdout a line at a time: every line up to and including `100%`
is progress, and the JSON document is everything from the first `{` onward. A
`backup` starts with a line that says how much it is going to read.

Two other things stay off stdout so as not to interleave with that: `remove`
asks for its confirmation on stderr, and `meta_load` hands the blob back as a
`metadata` string field instead of writing it out raw. Human-readable
diagnostics keep going to stderr, and exit codes are unchanged.

```console
$ abr-vmdk-tool.sh info --json --folder /srv/backups --name web01-sda
{
  "command": "info",
  "status": "ok",
  "backup": "/srv/backups/web01-sda",
  "name": "web01-sda",
  "kind": "full",
  "sectors": 41943040,
  "sector_size": 512,
  "physical_sector_size": 512,
  "raw_data_size": 8471179264,
  "compression": "zstd",
  "compression_level": 3,
  "stored_data_size": 3016784896,
  "compression_ratio": 0.356124,
  "encryption": "AES-256-GCM",
  "key_derivation": "argon2id"
}
```

`command` and `status` are always present. `status` is `ok`, `error`, or
`aborted` — the last only from a `remove` the operator declined. A failure still
produces one document, carrying the same message that went to stderr:

```console
$ abr-vmdk-tool.sh info --json --folder /srv/backups --name ghost
{
  "command": "info",
  "status": "error",
  "error": "failed to open backup 'ghost'"
}
```

`verify` is the one command that reports a failed check as data rather than as a
malfunction: a corrupt backup still yields the full document, with `intact`
false and a `corrupt_ranges` count, alongside the non-zero exit status.

`--help` is exempt and stays plain text.

`meta_load` embeds the stored blob verbatim as a JSON string, so the result is
valid JSON exactly when the blob is valid UTF-8. That holds for the manifests
the backup server stores, which are themselves JSON.

## VDDK and the Library Search Path

This section is about Linux.

The VDDK bundle ships its own `libstdc++`, `libcrypto` and `libcurl`, all older
than what this binary is compiled against, and it `dlopen`s transport plugins
that need a dozen libraries found nowhere but the bundle. Those plugins carry no
RPATH, so `LD_LIBRARY_PATH` is the only search path that reaches them — and
glibc reads that variable once, at process start, which is why the launcher and
not the tool is what sets it. The launcher exports, in order:

- the bundle's `lib64`, when a bundle was found, or the directory of the file
  `ABR_VMDK_TOOL_VDDK_LIB` names. It leads, so that the plugins resolve.
- a vendored `lib/` directory beside the binary, if the package build put one
  there.
- `/usr/local/lib`, where `libcrc32c.so.1` is installed.

The tool then `dlopen`s `libvixDiskLib.so` by bare name and lets the loader pick,
unless `ABR_VMDK_TOOL_VDDK_LIB` names a file, which it loads as given. Whichever
installation that turns out to be is read back with `dlinfo(RTLD_DI_ORIGIN)` and
handed to `VixDiskLib_InitEx`, so the plugins are looked for in the same bundle
the library itself came from.

The bundle leading the search path would normally be a problem, since its older
`libstdc++`/`libcrypto` would be found ahead of the system copies the binary was
compiled against. It is not, because the binary carries a `DT_RPATH` naming the
compiler's runtime directories, and RPATH is searched before `LD_LIBRARY_PATH`
for everything the process loads — the `dlopen`ed plugins included, which is
why the link uses `-Wl,--disable-new-dtags` to get `DT_RPATH` rather than the
default `DT_RUNPATH`.

Those runtime directories are taken from CMake's implicit link directories, but
only the entries under a system prefix are kept. CMake derives that list by test
linking with the configured flags, so a `-L` pointing at a package build's
staging tree would otherwise be embedded in the shipped binary — a path that
does not exist on the target machine, is writable there by anyone who cares to
create it, and is searched ahead of everything else.
