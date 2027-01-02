# Changelog

All notable changes to `abr-vmdk-tool`, `abr-vhdx-tool`, `abr-nbd-tool` and `nbdkit-abr-plugin` are recorded here.

A release is a tag, `v<year>.<month>` and then `v<year>.<month>.<n>`, on its
release branch (`v26.09.x` for 26.09); fixes reach a release branch from `main` by
cherry-pick.

## Unreleased

### Added

- `backup`, `copy`, `empty`, `info` and `verify` report the SHA-256 of the whole
  index of a backup, as `index_digest` under `--json`. `restore`, `copy` and
  `verify` take it back with `--index-digest`, and `nbdkit-abr-plugin` with
  `index-digest=`: a backup whose index has another digest is refused before any
  target is opened. The index holds a checksum of every stored block, and a
  change of it with matching checksums, or another complete backup in its
  place, passed `verify` and restored wrong data. (abr-backup-lib)
- `verify --quick` checks the index and compares the data file with it, in one
  request and without reading the data, by its size and by the checksum that S3
  storage keeps. It proves that the right data was stored, and not that the
  storage still holds it intact. Backups on S3 are uploaded with a CRC32C of
  each part and of the whole object for that. Storage that does not support
  them works as before, and the check says that the data was not compared.
  (abr-backup-lib)
- `backup` says how much it is going to read before it reads any of it, as
  `Data to read: N bytes in M range(s)` ahead of the percentages, and repeats it
  in its `--json` result as `bytes_read` and `ranges_read`. abr-core asked
  vCenter for the changed areas of each disk itself to know that.
- An incremental of a vSphere disk whose `--change-id` vCenter does not accept,
  for example after the change tracking of the disk was reset, fails with
  `"error_code": "change_id_refused"` in its `--json` result and with vCenter's
  reason. Before, it was an error like any other, `Error caused by file` with
  the path of the disk. (abr-disk-lib)

### Fixed

- `restore --force` of an incremental onto a VHD or VHDX with an NTFS volume
  could change blocks on it that the incremental does not hold, and still end
  with exit code 0. Windows mounted the volume before the tool had taken the
  disk offline, and a mount writes to it. The update of a Hyper-V replica does
  just that, so the replica of a Windows VM could differ from its restore point.
  A disk is hidden from Plug and Play now while it is restored to, and nothing on
  it is mounted. A restore to a new disk was not affected. (abr-disk-lib)
- A backup or a copy is sent to a file repository while it is written, and at
  most 64 MiB of it are left for the end. Linux kept up to gigabytes in memory
  until the file was closed. On a slow NAS that took minutes in which the tool
  showed no sign of life, and the backup server gave up on it.
  (abr-backup-lib)
- A backup is refused when the records of its index have no length, lie outside
  of the disk, overlap, leave gaps in the data file, or do not add up to the
  sizes in the header. Its checksums alone said that it was good, and a restore
  left such blocks out. (abr-backup-lib)
- A backup whose index claims more records than its file holds is refused before
  memory is taken for them. A changed header with a matching checksum made the
  tools ask for up to 128 GiB. The same goes for an index that was only made
  longer, as a sparse file, and for one that claims more than the 134,217,727
  records a backup can have. (abr-backup-lib)
- The size of an index was computed in 32 bits, so a backup of 134,217,728
  stored blocks or more would have been written as one without most of its data.
  Sizes take 64 bits now, an index is read in pieces, and a backup that needs
  more than 134,217,727 blocks fails with a message and leaves nothing behind.
  (abr-backup-lib)

- A disk that was overwritten with `--api soap` right after an interrupted
  restore to it kept its old change tracking, and `restore` reported success. The
  next backup left out restored data and did not say so: a full backup of a disk
  that had been empty before held nothing at all. ESXi keeps the disk open for
  about a minute after the interruption and cannot reset the tracking meanwhile.
  `restore` waits for it now, and fails when the tracking was not reset.
  (abr-disk-lib)
- An interrupted `restore --api soap` to a new disk took about five minutes to
  remove its temporary VM, for which vCenter had to wait. It ends within a few
  seconds now. (abr-disk-lib)
