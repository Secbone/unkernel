# Kernel config

## Rules

- `arch/wasm/configs/kw_defconfig` is a hand-written list of explicit
  choices, and the last patch of the UP series. Never replace it with
  `savedefconfig` output. `kw_smp.config` adds the SMP options (smp.md).
- build.sh reruns `make kw_defconfig` (plus `kw_smp.config` for SMP)
  whenever a fragment is newer than `$KOUT/.config`, which overwrites any
  menuconfig change, and then checks that every option the fragments set is
  in `.config` as written, failing with the list otherwise. Kconfig drops
  options whose dependencies are not met without saying so, so check
  `$KOUT/.config` after a change.
- kwtest's `config:` check covers the options below.

## What is on, and why

- systemd: CGROUPS, NAMESPACES (UTS, IPC, PID, NET), KCMP, FANOTIFY,
  AUTOFS_FS, EXT4_FS_SECURITY (about 180 KiB).
- Cheap options tools probe for: CGROUP_PIDS, USER_NS (`unshare -r`,
  bubblewrap), CHECKPOINT_RESTORE (`/proc/PID/task/TID/children`), PSI
  (`/proc/pressure`), TASKSTATS with I/O accounting (`/proc/PID/io`),
  USERFAULTFD, IP_MULTICAST, the socket DIAGs (`ss` for unix, packet,
  netlink), BLK_DEV_LOOP with MIN_COUNT=0 (loops on demand through
  `/dev/loop-control`), TUN, MAGIC_SYSRQ with its passive handler
  (devices.md, kwinput). Together about 200 KB lowered (70 KB gzip) and
  25 KiB of RAM (2026-11-14).
- FUSE_FS for sshfs, rclone and AppImage (+129 KB raw, +48 KB gzip, 20 KiB
  RAM, 2026-11-14).
- VPNs and containers: policy routing (IP_ADVANCED_ROUTER with
  IP_MULTIPLE_TABLES: `ip rule`; tailscaled uses its table 52 and falls back
  to the main table without), VETH and DUMMY (built in, with DUMMY_NUMDUMMIES=0 so
  no `dummy0` link exists at boot: `ip link add NAME type dummy` makes one,
  as the SDK does for `tailscale0`); together +64 KB raw, +24 KB gzip, 20 KiB RAM, no new
  imports (2026-11-17). tailscaled runs on `/dev/net/tun` with
  `tailscale up --netfilter-mode=off` over relayed (DERP)
  connections; direct connections over UDP are untested.
