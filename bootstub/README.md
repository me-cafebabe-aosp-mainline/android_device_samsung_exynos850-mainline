# Boot stub

S-BOOT only boots an uncompressed arm64 `Image`. This stub lets it boot an
LZ4 compressed one instead, to keep the boot and recovery images well within
their partitions.

The kernel in the boot image is `bootstub.bin`, then `Image.lz4` (legacy LZ4
format, `lz4 -l`, as the kernel builds it), then 4 zero bytes marking the end.
S-BOOT loads it to 0x80080000 along with the ramdisk and DTB, and enters it
with the DTB address in x0. The stub then:

1. Reads the ramdisk address from `/chosen` in S-BOOT's DTB, and moves itself
   and the compressed kernel up to just below it.
2. Decompresses the kernel to 0x80080000, where S-BOOT would have put it,
   with an identity mapped MMU and caches on.
3. Cleans the caches, turns the MMU off again and enters the kernel with
   S-BOOT's DTB, which, like the ramdisk, it leaves untouched.

Only memory between 0x80080000 and the ramdisk is written, which S-BOOT
leaves to the kernel anyway, so data like the ECT downstream kernels read at
0x90000000 survives.

On failure it shows a solid color on the screen and stops:

| Color   | Meaning                                                   |
|---------|-----------------------------------------------------------|
| Red     | No LZ4 compressed kernel after the stub                   |
| Yellow  | No room below the ramdisk/DTB                             |
| Magenta | Corrupt kernel, or it doesn't fit below the stub          |
| Cyan    | The decompressed kernel isn't an arm64 `Image`            |

`bootstub.mk` builds it with the kernel's clang and packs the boot and
recovery images (`BOARD_CUSTOM_BOOTIMG_MK`). By hand:

```sh
cat bootstub.bin Image.lz4 > kernel
printf '\000\000\000\000' >> kernel
```