- `nbdkit-abr-plugin` with `read-mode=cache` read the same stored blocks again and
  again when many small files were restored from S3. It took small files that lie
  near each other for one large file, fetched blocks ahead that nobody read, and
  evicted the blocks it had just read first. Ten downloads of 43 MiB in all
  received 731 MiB in the lab, and now receive 36 MiB. Large files are fetched
  ahead as before. (abr-backup-lib)

### Changed

- An incremental with `--api soap` at a snapshot, or of a running VM, asks
  vCenter only for the changed areas of the disk, and no longer for all of its
  allocated ones as well. (abr-disk-lib)
- vsphere-soap-lib is updated. It keeps the session of a long `--api soap`
  transfer alive, logs in again when vCenter ended it, gives up on a server that
  stops answering, and compresses the data of a restore faster. (abr-disk-lib)
- A source or a target file that cannot be opened, read or written is reported
  with the reason the system gives, such as `Permission denied`. On Linux only
  the path was named. (abr-disk-lib)
- `backup` asks what there is to read before it creates the backup, so one that
  fails there leaves nothing in the repository, not even until it is removed.
- Stored blocks of a backup on S3 that lie next to each other are read with one
  request of up to 4 MiB. Each was a request of its own before, often for 40 to
  60 KiB, so over a link with latency the requests decided the time. This holds
  for `restore`, `copy`, `verify` and `nbdkit-abr-plugin`, and for backups that
  are stored already. In the lab, the restore of a Proxmox VE full with 2,356
  blocks took 137 requests in place of 2,358 and the same bytes. Over a link of
  56 ms, a restore of 81 MiB of stored data took 5 s in place of 16 s. The memory
  for blocks read ahead has the same limit as before, and backups on file storage
  are read as before. (abr-backup-lib)
- `verify` of a backup on S3 reads on 8 threads, or as many as `--read-threads`
  says, in place of one block after another: 4 s in place of 92 s for the same
  backup over that link. A block that does not pass is read again on its own
  before it is reported, so damage is named block by block as before.
- An interrupted `restore`, `copy` or `verify` gives up the S3 requests under way
  in place of waiting for them.
- Reads of a backup on S3 and the requests of its upload are tried for up to 45 s
  and the time of the last attempt, with growing pauses, while the storage
  refuses them for a temporary reason. The SDK alone gave up after three attempts
  within a few seconds, so a rate limit or a restart of the storage ended a
  backup, a restore or a copy of hours, and an I/O error came up in a file-level
  restore. Listings, metadata and errors that are not temporary are reported as
  fast as before. (abr-backup-lib)
- `verify` ends with an error when an S3 storage goes away and stays away. It
  called every block it could not read corrupt. (abr-backup-lib)
- The `error` in the `--json` result of a failed `restore`, `copy` or `verify`
  says what the storage answered. It was often that several blocks could not be
  read at once, which is a warning now, since each is read again. The lines on
  standard error are the same as before otherwise.

## [v26.12] - 2026-12-25

`abr-vmdk-tool` runs on Windows as well as on Linux.
`abr-nbd-tool` and `nbdkit-abr-plugin` back up and restore the disks of Proxmox VE VMs over NBD.

### Added

- `abr-vhdx-tool restore --block-size BYTES` gives a dynamic disk that the
  restore creates the block size of its source. With the default of 32 MiB
  the copy of a disk made with 1 MiB blocks took more room than the original.
  `--fixed` creates the target as a fixed disk, so that one no longer has to
  be restored as dynamic and converted, which wrote the data twice and needed
  room for both files. While Windows fills a fixed disk with zeros the tool
  reports how far the creation is. (abr-disk-lib)

- `--stdin-keys`, in every tool, also takes `access-key` and
  `source-access-key`, and `nbdkit-abr-plugin` takes `access-key` in nbdkit's
  `-FD` and `+FILE` forms, as it takes `secret-key`. The whole of a
  repository's S3 credentials can so stay off the command line, where every
  process on the host can read them. `--access-key` and a plain `access-key=`
  work as before; for the plugin, an access key that itself starts with `-` or
  `+` has to come from a descriptor or a file.

