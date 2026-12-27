#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Make boot.img and dtbo.img for a OnePlus 7 (GM1901) running Infinity-X.

pack.sh does not know the ramdisk of this ROM. This script needs the kernel
from build.sh, and the stock boot.img and dtbo.img
of the exact ROM build that is on the phone. The ramdisk, the AVB properties and
the other boards in both images are kept as they are. The stock images are only
read, and this script never talks to a phone.

What changes compared with the stock pair:

  boot.img  the kernel, the device tree of this board, and the recovery DTBO
  dtbo.img  the overlay of this board

Flash both or neither: the device tree and the overlay only work together.
"""
import argparse
import gzip
import hashlib
import os
import re
import shutil
import struct
import subprocess
import sys
from dataclasses import replace
from pathlib import Path
from tempfile import TemporaryDirectory

TREE = Path(__file__).resolve().parent.parent
sys.dont_write_bytecode = True
sys.path.insert(0, str(TREE / "scripts"))
import make_guacamole_boot_pair as n  # noqa: E402

TARGET = "guacamoleb"
PRODUCT = "/infinity_guacamoleb/guacamoleb:17/"
PROJECT, PCB = 18857, 14
SIZES = {"boot": 96 << 20, "dtbo": 24 << 20}
# Position of this board in the stock boot.img (DTB) and dtbo.img (overlay).
DTB_COUNT, DTB_INDEX = 20, 4
DTBO_COUNT, DTBO_INDEX = 10, 1
SELECTORS = ("qcom,msm-id", "qcom,board-id", "qcom,msm-name", "qcom,pmic-name",
             "oplus,dtsi_no", "oplus,pcb_range")

# Where the stock boot chain and the vendor firmware expect their memory.
# Label in this tree: (node in the stock tree, start, size). Physical addresses.
RESERVED = "/reserved-memory/"
RAMOOPS = RESERVED + "ramoops@a1600000"
OLD_LOG = RESERVED + "memory@a9800000"
MTP = RESERVED + "mtp_mem@ac300000"
REGIONS = {
    "camera_mem": ("camera_region", 0x8B700000, 0x500000),
    "wlan_mem": ("pil_wlan_fw_region", 0x8BC00000, 0x180000),
    "npu_mem": ("pil_npu_region", 0x8BD80000, 0x80000),
    "adsp_mem": ("pil_adsp_region", 0x8BE00000, 0x1E00000),
    "mpss_mem": ("modem_region", 0x8DC00000, 0xA000000),
    "venus_mem": ("pil_video_region", 0x97C00000, 0x500000),
    "slpi_mem": ("pil_slpi_region", 0x98100000, 0x1400000),
    "ipa_fw_mem": ("pil_ipa_fw_region", 0x99500000, 0x10000),
    "ipa_gsi_mem": ("pil_ipa_gsi_region", 0x99510000, 0x5000),
    "gpu_mem": ("pil_gpu_region", 0x99515000, 0x2000),
    "spss_mem": ("pil_spss_region", 0x99600000, 0x100000),
    "cdsp_mem": ("cdsp_regions", 0x99700000, 0x1400000),
}


def reg(start, size):
    return struct.pack(">QQ", start, size)


def u32(value):
    return struct.pack(">I", value)


PSTORE = {
    "compatible": b"ramoops\0", "reg": reg(0xA1600000, 0x800000),
    "record-size": u32(0x200000), "console-size": u32(0x200000),
    "pmsg-size": u32(0x200000), "ecc-size": u32(16), "max-reason": u32(4),
    "no-map": b"",
}
# The ROM has the same layout, without error correction.
STOCK_PSTORE = {k: v for k, v in PSTORE.items() if k != "no-map"} | {"ecc-size": u32(0)}


def check(ok, message):
    if not ok:
        raise ValueError(message)


def run(*args):
    done = subprocess.run([str(a) for a in args], capture_output=True, text=True,
                          env={**os.environ, "LC_ALL": "C"})
    if done.returncode:
        raise ValueError(f"{Path(args[0]).name} failed: {(done.stderr or done.stdout).strip()}")
    return done.stdout


# --- Memory map ---------------------------------------------------------------

def label_path(nodes, label):
    return nodes["/__symbols__"][label].removesuffix(b"\0").decode("ascii")


def add_reservations(nodes):
    """Reserve what the ROM keeps and this tree does not: MTP and the whole old log."""
    check(nodes.get(OLD_LOG, {}).get("reg") == reg(0xA9800000, 0x10000)
          and nodes.get(RAMOOPS) == PSTORE and MTP not in nodes,
          "unexpected memory reservations in the device tree")
    result = {}
    for path, props in nodes.items():
        result[path] = {**props, "reg": reg(0xA9800000, 0x400000)} if path == OLD_LOG else props
        if path == RAMOOPS:
            result[MTP] = {"reg": reg(0xAC300000, 0xB00000), "no-map": b""}
    return result


def reservations(nodes):
    parent = nodes[RESERVED[:-1]]
    check(all(parent[k] == u32(2) for k in ("#address-cells", "#size-cells"))
          and not parent["ranges"], "unexpected format of reserved-memory")
    for path, props in nodes.items():
        if not path.startswith(RESERVED) or "reg" not in props:
            continue
        if props.get("status", b"okay\0") not in (b"ok\0", b"okay\0"):
            continue
        check(props["reg"] and len(props["reg"]) % 16 == 0, f"invalid reg in {path}")
        for start, size in struct.iter_unpack(">QQ", props["reg"]):
            check(size and start + size <= 1 << 64, f"invalid range in {path}")
            yield start, start + size, path


def check_reservations(nodes, stock):
    """Every byte the stock tree reserves must be reserved, at the same place."""
    spans = sorted(reservations(nodes))
    for (_, end, left), (start, _, right) in zip(spans, spans[1:]):
        check(end <= start, f"{left} overlaps {right}")
    active = {path for _, _, path in spans}
    for label, (name, start, size) in REGIONS.items():
        path = label_path(nodes, label)
        check(path in active and nodes[path]["reg"] == reg(start, size) and "no-map" in nodes[path],
              f"wrong reservation for {label}")
        check(stock.get(RESERVED + name, {}).get("reg") == reg(start, size),
              f"the stock device tree does not have {name} at {start:#x}: other ROM, or not a stock image")
    ramoops = [p for p, v in nodes.items() if b"ramoops" in v.get("compatible", b"").split(b"\0")]
    check(ramoops == [RAMOOPS] and nodes[RAMOOPS] == PSTORE, "wrong or duplicate ramoops")
    check({k: v for k, v in stock.get(RAMOOPS, {}).items() if k != "phandle"} == STOCK_PSTORE,
          "the stock ramoops layout is different")
    check(MTP in active, "the MTP reservation is missing")
    for start, end, path in reservations(stock):
        for low, high, _ in spans:
            if low <= start < high:
                start = high
        check(start >= end, f"{path} is not fully reserved: {start:#x} is free")
    return len(spans)


# --- Stock images -------------------------------------------------------------

def avb_props(avbtool, path):
    info = run(avbtool, "info_image", "--image", path)
    check(re.search(r"^Algorithm:\s+NONE$", info, re.M) and re.search(r"^Flags:\s+0$", info, re.M),
          f"unexpected AVB footer in {path.name}")
    return re.findall(r"^\s+Prop: ([\w.]+) -> '([^']*)'$", info, re.M)


def read_stock(paths, tmp, avbtool):
    """Check that both files are untouched and belong together."""
    folder = tmp / "stock"
    folder.mkdir()
    raw, props = {}, {}
    for part, path in paths.items():
        check(path.stat().st_size == SIZES[part],
              f"{path} must be the whole {part} partition, {SIZES[part]} bytes")
        # avbtool looks for the partition by file name.
        copy = folder / f"{part}.img"
        shutil.copyfile(path, copy)
        try:
            run(avbtool, "verify_image", "--image", copy)
        except ValueError as err:
            raise ValueError(f"{path} is damaged or not a stock image\n{err}") from None
        props[part] = avb_props(avbtool, copy)
        fingerprint = dict(props[part]).get(f"com.android.build.{part}.fingerprint", "")
        check(PRODUCT in fingerprint, f"{path} is not from Infinity-X for Android 17: {fingerprint!r}")
        raw[part] = copy.read_bytes()
    check(dict(props["boot"])["com.android.build.boot.fingerprint"]
          == dict(props["dtbo"])["com.android.build.dtbo.fingerprint"],
          "boot.img and dtbo.img come from different builds")

    boot = n.parse_boot_v2(raw["boot"])
    header, records = n.parse_dtbo_table(raw["dtbo"])
    # The boot.img in the OTA package has no recovery DTBO, the one offered apart has it.
    check(not boot.second and boot.recovery_dtbo in (b"", raw["dtbo"][:n.align_up(header[1], header[6])]),
          "the recovery DTBO in boot.img does not match dtbo.img: they are not a stock pair")
    check(b"androidboot.force_normal_boot=" not in boot.header, "unexpected kernel command line")
    entries, _ = n.parse_cpio_newc(n.decompress_ramdisk(boot.ramdisk, n.detect_ramdisk_format(boot.ramdisk)))
    files = {e.normalized_path: e.data for e in entries}
    for name in ("system/bin/init", "system/bin/recovery"):
        check(files.get(name, b"").startswith(b"\x7fELF"), f"the ramdisk has no {name}")
    # The device tree has no fstab, so init must find this one.
    fstab = files.get("first_stage_ramdisk/system/etc/fstab.qcom", b"")
    for word in (b"first_stage_mount", b"inlinecrypt", b"/metadata/vold/metadata_encryption"):
        check(word in fstab, f"{word.decode()} is missing from the first stage fstab")
    return boot, header, records, props, fingerprint


def split_dtbs(blob):
    offset = 0
    while offset < len(blob):
        check(len(blob) - offset >= 40, "truncated device tree")
        magic, size = struct.unpack_from(">2I", blob, offset)
        check(magic == n.FDT_MAGIC and 40 <= size <= len(blob) - offset, "truncated device tree")
        yield blob[offset:offset + size]
        offset += size


def cells(props, key):
    return n.decode_u32_cells(props.get(key))


def is_board(props):
    pcb = cells(props, "oplus,pcb_range")
    return (cells(props, "oplus,dtsi_no") == [PROJECT] and cells(props, "qcom,board-id") == [8, 0]
            and len(pcb) == 2 and pcb[0] <= PCB < pcb[1])


def check_selection(bases, records):
    """The bootloader must be left with one choice for this board, the known one."""
    roots = [n.parse_fdt(b)[0] for b in bases]
    dtbs = [i for i, r in enumerate(roots) if is_board(r) and cells(r, "qcom,msm-id") == [339, 0x20000]]
    overlays = [r.index for r in records if is_board(r.root_props)]
    check((len(bases), dtbs) == (DTB_COUNT, [DTB_INDEX])
          and (len(records), overlays) == (DTBO_COUNT, [DTBO_INDEX]),
          f"unexpected board table: DTB {dtbs} of {len(bases)}, DTBO {overlays} of {len(records)}")
    return roots[DTB_INDEX]


# --- Kernel -------------------------------------------------------------------

def check_kernel(image):
    check(image[56:60] == b"ARM\x64", "the kernel must be an uncompressed arm64 Image")
    footprint = struct.unpack_from("<Q", image, 16)[0]
    check(0 < footprint < n.MAX_ARM64_IMAGE_SIZE and len(image) < n.MAX_ARM64_IMAGE_SIZE,
          "the kernel is too big for the bootloader")
    start = image.find(b"IKCFG_ST\x1f\x8b\x08")
    end = image.find(b"IKCFG_ED", start)
    check(0 <= start < end, "the kernel does not carry its configuration")
    config = gzip.decompress(image[start + 8:end]).decode().splitlines()
    for option in ("BLK_DEV_INITRD", "RD_LZ4", "SCSI_UFS_QCOM", "SCSI_UFS_CRYPTO", "QCOM_INLINE_CRYPTO_ENGINE",
                   "FS_ENCRYPTION_INLINE_CRYPT", "DM_DEFAULT_KEY", "DM_VERITY", "EROFS_FS", "EXT4_FS", "F2FS_FS",
                   "ANDROID_BINDERFS", "SECURITY_SELINUX", "USB_DWC3_QCOM", "PSTORE_RAM"):
        check(f"CONFIG_{option}=y" in config, f"the kernel was built without CONFIG_{option}")
    release = re.search(rb"Linux version (\d\S+)", image)
    return footprint, release[1].decode() if release else "unknown", "CONFIG_KSU=y" in config


# --- Device trees -------------------------------------------------------------

def serialize(nodes):
    children = {path: [] for path in nodes}
    for path in nodes:
        if path != "/":
            children[path.rsplit("/", 1)[0] or "/"].append(path)

    def build(path):
        return n.FdtNode(path.rsplit("/", 1)[-1], tuple(nodes[path].items()),
                         tuple(build(child) for child in children[path]))
    return n.build_fdt(build("/"))


def make_base(native, stock_root, tmp):
    """The device tree of this kernel, with the memory map and selectors of the ROM."""
    n.verify_native_guacamole_dtb(native, TARGET)
    check(struct.unpack_from(">4I", native, 16) == (40, 17, 16, 0) and not any(native[40:56]),
          "the device tree has header reservations or another boot CPU")
    nodes = add_reservations(n.parse_fdt_nodes(native))
    # The ramdisk already has an fstab, and init must not see two.
    check(not any(p.startswith("/firmware/android/fstab") for p in nodes), "the device tree has an fstab")
    path = tmp / "base.dtb"
    path.write_bytes(serialize(nodes))
    for key in SELECTORS:
        run("fdtput", "-t", "bx", path, "/", key, *(f"{byte:x}" for byte in stock_root[key]))
        nodes["/"][key] = stock_root[key]
    base = path.read_bytes()
    check(n.parse_fdt_nodes(base) == nodes, "fdtput changed something else in the device tree")
    return base


def make_overlay(base, record):
    """An overlay that only gives the bootloader what it looks for and patches."""
    native, props = n.parse_fdt(base)[0], record.root_props
    items = [(k, native[k]) for k in ("model", "compatible")]
    items += [(k, props[k]) for k in ("qcom,board-id", "oplus,dtsi_no", "oplus,pcb_range")]
    nodes, fixups = [], []
    for name, targets in n.partial_goods_targets(base).items():
        nodes.append(n.FdtNode(name, (("status", b"okay\0"), (n.PART_TARGETS, b"\xff" * 4 * len(targets)))))
        fixups += [(label, f"/fragment@0/__overlay__/soc/{name}:{n.PART_TARGETS}:{4 * i}".encode() + b"\0")
                   for i, label in enumerate(targets)]
    overlay = n.FdtNode("__overlay__", tuple(items), (n.FdtNode("soc", (), tuple(nodes)),))
    fragment = n.FdtNode("fragment@0", (("target-path", b"/\0"),), (overlay,))
    return n.build_fdt(n.FdtNode("", tuple(props.items()),
                                 (n.FdtNode("__fixups__", tuple(fixups)), fragment)))


def merge(base, overlay, tmp, ufdt):
    """Apply an overlay with libfdt and, if available, with AOSP libufdt."""
    a, b, out = tmp / "merge.dtb", tmp / "merge.dtbo", tmp / "merged.dtb"
    a.write_bytes(base)
    b.write_bytes(overlay)
    commands = {"libfdt": ["fdtoverlay", "-i", a, "-o", out, b]}
    if ufdt:
        commands["libufdt"] = [ufdt, a, b, out]
    result = {}
    for name, command in commands.items():
        out.unlink(missing_ok=True)
        run(*command)
        result[name] = n.parse_fdt_nodes(out.read_bytes())
    return result


def check_merged(base, stock_base, old, new, tmp, ufdt):
    """The merged tree must be the base plus the selectors, and fit the memory map."""
    expected = n.parse_fdt_nodes(base)
    for path in ("/soc/ufshc@1d84000", "/soc/ssusb@a6f8800", "/soc/ssusb@a6f8800/dwc3@a600000"):
        check(expected[path].get("status", b"okay\0") in (b"ok\0", b"okay\0"), f"{path} is disabled")
    parts = [t["/firmware/android/vbmeta"]["parts"] for t in (expected, n.parse_fdt_nodes(stock_base))]
    check(parts[0] == parts[1], "the verified boot partitions differ from the ROM")
    expected["/"]["oplus,pcb_range"] = old.root_props["oplus,pcb_range"]
    for name, targets in n.partial_goods_targets(base).items():
        expected["/soc/" + name] = {"status": b"okay\0", n.PART_TARGETS: b"".join(targets.values())}
    try:
        stock = merge(stock_base, old.payload, tmp, ufdt)
    except ValueError as err:
        raise ValueError(f"the stock overlay does not fit the stock device tree: not a stock pair\n{err}") from None
    for name, nodes in merge(base, new.payload, tmp, ufdt).items():
        check(nodes == expected, f"{name}: the overlay changes other nodes")
        count = check_reservations(nodes, stock[name])
        print(f"{name}: {len(nodes)} nodes, {count} memory reservations match the ROM")


# --- Output -------------------------------------------------------------------

def seal(path, part, raw, props, avbtool):
    path.write_bytes(raw)
    salt = hashlib.sha256(b"Infinity-X GM1901 " + part.encode() + raw).hexdigest()
    run(avbtool, "add_hash_footer", "--image", path, "--partition_size", SIZES[part],
        "--partition_name", part, "--algorithm", "NONE", "--hash_algorithm", "sha256", "--salt", salt,
        *(arg for key, value in props for arg in ("--prop", f"{key}:{value}")))


def check_output(folder, boot, image, dtb, dtbo, old_records, props, avbtool):
    """Read both files back and compare them with the stock pair."""
    for part in SIZES:
        path = folder / f"{part}.img"
        check(path.stat().st_size == SIZES[part], f"wrong size of {part}.img")
        run(avbtool, "verify_image", "--image", path)
        check(avb_props(avbtool, path) == props[part], f"wrong AVB properties in {part}.img")
    packed = n.parse_boot_v2((folder / "boot.img").read_bytes())
    check(packed.parts == (image, boot.ramdisk, b"", dtbo, dtb), "wrong contents of boot.img")
    check((folder / "dtbo.img").read_bytes().startswith(dtbo), "wrong contents of dtbo.img")
    before, after = list(split_dtbs(boot.dtb)), list(split_dtbs(packed.dtb))
    _, records = n.parse_dtbo_table(packed.recovery_dtbo)
    check_selection(after, records)
    check(all(a == b for i, (a, b) in enumerate(zip(before, after, strict=True)) if i != DTB_INDEX),
          "the device tree of another board changed")
    for old, new in zip(old_records, records, strict=True):
        check(old.entry_meta == new.entry_meta and old.root_props == new.root_props
              and (old.index == DTBO_INDEX or old.payload == new.payload),
              "the overlay of another board changed")


def find_tool(name, given=None):
    path = shutil.which(str(given or name))
    check(path, f"{given or name} not found")
    return path


def main():
    out = Path(os.environ.get("OUT_DIR", TREE / "out")) / "arch/arm64/boot"
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--stock-boot", type=Path, required=True, help="stock boot.img of the installed ROM")
    parser.add_argument("--stock-dtbo", type=Path, required=True, help="stock dtbo.img of the installed ROM")
    parser.add_argument("--image", type=Path, default=out / "Image", help="kernel (default: %(default)s)")
    parser.add_argument("--dtb", type=Path, default=out / f"dts/qcom/sm8150-oneplus-{TARGET}.dtb",
                        help="device tree (default: %(default)s)")
    parser.add_argument("--out", type=Path, required=True, help="new folder for the result")
    parser.add_argument("--avbtool", help="path of avbtool, if it is not in PATH")
    parser.add_argument("--ufdt-apply", help="ufdt_apply_overlay from AOSP libufdt, for a second overlay check")
    args = parser.parse_args()

    os.umask(0o077)
    avbtool = find_tool("avbtool", args.avbtool)
    ufdt = find_tool("ufdt_apply_overlay", args.ufdt_apply) if args.ufdt_apply else None
    for tool in ("fdtput", "fdtoverlay"):
        find_tool(tool)
    target = args.out.resolve()
    check(not target.exists(), f"{target} already exists")
    check(target.parent.is_dir(), f"{target.parent} does not exist")

    image = args.image.read_bytes()
    footprint, release, ksu = check_kernel(image)
    print(f"Kernel: {release}, KernelSU {'built in' if ksu else 'not included'}")

    with TemporaryDirectory(dir=target.parent, prefix=".boot-images-") as name:
        tmp = Path(name)
        boot, header, records, props, fingerprint = read_stock(
            {"boot": args.stock_boot, "dtbo": args.stock_dtbo}, tmp, avbtool)
        print(f"ROM: {fingerprint}")
        bases = list(split_dtbs(boot.dtb))
        stock_base = bases[DTB_INDEX] if len(bases) == DTB_COUNT else b""
        base = make_base(args.dtb.read_bytes(), check_selection(bases, records), tmp)
        overlay = make_overlay(base, records[DTBO_INDEX])
        bases[DTB_INDEX] = base
        dtb = b"".join(bases)
        dtbo = n.pack_dtbo_table(header, records,
                                 [overlay if r.index == DTBO_INDEX else r.payload for r in records])
        check_merged(base, stock_base, records[DTBO_INDEX], n.parse_dtbo_table(dtbo)[1][DTBO_INDEX], tmp, ufdt)

        used = (n.ABL_KERNEL_LOAD_OFFSET + max(len(image), footprint)
                + n.align_up(len(boot.ramdisk), n.DEFAULT_PAGE_SIZE) + 2 * n.DEFAULT_PAGE_SIZE
                + max(n.ABL_DTB_MARGIN, len(dtb)))
        check(used < n.ABL_EFI_RESERVATION_LIMIT, "kernel, ramdisk and device trees do not fit in the bootloader")

        folder = tmp / "result"
        folder.mkdir()
        seal(folder / "boot.img", "boot",
             n.repack_boot_v2(replace(boot, recovery_dtbo=dtbo), image, boot.ramdisk, dtb), props["boot"], avbtool)
        seal(folder / "dtbo.img", "dtbo", dtbo, props["dtbo"], avbtool)
        check_output(folder, boot, image, dtb, dtbo, records, props, avbtool)
        (folder / "SHA256SUMS").write_text("".join(
            f"{hashlib.sha256((folder / f).read_bytes()).hexdigest()}  {f}\n" for f in ("boot.img", "dtbo.img")))
        folder.rename(target)
    print(f"Done: {target}")
    print("These checks do not prove that the phone boots. Keep the stock pair at hand, and flash both files.")


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, KeyError, struct.error) as error:
        message = f"unexpected structure, missing {error}" if isinstance(error, KeyError) else error
        sys.exit(f"error: {message}")
