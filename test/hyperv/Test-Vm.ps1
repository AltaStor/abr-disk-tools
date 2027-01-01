# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2026 Norvitex OU (AltaStor.com)
#
# End-to-end test of abr-vhdx-tool against one disk of a Hyper-V VM, which may
# be running: the backup server's checkpoint workflow, a full and an
# incremental backup, every way of restoring them, and the refusals. Every
# restore is compared, by SHA-256, with what Hyper-V itself reads from the
# checkpoint's disk.
#
# Run it elevated on the Hyper-V host that owns the VM. See doc/testing.md.
#
# Kept ASCII only: Windows PowerShell 5.1 reads a script without a BOM in the
# ANSI code page.

param(
    [Parameter(Mandatory = $true)][string]$VmName,
    # Repository and restored disks go here; it must not exist yet. Needs room
    # for about five times the data on the disk, and for one fixed disk of its size.
    [string]$WorkDir = (Join-Path $PSScriptRoot 'work'),
    [string]$Tool = (Join-Path $PSScriptRoot 'abr-vhdx-tool.exe'),
    # Which of the VM's disks, in the order the checkpoint lists them.
    [int]$DiskIndex = 0,
    # Leave WorkDir in place, for Test-OtherNode.ps1 or for a look around.
    [switch]$Keep,
    # Leave the two reference points the test makes on the VM.
    [switch]$KeepReferencePoints
)

. (Join-Path $PSScriptRoot 'hvlib.ps1')

if (-not (Test-Path -LiteralPath $Tool)) { throw "tool not found: $Tool" }
if (Test-Path -LiteralPath $WorkDir) { throw "$WorkDir exists; remove it or pass another -WorkDir" }
$repo = Join-Path $WorkDir 'repo'
$out = Join-Path $WorkDir 'restore'
New-Item -ItemType Directory -Force $repo, $out | Out-Null

$store = @('--folder', $repo, '--path', 'vm')
$running = (Get-VM -Name $VmName).State -eq 'Running'
$before = @(Get-ReferencePoints $VmName | % { $_.InstanceID })
$disksBefore = @(Get-Disk).Count
$snap = $null

"abr-vhdx-tool $(& $Tool --version) on $env:COMPUTERNAME, VM '$VmName' ($(if ($running) { 'running' } else { 'not running' }))"