- `--group-write`, in every tool: a file storage folder its group may write
  into, such as the root of a repository an admin shares over SMB by hand for
  the hosts, is opened instead of refused, and kept as it is. Others must
  still have no access to it. Without the option the rule is as before: `750`
  or stricter. The source of a `copy` never takes it.

- `info --key`, in every tool: tells whether a key decrypts a backup, from its
  first stored chunk, so a backup server can find which key each restore point
  of a rebuilt catalog was written with.

- `list --recursive` and `list --metadata`, in every tool: the names in every
  subfolder as `subfolder/name`, and the names that hold a metadata blob, with
  or without a backup, so a backup server can find its sessions and manifests
  through the tool on file and S3 storage alike. A folder that cannot be read
  fails the listing and is named in the error.

- `meta_load --recursive` and `info --recursive`, in every tool: one run reads
  the metadata called `--name` in every folder under `--path`, or what `info`
  says of every backup there, several at a time (`--read-threads`, 8 on S3 and
  4 otherwise). Each name gets one JSON line in `--target`, and one that cannot
  be read has a line with the reason without failing the others. A backup is
  read from its index header alone, so its records stay unread. On the lab S3
  storage 40 manifests took 0.7 s this way, and 11 s with a process each.

- `info` of a backup held immutable also reports `retention_till`, the moment
  the hold ends.

- `meta_load` tells a name that holds no blob from a blob that cannot be read:
  `no metadata is stored under '<location>'`, with `"not_found": true` in the
  `--json` error document.

- `nbdkit-abr-plugin`, for Linux: an nbdkit plugin that serves a chain of
  backups read-only over NBD as the disk it restores to, for Proxmox VE
  restores, where `qemu-img` reads each disk from it. `folder`, `path` and
  `chain` name the backups, on a file repository or with `mode=s3` on S3;
  `key` and `secret-key` also take nbdkit's `-FD` and `+FILE` forms, which keep
  secrets off the command line. It reads through backuplib's `ChainDecoder`,
  one request at a time, with stored blocks fetched ahead on threads of their
  own: `read-mode=ahead` for restores, `read-mode=cache` with `cache-size` and
  `cache-chunks` for random access, `threads` and `read-ahead` for both, by
  default 8 and 16 with `mode=s3` and 4 and 8 otherwise. It
  reports where the chain holds data as block status, and refuses a chain that
  starts with an incremental. A chain
  on a file repository is opened before nbdkit writes its pidfile, so one that
  does not open stops nbdkit first.

- `empty`, in every tool: writes an incremental backup that holds no data on top
  of `--parent`, with the parent's geometry, compression and encryption, for a
  disk that has not changed since the parent was taken. A backup server records
  one for a stopped VM that has not run since its last backup, instead of
  reading the whole disk again. It is restored and merged like any other
  incremental.

- `abr-nbd-tool`, for Linux: backs up a disk exported over NBD, such as the
  backup export Proxmox VE hands to a backup provider for each disk of a VM,
  through libnbd and abr-disk-lib's new NBD backend. `--nbd` takes a Unix
  socket path or an NBD URI and `--export` the export's name. A full backup
  skips what the export reports as reading zero; `--type incremental
  --change-id BITMAP` reads the blocks of a QEMU dirty bitmap, and an export
  without that bitmap is an error rather than a full read. `--bwlimit` limits
  the read rate, and `--discard` discards each range after reading it, which
  frees the fleecing image of a PVE backup export. Restores and the storage
  commands are the shared ones. Built where libnbd 1.18 or later is installed
  (`ABR_BUILD_NBD_TOOL`), with an end-to-end test against
  `qemu-storage-daemon` under `ctest`.

- `abr-vmdk-tool.exe`, for Windows 10 / Windows Server 2016 and later: one self-contained `.exe` like
  `abr-vhdx-tool.exe`, built beside it by the `windows` and `windows-cross` targets, with the same commands and
  options as on Linux.
  `--api vddk` loads `vixDiskLib.dll` beside the tool or from `PATH`, or the library `ABR_VMDK_TOOL_VDDK_DIR` (its
  `bin`) or `ABR_VMDK_TOOL_VDDK_LIB` names; with no launcher on Windows, the tool reads both variables itself and
  refuses one that does not resolve.
  `--api soap` is built in too, and asks vSphere what changed for a VDDK incremental as on Linux.
  The directory of a library named either way goes on the process's DLL search path, where VMware's library finds
  the plugins it loads for itself.
  VMware's VDDK for Windows (8.0.3 and 9.1) and LibreVDDK's Windows build both serve, over NBDSSL and NBD, and
  either header builds the tool (`VDDK_DIR`).
