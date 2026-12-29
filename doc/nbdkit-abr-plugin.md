# nbdkit-abr-plugin — Reference

`nbdkit-abr-plugin` serves a chain of `.abr` backups read-only over NBD, as the
disk the chain restores to. A Proxmox VE restore runs one nbdkit process per
disk with it, and PVE's `qemu-img` reads the disk through a kernel NBD device.
The tools back the disks up; see the [abr-nbd-tool manual](abr-nbd-tool.md).
For how to build and install the plugin, see the
[top-level README](../README.md).

```
nbdkit [nbdkit options] nbdkit-abr-plugin.so folder=DIR chain=FULL[,INCREMENTAL...] [parameters]
```

nbdkit also finds the plugin by its name, `abr`, when it is installed in
nbdkit's plugin directory. `nbdkit nbdkit-abr-plugin.so --help` lists the
parameters, and `--version` prints the plugin's version, `abr <version>`, next
to nbdkit's: the version of the tools built with it.

## Contents

- [Parameters](#parameters)
- [Secrets](#secrets)
- [What it serves](#what-it-serves)
- [Reading the chain](#reading-the-chain)
- [Opening the chain and errors](#opening-the-chain-and-errors)
- [Proxmox VE restores](#proxmox-ve-restores)
- [Examples](#examples)

## Parameters

| Parameter | Value | Meaning |
| --- | --- | --- |
| `folder` | `DIR` or `BUCKET` | The repository folder, or the bucket with `mode=s3`. **Required.** A relative folder is taken from the directory nbdkit starts in. |
| `path` | `PATH` | The subfolder of the backups in the repository, as the tools' `--path`. |
| `chain` | `NAME[,NAME...]` | The backups to serve: a full backup, then the incrementals taken on top of it, in the order they were taken, as the tools' `--source-names`. **Required.** |
| `index-digest` | `DIGEST[,DIGEST...]` | The digest of the index of each backup in `chain`, in the same order, as the tools' `--index-digest`; `-` stands for one that is not known. A backup whose index has another digest is not served. See [the digest of the index](abr-vmdk-tool.md#the-digest-of-the-index). |
| `mode` | `file` \| `s3` | Where the repository is. Default: `file`. |
| `key` | `KEY` | The decryption key, for a chain made with a key. See [Secrets](#secrets). |
| `endpoint` | `URL` | S3 endpoint. |
| `region` | `REGION` | S3 region. |
| `access-key` | `KEY` | S3 access key. See [Secrets](#secrets). |
| `secret-key` | `KEY` | S3 secret key. See [Secrets](#secrets). |
| `aws-profile` | `NAME` | A profile of the AWS configuration files, in place of the keys. |
| `path-style` | boolean | Path-style S3 addressing, as `--path-style`. Default: false. |
| `verify-tls` | boolean | Whether to verify the endpoint's certificate. Default: true; false is `--no-verify-tls`. |
| `read-mode` | `ahead` \| `cache` | How stored blocks are kept, see [Reading the chain](#reading-the-chain). Default: `ahead`. |
| `threads` | `N` | Threads that fetch and decode stored blocks ahead of the reads, at most 64. Default: 8 with `mode=s3`, 4 otherwise; 0 reads every block when it is asked for. |
| `read-ahead` | `N` | The most stored blocks fetched ahead at a time, at most 256. Default: 16 with `mode=s3`, 8 otherwise. With `mode=s3` and `read-mode=ahead`, small blocks are fetched further ahead, as many as take the memory of this many of the largest. |
| `cache-size` | `SIZE` | With `read-mode=cache`, the most decoded data kept, in nbdkit's size forms such as `256M`. Default: 256M. |
| `cache-chunks` | `N` | With `read-mode=cache`, the most decoded blocks kept. Default: 64. |

The S3 parameters go with `mode=s3`; any of them in file mode is refused. A
boolean is anything nbdkit reads as one: `true`, `false`, `on`, `off`, `1`,
`0`. An unknown parameter is refused.

## Secrets

`key`, `access-key` and `secret-key` take nbdkit's forms for passwords:

| Form | Meaning |
| --- | --- |
| `key=SECRET` | The secret itself. Other users of the machine can see it in the process list. |
| `key=-FD` | Read it from file descriptor `FD`, inherited from the process that starts nbdkit, which then closes it. Not 0, 1 or 2. |
| `key=+FILE` | Read it from `FILE`. |
| `key=-` | Ask for it, when standard input is a terminal. |

A Proxmox VE provider passes `-FD` with a pipe, so the key is in no file and on
no command line. nbdkit drops a trailing newline from what it reads. An access
key or a secret that itself starts with `-` or `+` has to be given as `-FD` or
`+FILE`.

## What it serves

- **The disk the chain restores to.** A block comes from the newest backup that
  holds it, and a block no backup holds reads as zeros: the same disk as
  `restore --source-names` writes. The size is the size of the backed-up disk.
- **Only whole chains.** The first backup must be a full backup and the others
  incrementals of the same disk; a chain that starts with an incremental is
  refused, since nothing under it holds its parent. The order of the
  incrementals is taken as given, as by the tools.
- **Read-only.** The plugin has no write operations, and the provider runs
  nbdkit with `-r` as well. It writes nothing to the repository, so a
  read-only mount of a share is enough.
- **Block status.** Data where any backup of the chain holds a block, and holes
  that read as zeros everywhere else. A block an incremental changed to zeros
  is data. Clients that read block status, such as `qemu-img` reading an NBD
  URI, `nbdcopy` and `nbdinfo --map`, skip the holes; a kernel NBD device does
  not pass block status on.
- **Block size.** Minimum 1 byte, so any read is served. The preferred size is
  the largest block the chain stores, rounded down to a power of two, 4 MiB by
  default: a read of that size and alignment decodes each stored block once.
  No maximum beyond nbdkit's own.
- **One request at a time.** The plugin uses nbdkit's `serialize_all_requests`
  thread model, with the chain opened once per process, and does not offer
  multi-conn. Stored blocks are fetched and decoded on threads of their own,
  see below.

## Reading the chain

Every stored block is read, checked and decoded whole, however little of it a
request wants, and each request to S3 waits for the endpoint's latency. The
plugin reads through backuplib's `ChainDecoder`, which keeps decoded blocks for
the requests that follow and fetches the next ones on `threads` threads, so that
fetches overlap and Zstd and AES run on several cores:

- **`read-mode=ahead`**, the default, for a client that reads the disk once from
  start to end, as `qemu-img` does in a restore. The next `read-ahead` blocks
  the chain holds data in are fetched ahead of the reads, and a block is dropped
  once its last byte has been read. A block split by a newer backup's block is
  kept until its second part has been read.
- **`read-mode=cache`**, for random access, as file-level restore reads a disk.
  Decoded blocks are kept by least recent use, up to `cache-size` or
  `cache-chunks`, whichever comes first, and blocks are fetched ahead only
  while requests move on from one block to the next. Requests that stay in one
  block, or go back and forth between a few, are taken for small files and fetch
  nothing more ahead. Blocks a large file is read through are the first to be
  evicted, so that a file read once keeps the blocks random reads come back to.

On S3, blocks fetched ahead that lie next to each other in a data file are read
with one request of up to 4 MiB. A backup is written in the order of the disk, so
this takes about ten times fewer requests for the full backup of a VM. When such
a request fails, the log names the blocks it was for, and each is read again on
its own when the disk is read there.

A read the storage refuses because it is busy is tried again for up to 45 s, as
[abr-vmdk-tool](abr-vmdk-tool.md#a-busy-s3-storage) describes, and the client waits
for it. Then the client gets an I/O error, and for the next 5 minutes an error
comes within seconds. The client must not give up on a request before that.

Each S3 request waits for the endpoint's latency, so more of them in flight pay
off there: in the lab, reading a chain from MinIO took about half as long with 8
threads as with 4. From a local or SMB repository the reads are bound by
decoding, and more threads than cores gain nothing. The threads start with the
first request, after nbdkit has forked.

## Opening the chain and errors

The chain is opened, and its indexes and its key checked, once, before nbdkit serves anything:

- **On a file repository,** before nbdkit forks into the background, writes
  its pidfile or starts its `--run` command. A chain that does not open stops
  nbdkit with exit status 1, before any of them.
- **On S3,** after the fork, because the AWS SDK starts threads that a fork
  would lose. A chain that does not open still stops nbdkit with exit status 1,
  but its pidfile has been written by then, and in the background the error
  shows only in syslog. A caller that waits for the pidfile should also check
  that nbdkit is still running; a connection to its socket fails once it has
  exited.

Errors go through nbdkit's log, each line as an nbdkit error: on standard error
in the foreground (`-f`, or with `--run`), and to syslog in the background. A
failed read is an I/O error to the client. With `-v`, nbdkit also shows the
plugin's debug lines, among them the size of the chain when it is opened and,
at exit, how many reads it served, how many stored blocks it decoded, how many
of those were fetched ahead and never read, how often a decoded block was found,
how often a request waited for one being fetched, and how many bytes it read from
the repository with how many reads.

## Proxmox VE restores

The provider starts one nbdkit per disk in the foreground, on a Unix socket,
with the repository settings and the chain from the restore file and the key
on a pipe:

```
nbdkit -f -r -U <socket> -P <pidfile> --exit-with-parent nbdkit-abr-plugin.so \
    folder=<folder> path=<path> chain=<full>,<incremental>,... key=-<fd>
```

It then attaches the socket read-only to a free kernel NBD device and hands
PVE the device, since qemu-server does not take an NBD URI as a restore source:

```
nbd-client -u <socket> /dev/nbdN -readonly
```

On an SMB repository, the provider starts nbdkit in a private mount namespace
with a read-only kernel mount of the share, so the plugin sees an ordinary
folder.

## Examples

Read a chain into a raw image, as a restore does:

```console
$ nbdkit -r -U - nbdkit-abr-plugin.so folder=/mnt/repo path=vm-101 \
      chain=vm-101-scsi0-full,vm-101-scsi0-inc1,vm-101-scsi0-inc2 \
      --run 'qemu-img convert -f raw -O raw "$uri" scsi0.raw'
```

Show where an encrypted chain on S3 holds data, with the keys from files:

```console
$ nbdkit -r -U - nbdkit-abr-plugin.so mode=s3 folder=abr-backups path=pve/101 \
      endpoint=https://s3.example.com region=us-east-1 path-style=true \
      access-key=+/run/abr/access secret-key=+/run/abr/secret key=+/run/abr/key \
      chain=vm-101-scsi0-full,vm-101-scsi0-inc1 --run 'nbdinfo --map "$uri"'
         0     4194304    0  data
   4194304    62914560    3  hole,zero
  ...
```

Serve a chain in the background until it is stopped:

```console
$ nbdkit -r -U /run/abr/scsi0.sock -P /run/abr/scsi0.pid nbdkit-abr-plugin.so \
      folder=/mnt/repo path=vm-101 chain=vm-101-scsi0-full
$ qemu-img info nbd+unix:///?socket=/run/abr/scsi0.sock
$ kill "$(cat /run/abr/scsi0.pid)"
```