- Docker's IPv4 bridge uses BRIDGE and the IPv4 nf_tables configuration
  with the xtables compatibility layer for Debian's `iptables-nft`
  filter, conntrack and NAT rules (kernel/guest.md). Defaults Docker does
  not use are off: NETFILTER_INGRESS and NETFILTER_EGRESS (hooks for nft's
  netdev family), NF_CT_PROTO_SCTP and BRIDGE_IGMP_SNOOPING.
  NETFILTER_ADVANCED stays on: without it the matches and targets that
  default to m when it is off would be built in.
  NF_CONNTRACK_HASHSIZE=1024 (a patch of ours; 0 sizes from RAM) fixes
  the conntrack and NAT hash tables, which built-in conntrack allocates
  at boot also without rules, at 8 KiB each instead of 1/16384 of RAM
  (512 KiB each above 1 GiB, as on the page's 2 GiB default);
  nf_conntrack_max is 8192. Together they add 472,284 bytes to
  `vmlinux32.wasm` (164,524 bytes with `gzip -n -9`), no imports, one
  Wasm page to the minimum of `env.memory` (170 to 171), and 120-180 KiB
  of RAM after boot at 512 MiB to 2 GiB (2026-11-28, LLVM 22.1.8 and
  Binaryen 133).
- OVERLAY_FS without optional features (data-disk.md; +116 KiB, 43 KiB
  gzip), the devices (devices.md), 9p (devices.md).
- kwvirtio with DRM, DRM_VIRTIO_GPU and DRM_VIRTIO_GPU_KMS (devices.md),
  without fbdev emulation, the panic screen or any other virtio transport
  or driver: +660 KB lowered (7,876,477 to 8,536,718 bytes), +217 KB gzip
  (2,574,915 to 2,791,683), +689 KB wasm64 (2026-11-21). Most of it is
  the DRM core and the KMS helpers (drm_edid alone about 100 KB of
  objects). What DRM brings for hardware displays is off, each through an
  option a generic patch adds (81 KB lowered, 30 KB gzip together): I2C
  (DRM_DDC), the HDMI infoframe library (DRM_HDMI_INFOFRAMES),
  DRM_PANEL_BRIDGE and NET_DEVMEM. What is left needs changes in DRM core
  (SYNC_FILE, 3.7 KB) or is always built (drm_bridge.o); the kernel links
  without garbage collection, so unused helpers of a compiled object
  stay. No new imports but the transport's nine.
- EROFS_FS for a distro's read-only root image on kwblk: zstd, xattrs
  with POSIX ACLs and `security.*`, file-backed mounts; MISC_FILESYSTEMS
  is on for it, nothing else in that menu. +189 KB raw, +70 KB gzip (zstd
  alone +102 KB, +35 KB), no RAM, no new imports (2026-11-19). lz4, which
  EROFS_FS_ZIP always brings, does not work: erofs maps scattered pages
  with `vm_map_ram`/`vmap`, which VMALLOC_FLAT cannot, so lz4 files read
  as ENOMEM and an lz4 image with big pclusters (`mkfs.erofs -C`) does
  not mount. microLZMA (EROFS_FS_ZIP_LZMA, which brings XZ_DEC) is on:
  `mkfs.erofs -zlzma` images mount and read, with 4 KiB and 64 KiB
  clusters.
- SQUASHFS for AppImage, snap and live images: xattrs and every
  compressor the kernel has (zlib, lz4, lzo, xz, zstd; xz and zstd reuse
  the decompressors erofs brings). Images from `mksquashfs -comp` with
  each mount and read. With erofs's microLZMA: +61,468 bytes lowered
  (9,929,148 to 9,990,616), +23,440 gzip -n -9 (3,294,505 to 3,317,945),
  no new imports, the same RAM available at boot at 2 GiB (2026-11-29,
  LLVM 22.1.8 and Binaryen 133). BTRFS_FS would add 1.73 MB lowered (621
  KB gzip; btrfs about 1 MB of code, the zstd compressor it selects 410
  KB) and 28 ms of boot (the raid6 benchmark 24 ms, the xor speed check
  4.5 ms); it is off.
- Images of other systems' disks: MSDOS_FS and VFAT_FS (UTF-8 names by
  default), EXFAT_FS, ISO9660_FS with JOLIET and ZISOFS, the NLS tables
  CODEPAGE_437 and ISO8859_1 (FAT's defaults) and UTF8, which is
  NLS_DEFAULT (Joliet's names). An MBR image with FAT32 and ext4
  partitions, a GPT image with an EFI system partition, exFAT written in
  the guest (fsck clean on the host) and a Rock Ridge, Joliet and zisofs
  ISO mount and read. +199,988 bytes lowered (9,990,616 to 10,190,604),
  +77,671 gzip -n -9 (3,317,945 to 3,395,616), no new imports, 36 KiB
  less RAM available at boot at 2 GiB (2026-11-29). Measured on the same
  base and off: UDF_FS +94 KB lowered (+37 KB gzip), HFSPLUS_FS +118 KB
  (+47 KB), NTFS3_FS +229 KB (+96 KB; ntfs-3g runs on FUSE).
- kwcam (devices.md): MEDIA_SUPPORT, MEDIA_SUPPORT_FILTER with every
  media category off and MEDIA_SUBDRV_AUTOSELECT off, VIDEO_KWCAM (which
  selects VIDEO_DEV and VIDEOBUF2_DMA_CONTIG): the V4L2 core, videobuf2 and
  the driver, no media controller, I2C or other media driver. +241,030
  bytes lowered (8,771,999 to 9,013,029), +83,017 gzip -n -9 (2,903,918 to
  2,986,935), +259,726 wasm64, one Wasm page to the minimum of
  `env.memory` (171 to 172), 64 KiB less RAM available at boot at 512 MiB
  and 2 GiB, three new imports (`wasm_driver_camera_*`) (2026-11-29, LLVM
  22.1.8 and Binaryen 133). With the categories on (CAMERA, PLATFORM) the
  media controller comes along, and the filter's ancillary autoselection
  brings I2C and I2C_MUX (+43 KB lowered). Its H.264 and controls need
  no option (the V4L2 control core is VIDEO_DEV's): +2,364 bytes lowered
  (9,015,334 to 9,017,698), +1,059 gzip -n -9, no new import
  (2026-11-29).
- kwbt (devices.md): BT with its defaults BT_BREDR, BT_LE and
  BT_LE_L2CAP_ECRED, and BT_KWBT; BT selects CRYPTO with ECDH (KPP, ECC)
  and the AES library for SMP, which turn the crypto API on (it was off).
  +588,695 bytes lowered (9,058,407 to 9,647,102), +193,396 gzip -n -9
  (3,003,492 to 3,196,888), 40 KiB less RAM available at boot at 512 MiB,
  eight new imports (`wasm_driver_bt_*`) (2026-11-29, clang 22.1.8).
  BT_BREDR off would save 14,008 bytes lowered (3,678 gzip). RFCOMM, BNEP,
  HIDP, UHID, RFKILL and the AF_ALG user APIs are off (devices.md, kwbt).
- kwusb (devices.md): USB_SUPPORT, USB (usbcore with usbfs, the hub
  driver; it selects NLS for string descriptors and GENERIC_ALLOCATOR),
  USB_KWUSB_HCD, USB_SERIAL with FTDI_SIO, CP210X, CH341 and PL2303; the
  menus USB_NET_DRIVERS and SND_USB off. +281,826 bytes lowered (9,058,407
  to 9,340,233), +95,733 gzip -n -9 (3,003,492 to 3,099,225), +307,521
  wasm64, two Wasm pages to the minimum of `env.memory` (172 to 174), 92
  KiB less RAM available at boot at 2 GiB, seven new imports
  (`wasm_driver_usb_*`) (2026-11-29, LLVM 22.1.8 and Binaryen 133). Of the
  objects, usbcore is about 257 KB, the four serial drivers with
  usbserial 126 KB, kwusb 15 KB.
- COREDUMP (ELF_CORE follows): the notes come from the ptrace regsets
  (`CORE_DUMP_USE_REGSET`, as arm64), so `gdb prog core` works; +23.5 KB
  lowered (8,553,809 to 8,577,327 bytes), +9.1 KB gzip, +25 KB wasm64,
  4 KiB of RAM, no new imports (2026-11-23).
- A Kubernetes node, in `kw_smp.config` only (k3s does not start without
  the cpuset controller, which needs SMP), so the UP kernel stays as it
  is: the cgroup v2 memory, CPU and cpuset controllers with CPU limits
  (MEMCG, CGROUP_SCHED, CFS_BANDWIDTH, CPUSETS); BPF_CGDEV_ONLY, a bpf(2)
  for runc's device filter and nothing else (a generic patch: cgroup
  device programs on the interpreter, with a verifier of their own, no
  maps or helpers; BPF_SYSCALL with CGROUP_BPF instead costs 938 KB more,
  332 KB gzip, mostly the verifier and BTF); KEYS (the kubelet sets
  `kernel.keys` sysctls); BRIDGE_NETFILTER, IP_NF_IPTABLES with
  IP_NF_TARGET_REJECT, the MARK, comment and statistic xtables
  (kube-proxy: without statistic, a service with two endpoints fails
  every rule it loads), NFT_CT and NFT_MASQ, NF_CONNTRACK_PROCFS; VXLAN
  (flannel's default backend across machines). The SMP `vmlinux32.wasm`
  grows 358,629 bytes (9,789,485 to 10,148,114), +127,612 gzip -n -9, one
  Wasm page to the minimum of `env.memory` (183 to 184), no new imports.
  The bundle's SMP patch grows from 1.58 to 2.14 MB (0.87 to 0.93 MB
  gzip; the bundle 4.90 to 4.97 MB gzip). MEMCG puts `memcg_data` in
  every `struct page` (FLATMEM: the whole memmap at 2 GiB, 56 to 64
  bytes, with no padding to reuse), 4.2 MiB less RAM at 2 GiB; SPARSEMEM
  would not help with one memory range. Boot to a first command on 2
  CPUs as on main (505 against 510 ms, median of 7, Alpine; the machine
  was busy). Checked on 2 CPUs: the controllers
  `cpuset cpu memory pids`, a runc container on cgroup v2 (`/dev/null`
  works, a block device node it makes is EPERM), the device program's
  load, attach, query, deny and detach, the conntrack table, a VXLAN link
  (2026-11-30, LLVM 22.1.8 and Binaryen 133). Runtime cost (memcg
  charging) is not measured.
- percpu-km's SMP chunks (smp.md), in the SMP kernel only, so the UP
  kernel stays as it is: MEMORY_ISOLATION, which the km-on-SMP patch
  selects for `NEED_PER_CPU_KM` with SMP, VMALLOC_FLAT and COMPACTION,
  CONTIG_ALLOC, which follows (`alloc_contig_pages()`), and
  `PAGE_BLOCK_MAX_ORDER=6` in `kw_smp.config`: pageblocks of 256 KiB
  instead of 4 MiB. `kw_smp.config` also lists `CONTIG_ALLOC=y`: without
  it the new code builds to empty stubs, so the build stops there if the
  select ever stops turning it on. Range isolation refuses a range when
  an unmovable page lies anywhere in its pageblocks
  (mm/page_isolation.c), and an unmovable allocation that falls back to
  a movable pageblock claims the whole block only when half of it is free
  or alike (mm/page_alloc.c). So with the page cache filling RAM and
  4 MiB blocks, slab and page-table pages land in every block and no
  chunk can be isolated; 256 KiB blocks keep them grouped. With the
  km-on-SMP code they serve, the SMP `vmlinux32.wasm` grows 12,398 bytes
  (10,239,193 to 10,251,591; the pageblock line alone 1,345) and the
  bundle 15,485 bytes (13,074,639 to 13,090,124), +7,447 gzip -9
  (4,981,476 to 4,988,923). MemTotal after boot is 4 to 8 kB lower at
  2 GiB (2026-12-04, LLVM 22.1.8 and Binaryen 133). A chunk taken this
  way costs a scan for a range, a drain of every CPU's page lists and the
  migration of the range's pages, outside `pcpu_alloc_mutex`. In a debug
  build of this code (2026-12-04, smp.md's load at 4 to 16 CPUs, 5 runs)
  the spare chunk was ready 0.8 to 1.8 ms on average after an allocation
  took the last free one, and 54 ms at most; a scan that found no range
  in the whole zone took under 1 ms. What 256 KiB blocks change for other
  large allocations is not measured (THP is off).
- `FRAME_WARN=3072`: clang's wasm backend gives each variadic call its own
  16-byte stack slot (`snmp_seq_show` 2304 bytes, all others under 1024).
  The kernel builds without warnings; keep it that way.

## What is off

- IPV6, modules, swap, kallsyms and BPF_SYSCALL are off (the SMP kernel
  has BPF_CGDEV_ONLY, above; the android variant has IPV6 and BPF_SYSCALL,
  below); KEYS is off in the UP kernel. SECCOMP and SECCOMP_FILTER are on (filters run on the BPF
  interpreter; syscalls a filter always allows skip it).
- IKCONFIG/IKCONFIG_PROC (the android variant has them, below): the
  compressed config, about 13 KB in each kernel that does not compress
  again. `kernel/configs.o` builds for wasm since patch `kernel/configs:
  let IKCONFIG build on wasm`.

Measured 2026-11-14, one per build (base `vmlinux32.wasm` 6.83 MB raw,
2.21 MB gzip -9; RAM from the boot "Memory:" line); remeasure if the tree
has moved a lot:

| Option(s) | raw | gzip | RAM | enables / checked |
| --- | ---: | ---: | ---: | --- |
| KEYS | +64 KB | +24 KB | 4 KiB | keyctl (systemd's other ENOSYS), cryptsetup |
| SWAP + ZRAM (lzo-rle) | +96 KB | +36 KB | 4 KiB | swap for 256 MiB phones; 64 MiB zram swapon worked |
| TLS + CRYPTO_CHACHA20POLY1305 | +181 KB | +66 KB | 40 KiB | kTLS works, but curl, Node, Go, rustls, BoringSSL and busybox wget never use it |
| IO_URING | +192 KB | +71 KB | 16 KiB | liburing, PostgreSQL |
| IPV6 | +467 KB | +170 KB | 52 KiB | `::1` ping worked; out of scope for now |
| BPF_SYSCALL + CGROUP_BPF | +903 KB | +313 KB | 112 KiB | `docker run` (runc/crun device cgroup) worked with it |

## The android variant

`arch/wasm/configs/android.config` is merged over the kernel's fragments
when build.sh runs with `KW_EXTRA_CONFIG=android.config` (give it its own
`KW_BUILD`; kernel.md), and `check_config` covers its lines too. It is
for LineageOS 24 (Android 17): binder and binderfs, SELinux (permissive)
with its LSM and audit lines, the whole bpf(2) with cgroup programs for
netd's BPF objects, IPv6 with multiple tables, XFRM_USER, and NETFILTER
with nflog. The `KW_ANDROID_*` options below, each from a patch of its
own, are off in every other build.

It is built beside the default build, from the same kernel tree and
base, once the main build has made the toolchain (`./setup.sh`, or
`kernel/build.sh all`):

```sh
for s in kernel smp datadisk base; do KW_BUILD=vendor/build-android KW_EXTRA_CONFIG=android.config kernel/build.sh $s; done
```

A checkout that built an older series keeps its kernel tree's
`kw-arm64-user` branch, which build.sh never applies again, and that
tree has no `android.config`: build.sh then stops and says so. Rename
the branch first (`git -C vendor/src/linux-wasm-kernel branch -m
kw-arm64-user old`, and the next build applies the series again) or give
`KSRC` a new tree.

Its bundle, `vendor/build-android/bundle/unkernel.wasm` (the UP kernel,
the patch to the SMP kernel, the base initramfs and the data disk
template; not copied to `web/kernel/`), is what the android page
(web.md, The android page) and the android row of `pnpm test:distro`
take by default; it boots the android image (guest/README.md, The
android image). Its build id hashes
`KW_EXTRA_CONFIG` too (kernel.md, Build stamps), so a snapshot of the
variant never restores on the default build of the same tree, nor the
reverse.

With the whole bpf(2) (BPF_SYSCALL), the variant turns kw_smp.config's
BPF_CGDEV_ONLY off (`# CONFIG_BPF_CGDEV_ONLY is not set`), as that one
needs BPF_SYSCALL off: otherwise `check_config` fails the SMP build. It
turns kw_smp.config's other Kubernetes options off too (MEMCG, CPUSETS,
CGROUP_SCHED, CFS_BANDWIDTH, KEYS, BRIDGE_NETFILTER, VXLAN, NFT_CT,
NFT_MASQ, NETFILTER_XT_MATCH_COMMENT, NETFILTER_XT_MATCH_STATISTIC,
NF_CONNTRACK_PROCFS), so that the number of CPUs does not change the
kernel's options: its SMP kernel has those of its UP kernel (cgroup
controllers: pids alone), besides what SMP itself brings. With the
controllers, on 4 CPUs, Android gained nothing (2026-12-02):
libprocessgroup gave every cpu group the same shares, system_server's
moves of app threads into them failed (164 in a Node boot; none without
them), lmkd watches PSI rather than memcg, and MEMCG costs 8 bytes of
struct page per page (4 MiB at 2 GiB).

And it turns kw_defconfig's Bluetooth off (BT, BT_KWBT): Android has no
Bluetooth controller here, and with the Bluetooth core its Bluetooth HAL
opens an HCI socket and waits for an hci device for ever, so binder calls
to it, and `service list`, hang. Without the core the HAL and the
Bluetooth app aborted at their start and were restarted in a loop, and
`service list` answered. The LineageOS image also declares the Bluetooth
features unavailable (`<unavailable-feature>` for
android.hardware.bluetooth and bluetooth_le in `/vendor/etc/permissions`),
so system_server starts no Bluetooth service and the Bluetooth app never
starts: the HAL stays registered and idle, nothing crashes, and `service
list` answers (2026-12-02).

It has what Android's network stack needs: the legacy iptables and
ip6tables netd sets its firewall, accounting, idle timer and tethering
chains up with (xtables, conntrack and NAT; the filter, mangle and raw
tables, nat for IPv4 only; the targets and matches netd uses; netd exits
when that fails, which restarts zygote) and NET_KEY (the AF_KEY socket
system_server's synchronizeKernelRCU opens; it dies without the family).
netd's quota2 match has no source in Linux 7.3, so its quota rules fail
(the global data alert at boot, data limits when set); netd logs that
and keeps running. kw_defconfig has netfilter's core (Docker's bridge,
above), so these lines cost less than they would on their own.

And the DMA-BUF system heap (DMABUF_HEAPS and DMABUF_HEAPS_SYSTEM):
`/dev/dma_heap/system`. codec2 allocates its buffers there (the vendor
sets `debug.c2.use_dmabufheaps`; without the heap codec2 falls back to
ION, which this kernel does not have either, and media.swcodec
dereferenced the missing allocator at every start), and minigbm takes
each graphics buffer's reserved region from it (a memfd before). User
mappings go through `remap_pfn_range()`; a kernel `vmap()` of a heap
buffer works only for physically contiguous pages under VMALLOC_FLAT,
and no importer here asks for one. On the LineageOS image media.swcodec
stays up (it died 40 times in a Node run before) and the gallery plays a
screenrecord video through `c2.android.avc.decoder`, its YV12 frames in
their colours on the page since the renderer keeps YV12 as three planes
(gl.md, Patches, 24).

And /proc/config.gz (IKCONFIG and IKCONFIG_PROC): Android reads it
(after an app process dies, system_server calls libandroid_runtime's
isVmapStack, which aborts without the file; the VINTF check). On wasm
`kernel/configs.c` puts the config data in a data section of its own, as
the wasm assembler has no `.pushsection` (patch `kernel/configs: let
IKCONFIG build on wasm`).

`KW_ANDROID_MEMFD_ASHMEM` (patch `mm: let memfd files answer Android's
ashmem ioctls`): memfd files answer Android's ashmem ioctls
(`mm/memfd_ashmem.c`), so libcutils uses memfd for ashmem; mainline has
no `/dev/ashmem` (the variant's own is `KW_ANDROID_ASHMEM`, below), and
without either system_server, surfaceflinger's gralloc and audioserver
fail to create shared memory. Nothing is ever purged: PIN answers not
purged, and a range is always pinned.

`KW_ANDROID_ASHMEM` (patch `mm: an ashmem device on shmem files`):
`/dev/ashmem` as Android's ashmem driver had it, its regions on shmem
files (`mm/ashmem_dev.c`; the ioctl numbers are `mm/ashmem.h`). The
system keeps memfd (`sys.use_memfd`), but apps' own ashmem code,
Chromium's in the WebView cores that apps ship, opens the device and
relies on what the driver promised: a region that `ASHMEM_SET_PROT_MASK`
made read-only cannot be mapped writable at all, shared or private,
which a sealed memfd cannot promise, and such a core stops on its check
for it when it gets memfd. On the LineageOS 24 image the node is
`crw-rw-rw- root root`. Nothing is purged either. `test/android/ashmem-device.c`
checks it (testing.md, Quick checks).

`KW_ANDROID_BPF_RINGBUF_FLAT` (patch `bpf: let ring buffers work under
VMALLOC_FLAT`): a BPF ring buffer maps its data pages twice in a row in
the kernel, which VMALLOC_FLAT cannot, so every ring buffer map failed
with ENOMEM (netd.o's packet trace ring; the memevents and uprobestats
objects). With the option a ring is one contiguous block with a shadow
of its data pages: the part of a record that runs past the end goes into
the shadow and is copied to the start of the data at commit; user space
maps the data pages twice in a row as before. Rings of up to 1 MiB. User
ring buffers map too, but no program can drain one: the drain helper's
callback needs a JIT, and wasm has none.

`KW_ANDROID_EFFICIENT_UNALIGNED` (in the arch patch): arch/wasm selects
HAVE_EFFICIENT_UNALIGNED_ACCESS, as wasm loads and stores are correct at
any alignment (atomics still need natural alignment). Without it the BPF
verifier refuses misaligned packet access, and the tethering offload.o
and clatd.o rawip programs, which read the IP header at offset 2 of a
4-aligned packet, fail with their objects.

`KW_ANDROID_IRQ_WORK_RAISE` (in the arch patch): irq_work raised by a
self-IPI on SMP kernels (smp.md). BPF's memory allocator refills its
per-CPU caches by irq_work; from the tick alone a `BPF_F_NO_PREALLOC`
hash map (netd's) took 4 quick inserts and then failed with ENOMEM until
the next tick, and system_server's first write of netd's uid permission
map failed. A UP kernel has no IPI words, so on one CPU the option does
nothing and irq_work still runs from the tick: Android booted on one CPU
would meet netd's ENOMEM again (from the code; not run). Android runs on
4 CPUs here.

`KW_ANDROID_KMALLOC_NOLOCK` (patch `slab: let kmalloc_nolock() work
without NMIs`): `kmalloc_nolock()` refused every non-debug cache on wasm
(no 128-bit cmpxchg, so SLUB updates slab freelists under `slab_lock()`,
which an NMI could interrupt); wasm has no NMIs and takes `slab_lock()`
with interrupts off, so the option lets it through. BPF's local storage
allocates with it: without it every `sk_storage` element failed with
ENOMEM, netd's cgroup getsockopt program could not answer its test
option, and netd's boot check aborted (`netd1shot-fail` reboot).

`KW_ANDROID_VIRTGPU_ABGR` (patch `drm/virtio: take ABGR8888 and XBGR8888
framebuffers with virgl`): virtio-gpu framebuffers in ABGR8888 and
XBGR8888 with virgl, for blob and 3D resources, which Android's composer
uses, and the primary plane's blend mode "None" (devices.md, virtio-gpu).

Cost, each patch added in turn on the ones before it (first the
variant's own lines against the default build): gzip -9 and raw size of
the bundle `unkernel.wasm` (the UP kernel and the SMP patch), and the
raw size of each kernel's `vmlinux32.wasm`. The rows were measured on
one tree and one base on 2026-12-03, but for the ring buffer and ABGR
rows (2026-12-04, on a later tree of the same work). The whole variant's
row is of the head's two bundles (2026-12-04): unlike the rows above,
their tree has the tagged address ABI, and the drm_crtc backport that
follows. A bundle's delta of a few KB is noise: each build has another
build id in its banner, and the SMP patch is a diff; the tagged address
ABI (about 6.4 KB per kernel, no variant option) moved the whole
variant's delta by 5.7 KB gzip and 10.8 KB raw. With the options off,
the default build's code does not change but for line numbers: its
`.config` gains only `is not set` lines, and the ABGR patch moves the
line numbers in five WARN_ON()s of drm/virtio.

| Patch | gzip | raw | UP kernel | SMP kernel |
| --- | ---: | ---: | ---: | ---: |
| the variant's own lines (`android.config`) | +460,564 B | +1,343,681 B | +1,528,980 B | +1,213,085 B |
| the iptables tables, matches and AF_KEY netd needs | +37,330 B | +109,576 B | +106,115 B | +99,156 B |
| the DMA-BUF system heap | +868 B | +5,698 B | +6,296 B | +6,343 B |
| `kernel/configs: let IKCONFIG build on wasm`, with IKCONFIG and IKCONFIG_PROC | +29,022 B | +26,622 B | +13,210 B | +12,916 B |
| `mm: let memfd files answer Android's ashmem ioctls` (KW_ANDROID_MEMFD_ASHMEM) | +1,747 B | +2,266 B | +1,007 B | +1,000 B |
| `mm: an ashmem device on shmem files` (KW_ANDROID_ASHMEM) | +1,868 B | +3,989 B | +2,770 B | +2,721 B |
| `bpf: let ring buffers work under VMALLOC_FLAT` (KW_ANDROID_BPF_RINGBUF_FLAT) | +367 B | +656 B | +871 B | +851 B |
| KW_ANDROID_EFFICIENT_UNALIGNED (in the arch patch) | -3,597 B | -9,263 B | -8,653 B | -8,653 B |
| KW_ANDROID_IRQ_WORK_RAISE (in the arch patch) | -19 B | -709 B | 0 B | -58 B |
| `slab: let kmalloc_nolock() work without NMIs` (KW_ANDROID_KMALLOC_NOLOCK) | +364 B | +485 B | -28 B | -28 B |
| `drm/virtio: take ABGR8888 and XBGR8888 framebuffers with virgl` (KW_ANDROID_VIRTGPU_ABGR) | -43 B | +585 B | +451 B | +442 B |
| The whole variant against the default build, both of the head (2026-12-04) | +521,236 B | +1,468,634 B | +1,649,116 B | +1,325,794 B |

## Measuring an option

Copy a built `$KOUT`, append the option to its `.config`, run `make
olddefconfig` and `vmlinux` with build.sh's make variables, lower it, and
compare sizes. Also diff the module's imports against the base build: a
new unresolved import (one the arch lacks) traps when it is called.