- Without `--vddk-config`, the Windows tool hands the VDDK its configuration in a file in the account's temporary
  directory, created by the run alone and removed at its end, and `tmpDirectory` defaults to
  `%ProgramData%\AltaStor\vddk` when that directory exists.

### Fixed

- A backup to file storage that was killed outright (`SIGKILL`, a crash, a
  power loss) left an empty `<name>.abri` beside a part of the data. `list`
  reported it as a backup, and `info`, `verify` and `restore` failed on it.
  The index is now written as `<name>.abri.tmp` and gets its name only when
  the backup is complete, so `list` shows nothing of a killed run. `remove`
  deletes what it left, and until then a backup under the same name is
  refused, as a second run of a backup that is being written is. The data
  file, the index and their folder are flushed to stable storage before a
  backup is reported as written, which the tools left to their caller before;
  a flush that fails fails the backup. Backups written before open as they
  did. It holds for every tool, for `backup`, `copy` and `empty`; S3 storage
  never had the problem. (abr-backup-lib)

- A backup or copy to S3 failed once it had stored about 49 to 78 GiB, after
  uploading all of it: the data file is one multipart upload, S3 takes 10,000
  parts in one, and every part had 5 to 8 MiB. The parts are now sized from
  the disk. They start at 5 MiB and grow evenly, so that 10,000 of them hold
  the whole disk, while a small backup of a large disk keeps small parts and
  the memory they take. Disks up to 47 GiB upload as before. A disk over
  47 TiB, more than S3 can take in one upload, is refused before anything is
  written. It holds for every tool, for `backup` and for `copy`; the format
  is unchanged. A part is no longer copied in memory before it is sent.
  (abr-backup-lib)

- Removing a backup deletes its index first, and the data only after it. A
  removal that stopped halfway left a backup that was listed and failed at
  its first read. While the index cannot be removed, as under Object Lock,
  the data is kept as well. (abr-backup-lib)

- A backup or copy to S3 under a name that was taken could destroy the backup
  stored there. Any failed answer to the check of the name, such as from an
  overloaded server, counted as a free name; the run then failed at the data
  object, and its cleanup deleted the index of the stored backup. The name is
  now free only when the storage says that there is no such object.
  (abr-backup-lib)

- `remove` left metadata that had been saved more than once in a versioned S3
  bucket, as every bucket with Object Lock is: it deleted the newest version
  and reported success, and the version before it took its place. It now
  deletes all of them, and fails while Object Lock holds one.
  (abr-backup-lib)

- An encrypted backup is refused when the system has no random data for its
  key, instead of being written with a key that was never set.
  (abr-backup-lib)

- `abr-vhdx-tool` takes the Windows libraries it imports from System32
  alone. Windows looks for a library that is not one of its known ones in the
  folder of the executable first, and the tool is copied to Hyper-V hosts and
  run there as an administrator, so a library of the same name beside it was
  loaded with those rights. The executable now carries a load configuration
  with the System32 search flag, which MinGW's linker does not write: the
  build sets it right after the link (`cmake/set-load-config.py`, which needs
  Python 3; MSVC gets `/DEPENDENTLOADFLAG`). Libraries loaded later by name
  come from System32 as well.

- On Windows the tools no longer let OpenSSL read a configuration file.
  The OpenSSL that vcpkg builds looks for `openssl.cnf` in `/etc/ssl`, which
  on Windows is `C:\etc\ssl`, a folder any local user may create, and loads
  the provider libraries that file names. An encrypted backup or restore run
  by an administrator so loaded a library of a local user's choice. Nothing
  in the tools needs a configuration file. (abr-backup-lib)