try {
    # --- full backup of a checkpoint's disk -------------------------------
    $snap = New-RecoveryCheckpoint $VmName
    $disk = @(Get-CheckpointDisks $snap)[$DiskIndex]
    "checkpoint disk: $disk"
    $full = Invoke-Tool backup --json @store --name full --vhdx $disk
    Assert-Ok 'full backup of a checkpoint disk' $full
    $rct = $full.Json.rct_id
    Assert-That 'full backup reports the RCT id' ([bool]$rct) $full.Text
    $hashFull = Get-VhdContentHash $disk
    ConvertTo-ReferencePoint $snap; $snap = $null
    $ids = @(Get-ReferencePoints $VmName | % { $_.ResilientChangeTrackingIdentifiers })
    Assert-That "rct_id is the reference point's" ($ids -contains $rct) "rct_id $rct`nreference points: $ids"

    # --- incremental against it --------------------------------------------
    $snap = New-RecoveryCheckpoint $VmName
    $disk = @(Get-CheckpointDisks $snap)[$DiskIndex]
    $inc = Invoke-Tool backup --json @store --name inc --vhdx $disk --type incremental --change-id $rct
    Assert-Ok 'incremental backup' $inc
    $hashInc = Get-VhdContentHash $disk
    $r = Invoke-Tool backup --json @store --name bogus --vhdx $disk --type incremental `
        --change-id 'rctX:deadbeef:1db9:4c87:9761:58470a221046:00000001'
    Assert-Refused 'incremental against an unknown change id' $r
    ConvertTo-ReferencePoint $snap; $snap = $null
    $r = Invoke-Tool list @store
    Assert-That 'a refused backup leaves nothing behind' ($r.Exit -eq 0 -and $r.Text -notmatch 'bogus') $r.Text

    # --- verify and restore --------------------------------------------------
    Assert-Ok 'verify full' (Invoke-Tool verify @store --name full)
    Assert-Ok 'verify incremental' (Invoke-Tool verify @store --name inc)

    $chain = Join-Path $out 'chain.vhdx'
    Assert-Ok 'restore full to a new VHDX' (Invoke-Tool restore @store --name full --vhdx $chain)
    Assert-Equal 'restored full is identical' (Get-VhdContentHash $chain) $hashFull
    Assert-Refused 'incremental restore without --force' (Invoke-Tool restore @store --name inc --vhdx $chain)
    Assert-Ok 'incremental restore with --force' (Invoke-Tool restore @store --name inc --vhdx $chain --force)
    Assert-Equal 'full + incremental is identical' (Get-VhdContentHash $chain) $hashInc

    # --- copy: the chain merged into one backup ------------------------------
    Assert-Ok 'copy full,inc into one backup' (Invoke-Tool copy --json @store --source-names 'full,inc' --name merged)
    Assert-Ok 'verify merged' (Invoke-Tool verify @store --name merged)
    $merged = Join-Path $out 'merged.vhdx'
    Assert-Ok 'restore merged' (Invoke-Tool restore @store --name merged --vhdx $merged)
    Assert-Equal 'restored merged is identical' (Get-VhdContentHash $merged) $hashInc

    # --- the other kinds of target ---------------------------------------------
    $vhd = Join-Path $out 'merged.vhd'
    Assert-Ok 'restore to a VHD' (Invoke-Tool restore @store --name merged --vhdx $vhd)
    Assert-Equal 'restored VHD is identical' (Get-VhdContentHash $vhd) $hashInc
    $raw = Join-Path $out 'merged.raw'
    Assert-Ok 'restore to a raw file' (Invoke-Tool restore @store --name merged --target $raw)
    Assert-Equal 'restored raw file is identical' (Get-FileContentHash $raw) $hashInc
    Remove-Item -LiteralPath $raw, $chain

    # --- the layout of a disk that the restore creates --------------------------
    $blocks = Join-Path $out 'blocks.vhdx'
    Assert-Ok 'restore to a VHDX with 1 MiB blocks' (Invoke-Tool restore @store --name merged --vhdx $blocks --block-size 1048576)
    Assert-Equal 'it has 1 MiB blocks' (Get-VHD -Path $blocks).BlockSize 1048576
    Assert-Equal 'and is identical' (Get-VhdContentHash $blocks) $hashInc
    $fixed = Join-Path $out 'fixed.vhdx'
    Assert-Ok 'restore to a fixed VHDX' (Invoke-Tool restore --json @store --name merged --vhdx $fixed --fixed)
    Assert-Equal 'it is fixed' ([string](Get-VHD -Path $fixed).VhdType) 'Fixed'
    Assert-Equal 'and is identical' (Get-VhdContentHash $fixed) $hashInc
    $odd = Join-Path $out 'odd.vhdx'
    Assert-Refused 'a block size that is no power of two' (Invoke-Tool restore @store --name merged --vhdx $odd --block-size 3000000) 'cannot have blocks'
    Assert-Refused 'a block size for a fixed disk' (Invoke-Tool restore @store --name merged --vhdx $odd --block-size 1048576 --fixed) 'give one'
    Assert-That 'and nothing is created for either' (-not (Test-Path -LiteralPath $odd))
    Assert-Refused 'a block size for a backup' (Invoke-Tool backup @store --name nope --vhdx $blocks --block-size 1048576) "need 'restore'"
    Remove-Item -LiteralPath $blocks, $fixed

    # --- a restore onto a disk that holds a file system ------------------------
    # An incremental without changes has to leave the disk as it is. When the host mounts
    # the NTFS volume before the restore has the disk to itself, the mount writes to it.
    # That is a race, so each disk gets several runs.
    $ntfs = Join-Path $out 'ntfs.vhdx'
    New-VHD -Path $ntfs -Dynamic -SizeBytes 200MB | Out-Null
    Mount-VHD -Path $ntfs -NoDriveLetter -Passthru | Get-Disk | Initialize-Disk -PartitionStyle GPT -PassThru |
        New-Partition -UseMaximumSize | Format-Volume -FileSystem NTFS -Confirm:$false | Out-Null
    Dismount-VHD -Path $ntfs
    Assert-Ok 'full backup of a disk with NTFS' (Invoke-Tool backup @store --name ntfs --vhdx $ntfs)
    Assert-Ok 'an incremental without changes' (Invoke-Tool empty @store --name unchanged --parent ntfs)
    $hashNtfs = Get-VhdContentHash $ntfs
    $base = Join-Path $out 'ntfs-base.vhdx'
    Assert-Ok 'restore the full backup' (Invoke-Tool restore @store --name ntfs --vhdx $base)
    $over = Join-Path $out 'ntfs-over.vhdx'
    New-VHD -Path $over -Differencing -ParentPath $base | Out-Null
    foreach ($target in $over, $base) {
        $kind = if ($target -eq $over) { 'a differencing disk' } else { 'a plain disk' }
        $runs = @(1..5 | % { Invoke-Tool restore @store --name unchanged --vhdx $target --force })
        Assert-That "restore the incremental onto $kind, 5 times" (-not ($runs | ? { $_.Exit -ne 0 })) ($runs.Text -join "`n")
        Assert-Equal "and $kind is unchanged" (Get-VhdContentHash $target) $hashNtfs
        if ($target -eq $over) { Remove-Item -LiteralPath $over }
    }
    Remove-Item -LiteralPath $ntfs, $base

    # --- a full backup reads only what is allocated, in a disk or its parents ---
    $child = Join-Path $out 'child.vhdx'
    New-VHD -Path $child -Differencing -ParentPath $merged | Out-Null
    $r = Invoke-Tool backup --json @store --name child --vhdx $child
    Assert-Ok 'full backup of a differencing disk' $r
    $told = [regex]::Match($r.Text, 'has (\d+) of (\d+) bytes allocated')
    Assert-That 'it counts the blocks of the parent and leaves out the rest' `
        ($told.Success -and [int64]$told.Groups[1].Value -gt 0 -and [int64]$told.Groups[1].Value -lt [int64]$told.Groups[2].Value) $r.Text
    $back = Join-Path $out 'child-back.vhdx'
    Assert-Ok 'restore it' (Invoke-Tool restore @store --name child --vhdx $back)
    Assert-Equal 'restored differencing disk is identical' (Get-VhdContentHash $back) $hashInc
    $empty = Join-Path $out 'empty.vhdx'
    New-VHD -Path $empty -Dynamic -SizeBytes 4TB | Out-Null
    $r = Invoke-Tool backup --json @store --name empty --vhdx $empty
    Assert-Ok 'full backup of a disk never written' $r
    Assert-That 'nothing of it is read' ($r.Text -match 'has 0 of 4398046511104 bytes allocated') $r.Text
    Remove-Item -LiteralPath $child, $back, $empty

    # --- encryption, no compression, and a non-ASCII path ----------------------
    # Keys go on standard input (--stdin-keys), as a backup server would
    # pass them. This one ends in a Euro sign, spelled as a code point to keep
    # this file ASCII: it has to reach the tool as the same UTF-8 down the pipe
    # as on the command line, or a backup made one way could not be read back
    # the other.
    $keyText = 's3cret' + [char]0x20AC
    $key = @{ key = $keyText }
    $wrong = @{ key = 'wrong' }
    Assert-Ok 'encrypted, uncompressed backup of a VHD, key on stdin' (Invoke-ToolSecret $key backup @store --name enc --vhdx $vhd -c 0)
    Assert-Ok 'verify with the right key on stdin' (Invoke-ToolSecret $key verify @store --name enc)
    Assert-Ok 'verify with the same key on the command line' (Invoke-Tool verify @store --name enc -k $keyText)
    Assert-Ok 'verify without a key' (Invoke-Tool verify @store --name enc)
    Assert-Refused 'verify with a wrong key' (Invoke-ToolSecret $wrong verify @store --name enc) 'does not decrypt'
    Assert-Refused 'a key both on the command line and on stdin' (Invoke-ToolSecret $key verify @store --name enc -k $keyText) 'both on the command line'
    Assert-Refused 'an unknown secret on stdin' (Invoke-ToolSecret @{ password = 'x' } verify @store --name enc) 'unknown secret'
    # "Proverka diska\disk.vhdx" in Cyrillic, spelled in code points to keep this file ASCII.
    $uniDir = Join-Path $out (-join ([char[]](0x41F, 0x440, 0x43E, 0x432, 0x435, 0x440, 0x43A, 0x430, 0x20, 0x434, 0x438, 0x441, 0x43A, 0x430)))
    $uni = Join-Path $uniDir ((-join ([char[]](0x434, 0x438, 0x441, 0x43A))) + '.vhdx')
    New-Item -ItemType Directory -Force $uniDir | Out-Null
    Assert-Ok 'restore encrypted to a non-ASCII path' (Invoke-ToolSecret $key restore @store --name enc --vhdx $uni)
    Assert-Equal 'restored encrypted is identical' (Get-VhdContentHash $uni) $hashInc
    $wk = Join-Path $out 'wrongkey.vhdx'
    Assert-Refused 'restore with a wrong key' (Invoke-ToolSecret $wrong restore --json @store --name enc --vhdx $wk) 'does not decrypt'
    Assert-Refused 'restore without the key' (Invoke-Tool restore @store --name enc --vhdx $wk) 'is encrypted'
    Assert-That 'a refused key creates no virtual disk' (-not (Test-Path -LiteralPath $wk))
    Assert-Refused 'copy with a wrong source key' (Invoke-ToolSecret @{ 'source-key' = 'wrong' } copy @store --source-names enc --name cp) 'does not decrypt'
    Assert-Ok 'copy with the right source key' (Invoke-ToolSecret @{ 'source-key' = $keyText } copy @store --source-names enc --name cp)
    Remove-Item -Recurse -LiteralPath $uniDir, $vhd

    # --- refusals ----------------------------------------------------------------
    if ($running) {
        $live = @(Get-VMHardDiskDrive -VMName $VmName)[$DiskIndex].Path
        Assert-Refused "backup of a running VM's current disk" (Invoke-Tool backup @store --name live --vhdx $live) 'running virtual machine|in use'
        Assert-Refused "restore onto a running VM's current disk" (Invoke-Tool restore @store --name merged --vhdx $live --force)
    } else {
        "SKIP  the in-use refusals: '$VmName' is not running"
    }
    Assert-Refused 'incremental of a disk without change tracking' (Invoke-Tool backup @store --name norct --vhdx $merged `
            --type incremental --change-id 'rctX:00000000:0000:0000:0000:000000000000:00000001')
    $small = Join-Path $out 'small.vhdx'
    New-VHD -Path $small -SizeBytes 16MB -Dynamic | Out-Null
    Assert-Refused 'restore to an existing disk of another size' (Invoke-Tool restore @store --name merged --vhdx $small)
    $img = Join-Path $out 'x.img'
    Assert-Refused 'restore --vhdx to a name that is no virtual disk' (Invoke-Tool restore @store --name merged --vhdx $img)
    Assert-That 'and nothing is created for it' (-not (Test-Path -LiteralPath $img))
    Assert-Refused 'backup of a missing disk' (Invoke-Tool backup @store --name nope --vhdx (Join-Path $out 'nope.vhdx'))

    Assert-Equal 'no disk is left attached' @(Get-Disk).Count $disksBefore

    # What Test-OtherNode.ps1 checks from another cluster node.
    @{ hash = $hashInc; merged = $merged } | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $WorkDir 'expected.json')
}
finally {
    # A recovery checkpoint left by a failure half way would keep the VM
    # writing to an AVHDX for good; converting merges it back.
    if ($snap) { ConvertTo-ReferencePoint $snap }
    if (-not $KeepReferencePoints) {
        Get-ReferencePoints $VmName | ? { $before -notcontains $_.InstanceID } | % { Remove-ReferencePoint $_ }
    }
    if (-not $Keep) { Remove-Item -Recurse -Force -LiteralPath $WorkDir }
}

Complete-Tests