- A connection to S3 gets 5 seconds and stalled data 30, up from 1 and 3. A
  pause of a few seconds on the way to the endpoint failed all attempts
  before. (abr-backup-lib)

- A bucket that cannot be reached is reported as such, with the network's
  cause, instead of as a bucket that could not be created. (abr-backup-lib)

- An S3 repository opens without asking the EC2 instance metadata service
  for a region when the caller names a region or an endpoint of its own.
  Outside EC2 that question only waits for a connection to time out: 21
  seconds on Windows, in every run of a tool. (abr-backup-lib)

- `meta_save` on S3 refused a blob on standard input with `MissingContentLength`,
  since a pipe has no length to give; the blob is read into memory first.

- `meta_save` on a file storage wrote the blob in place, so a crash or a full
  disk could leave a truncated blob, and created missing folders with the
  process umask. It now writes a temporary file, flushes it, renames it over the
  old blob and flushes the folder, and creates folders with `0750` and the blob
  with `0640`.

- `meta_save` and `meta_load` stored and read a blob at the top of an S3 bucket
  as `/<name>.abrm`, a key `remove` and `retention` never touched.

- A backup to a network share that lost writes the kernel made in the
  background, say across a reconnect, was finalized as if complete: every
  write had succeeded, and only closing the file reported the loss, which went
  unchecked. The restore failed with a CRC mismatch. Such a backup now fails
  and is discarded; the same holds for metadata saved with `meta_save`.
- An S3 download that the SDK tried again after a failed attempt wrote past
  the bytes the failed attempt had left in its buffer, so the read failed with
  "Failed to flush response stream"; a retried metadata download would have
  appended a second copy. Each attempt now starts from the beginning, and a
  metadata download that cannot be written to its target fails instead of
  reporting success.
- A temporary error of an S3 storage, such as `503 SlowDown` under load, was
  not tried again for a read shorter than the text of the error, about 150
  bytes: the almost empty blocks of a disk, and the index of a backup with few
  blocks. One such answer made `verify` report an intact backup as corrupt and
  could fail a `restore` or a `copy` with "Failed to flush response stream".
  A read of any size is now tried again. So is a longer one after an error
  that only its text tells to be temporary, such as `400 RequestTimeout`.
  A read that fails in the end names the storage's own error, and an answer
  of another length than asked for fails the read. (abr-backup-lib)
- A file repository's failed create, open, write or read now says why, from
  errno, in an `Error:` line, which `--json` reports as the error. A failed
  write used to print a meaningless byte count instead.

- On Linux, a tool whose output went to a process that had ended died of
  SIGPIPE at its next progress line, before it could discard a partial
  backup. That is what a stopped backup task does to the tools it runs: it
  ends them and the process reading their output together, and the partial
  backup stayed in the repository. The tools now ignore SIGPIPE, so the write
  fails instead and an interrupted backup is still discarded.

- Each index record of a backup carried three reserved bytes that the writer
  never set, though the format defines them as zero: they held whatever the
  memory had held before, so two backups of the same data were not identical.
  They are now zero. Restores were not affected, and backups written before
  are read as they are.

- `abr-vmdk-tool --api soap` without `--thumbprint` accepted a certificate
  that any trusted CA had issued, for whatever host. It now also requires the
  certificate to name the host it connects to, as an IP address or a DNS
  name, and a failed handshake says why, such as "IP address mismatch". On
  Linux it finds the trusted CAs where Debian/Ubuntu, RHEL/Fedora and SUSE
  keep them, or where `SSL_CERT_FILE` and `SSL_CERT_DIR` say, rather than
  only where the OpenSSL it was built with looks. A `--thumbprint` still
  replaces both checks.

### Changed

- A full backup looks for the empty blocks of a disk 8 bytes at a time instead of one by one, which takes less CPU
  time. (abr-backup-lib)

- A full `abr-vhdx-tool backup --vhdx` reads only the blocks that the disk, or
  a parent of a differencing disk, has allocated. It read the whole virtual
  size until now, also the parts that were never written. A disk that does not
  tell what it has allocated is still read whole. (abr-disk-lib)

- On Linux, `abr-vmdk-tool`, `abr-nbd-tool` and `nbdkit-abr-plugin` load
  OpenSSL, curl and zlib from the system, so that their security fixes come with
  the system's updates. vcpkg builds the AWS SDK against them in place of its
  own static copies, which `abr-nbd-tool` and `nbdkit-abr-plugin` carried until
  now; `abr-vmdk-tool` linked the system's before them, and no longer needs to.
  The configure refuses a Linux build where vcpkg built any of them.

- The `tmpDirectory` of the tool's own VDDK configuration is written in double quotes, as VMware's guide writes it, so
  that a `#` in the directory is not read as a comment.

- A restore with `--api soap` compresses the VMDK stream it uploads on up to
  8 threads, and on Windows an HTTPS connection is no longer held to about
  45 MiB/s.

- A backup of a powered-off VM with `--api soap` reads the disk ahead over
  up to 8 HTTPS connections and slows down when the server answers that it is
  busy. A full backup is faster. An incremental may read much more than the
  changed areas, since the space around them is fetched as well, but it stores
  only what has changed. (abr-disk-lib)

- `restore` and `copy` read their chains through backuplib's `ChainDecoder`:
  threads fetch and decode the stored blocks ahead of the copy, so S3 requests
  overlap and decompression and decryption use several cores, and a block
  split by a newer backup's block is decoded once instead of once per part.
  `--read-threads` and `--read-ahead` set how many threads and blocks; by
  default 8 and 16 for a chain on S3 and 4 and 8 otherwise. The chain's merge
  plan comes from backuplib as well.

### Security

- The key of an encrypted backup is stretched before it is used. Until now
  one SHA-256 of the key wrapped the data key of a backup, without a salt, so
  whoever had a copy of a repository could try millions of keys a second, on
  all its backups at once. New backups derive the wrapping key with Argon2id
  (64 MiB of memory, 3 passes), salted with the IV of the backup, and wrap
  the data key with AES-256-GCM. Its tag tells a wrong key when the backup is
  opened, also for a backup that stored nothing. `info` names the protection
  as `key_derivation`, `argon2id` or `sha256`. Backups written before are read
  as before and keep their weaker protection; `copy` writes a new backup with
  the current one from them. A tool older than this change cannot read the new
  backups and reports that the key does not decrypt them. The format version
  stays 1: a flag and three fields in reserved bytes of the index header carry
  the change. The tools need OpenSSL 3.2 or newer. (abr-backup-lib)

## [v26.11] - 2026-11-26

`abr-vmdk-tool` reaches VMware disks over the vSphere SOAP API as well as through the VDDK.
Both tools restore a chain of backups in one run, copy incrementals, hold a backup under Object Lock until a date and
read their secrets from standard input.

### Added

- `abr-vmdk-tool --api soap`: VMware disks over the vSphere SOAP API and HTTPS,
  through vsphere-soap-lib, with no VDDK on the host. Backups of powered-off
  and running VMs, at a `--snapshot` or at a snapshot of the tool's own, full
  or incremental by changed block tracking, reporting `next_change_id` for the
  next incremental. Restores of a whole disk, a full backup or a chain that
  starts with one, overwriting a VM's disk in place or creating a new one,
  attached to a VM or placed at a datastore path. `--quiesce`, `--cluster` and
  `--resource-pool` go with it. `--api vddk` stays the default where the
  tool is built with the VDDK, and the tool now builds with either or both
  (`ABR_DISK_WITH_VDDK`, `ABR_DISK_WITH_SOAP`).
  A disk created on a VM goes on a controller with a free unit, SCSI first on a VM without disks.
- `abr-vmdk-tool --vddk-config FILE`: a configuration file handed to the VDDK when it starts (`VixDiskLib_InitEx`), for
  its transport and logging settings.
  A file that cannot be read is an error rather than a silent fall back to the VDDK's defaults, and `--api soap`
  refuses the option.
- Without `--vddk-config`, `abr-vmdk-tool` hands the VDDK a configuration of its own.
  It switches on writes over NBD and HotAdd for LibreVDDK, which keeps them off by default, and sets `tmpDirectory` to
  `/var/log/altastor-backup/vddk`, or to the directory `ABR_VMDK_TOOL_VDDK_TMPDIR` names, when that directory exists.
  The VDDK's logs and temporary files are then kept there; the tool never creates the directory.
- `ABR_VMDK_TOOL_VDDK_LIB`, read by the launcher: the VDDK library file itself, under whatever name it has, in place
  of a VDDK root.
  Its directory leads the library search path and the tool loads exactly that file.
  Setting it together with `ABR_VMDK_TOOL_VDDK_DIR` is refused.

- `restore --source-names LIST`, in both tools: restore a chain of backups in
  one run in place of `--name`, the backup to start from first and the
  incrementals on top of it in order, checked as `copy` checks it. Each block is
  written once, as the last backup that changed it holds it. A chain that
  starts with an incremental needs `--force`, like a single one. Under `--json`
  a chain is reported with `source`, `source_names` and `merged_from` in place
  of `backup` and `name`. The `--source-<...>` storage options are now refused
  by `restore` rather than ignored.
- `copy` of a single backup, full or incremental, and of a chain that starts
  with an incremental, in both tools. The new backup is of the same kind as the
  first one of the chain; several incrementals merge into one incremental of
  the first one's parent, which `restore --force` applies like any other. A
  second repository, and a disk restored from it, can so be kept up to date
  one new backup at a time rather than by copying the whole disk again. Under
  `--json`, `kind` reports `incremental` for such a copy.
- `--retention-till DATE`, in `backup`, `copy` and `retention` of both tools:
  hold a backup under S3 Object Lock until a moment given in UTC, as
  `YYYY-MM-DDTHH:MM:SSZ`, rather than for `--retention` days counted from the
  moment the backup is created. Every disk of a VM can so be held until the
  same date, however long each one takes to back up. The two options are
  mutually exclusive; a date already passed is refused. Under `--json` the hold
  is reported as `retention_till` in place of `retention_days`. `--ret` is no
  longer an unambiguous prefix of `--retention`.
- `--stdin-keys`, in both tools: read the secrets from standard input as
  `name=value` lines rather than from the command line, where every process on
  the host can read them. It takes `key`, `secret-key`, `source-key` and
  `source-secret-key`, and in `abr-vmdk-tool` also `password`, the vCenter or
  ESXi password. Input ends at an empty line or at EOF; the rest of stdin is
  left for `remove`'s confirmation and `meta_save`'s data. A trailing `\r` is
  dropped, for PowerShell and Windows consoles. An unknown name, a name given
  twice, an empty value, and a secret given both on the command line and on
  stdin are refused. Error messages name the secret but never show its value.
- `test/hyperv/Test-SmbShare.ps1`: backs up every disk of a VM, full and
  incremental, to a repository on an SMB share, verifies it there and checks
  the restores by SHA-256, with and without encryption. The share is
  connected from a `SecureString`, so its password is on no command line.
- `hv.py run --secret PARAM=VAR`, which passes a local variable to a test
  script as a `SecureString` parameter rather than in the script text, which
  PowerShell 5.1 may log. The Hyper-V test scripts now pass every key through
  `--stdin-keys`.
- `abr-backup-lib/doc/abr-backup-format.md` describes the `.abr` format field by field: the index and the data file,
  chunking and zero blocks, encryption, the integrity checks and the commit protocol.
- `NOTICE` and `THIRD-PARTY-NOTICES.md`: the attribution of the tools, and the notices and licenses of the third-party
  software each tool has built in. `cmake --install` puts them in `share/doc/abr-disk-tools` along with `LICENSE`.
- The READMEs and the manual name LibreVDDK, a free and open-source drop-in replacement for VMware's VDDK library, and
  describe how `abr-vmdk-tool` is built and run with it.

### Fixed

- `retention` on a name that holds only metadata, such as a VM manifest stored
  with `meta_save` next to the backups of its disks, held the `.abrm` but then
  failed with NoSuchKey on the `.abrd` and `.abri` it never had. The index now
  decides what a name holds: with it, `.abrd` and `.abri` are held as before;
  without it, the `.abrm` alone is. A name that holds neither, or an index
  without its data, is reported as such.
- A header, index or chunk whose stored CRC32C was 0 was read unchecked, since 0 used to mean "not checksummed": a
  zeroed field, or a chunk whose real checksum is 0, passed `restore`, `copy` and `verify`.
  Every CRC32C is now checked whatever its value.

### Changed

- `abr-vhdx-tool.exe` is built against the Universal C Runtime (UCRT) rather
  than `msvcrt.dll`. The cross build uses `x86_64-w64-mingw32ucrt-g++`
  (Debian's `g++-mingw-w64-ucrt64`) by default, and `ABR_MINGW_TRIPLE` names
  another UCRT toolchain; a native build needs the MSYS2 UCRT64 environment.
  A non-UCRT compiler is refused at configure time.
- An incremental over the VDDK asks vSphere what changed since `--change-id` through the SOAP API
  (`QueryChangedDiskAreas`), and reads the data through the VDDK as before.
  It takes a tool built with the SOAP API and a disk on a host; a local VMDK has no incrementals.
- A backup whose records point into a data file other than its own, which no version writes, is refused, and the
  tools no longer build on a big-endian host, where the index would not match the format.
  Backups written by earlier versions restore unchanged, encrypted ones included.
- The copyright lines of the sources and of the Windows version resource read Norvitex OÜ (AltaStor.com).
- The `abr-disk-lib` submodule comes from a new repository, whose history starts in November 2026.
  The `abr-disk-lib` commits that the 26.09 tags pin are not in it.

## [v26.09.2] - 2026-10-15

Three changes from `main`, cherry-picked onto `v26.09.x`.

### Added

- `ABR_VERSION`, numeric with up to four parts of 0..65535, sets the project
  version and the `FILEVERSION`/`PRODUCTVERSION` of every `.exe`;
  `ABR_VERSION_STRING`, any text, is what `--version` prints and the version
  resource's strings. Both are checked before `project()`.

### Fixed

- `abr-vmdk-tool` exited 0 from every backup or restore that failed after its
  disk was opened: an `atexit` handler that libvmacore registers ends the
  process with a hard-coded 0, overriding `main`'s return value. A restore
  from a backup with a corrupted data file reported the CRC32C mismatch and
  `"status": "error"`, yet a caller going by the exit status took it as a
  success. The tool now flushes its streams and leaves through `_exit()` with
  the status the command returned.
- Backups against a standalone ESXi host failed with "The command is not
  supported on remote objects".

### Security

- MinGW builds are hardened for every target: `-fstack-protector-strong`,
  `_FORTIFY_SOURCE=2` outside Debug unless already given, and explicit
  `--dynamicbase`, `--nxcompat` and `--high-entropy-va`, so a package build
  can drop the distribution's ELF-only flags safely.

## [v26.09.1] - 2026-10-13

The same commit as 26.09; no changes.

## [v26.09] - 2026-10-13

The first release from this repository, which joins `abr-vmdk-tools`,
`abr-vhdx-tools` and their shared `abr-tools-lib` (now `common/`) into one
tree that builds one tool per virtual disk format:

- `abr-vmdk-tool`, for Linux: plain files and VMware VMDKs, local or on an
  ESXi host or a vCenter, through the VDDK.
- `abr-vhdx-tool`, for Windows 10 / Server 2016 and later: plain files, disks
  and volumes, and Hyper-V VHD, VHDX and AVHDX through the Windows virtual
  disk service.

Both have the same commands (`backup`, `restore`, `copy`, `list`, `info`,
`verify`, `remove`, `retention`, `meta_save`, `meta_load`), the same options
apart from their hypervisor's own, the same `--json` results, and read and
write the same `.abr` repositories on file and S3 storage.

### Added

- `ABR_TARGET` (`linux`, `windows`, `windows-cross`, `auto`) chooses what a
  build is for, and the `linux`, `windows` and `windows-cross` presets build
  each in a directory of its own.
- `ABR_ENABLED_TOOLS` names the tools to build (`vmdk`, or `vmdk,vhdx`), in
  place of the per-tool `ABR_BUILD_<FMT>_TOOL` switches, which still apply
  when it is empty. Naming a tool the target cannot build, or one that does
  not exist, stops the configure.
- `VDDK_DIR` defaults to `../vddk`, beside the repository checkout.
